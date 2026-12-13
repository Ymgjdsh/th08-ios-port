#include "th_pch.h"
#include "IosNetplay.hpp"

#include "GameManager.hpp"
#include "Global.hpp"
#include "Player.hpp"
#include "Supervisor.hpp"
#include "modern/ios/ios_touch.hpp"

#include <SDL.h>
#include <TargetConditionals.h>
#include <atomic>
#include <stdio.h>
#include <stdlib.h>

namespace th08
{
namespace netplay
{
namespace
{
const u32 BuildFingerprint = 0x5448303D;
const u16 LobbyReadyBit = 0x8000;
const u16 StageReadyBit = 0x4000;
const u16 DifficultyMask = 0x3000;
const u16 PlayButtons = TH_BUTTON_SHOOT | TH_BUTTON_BOMB | TH_BUTTON_FOCUS |
                        TH_BUTTON_DIRECTION | TH_BUTTON_SKIP | TH_BUTTON_MENU;
MultiNetSession session;
u32 frame;
u32 captured;
u16 current[2], previous[2];
MultiNetInputSample playerSamples[2];
u8 difficulty, ready;
bool launchPending, startRequested, active, stagePending;
bool simulationStep;
bool appSuspended, reconnecting;
std::atomic<bool> stageLoadFinished(false);
bool stageReadyAnnounced, stageFirstStep;
u32 barrierRelease;
u32 lastFrameProgress, stageStarted;
bool reportedMatchFailure;
const char *matchFailure;
#if TARGET_OS_SIMULATOR
bool automatedMatch;
u32 simulatorPeerReadyAt;
u32 simulatorStageHoldMs, simulatorStageHoldStarted;
#endif

void Reset()
{
    frame = 0;
    captured = MULTI_NET_INVALID_FRAME;
    current[0] = current[1] = previous[0] = previous[1] = 0;
    ready = 0;
    launchPending = startRequested = active = stagePending = simulationStep = false;
    reconnecting = false;
    stageReadyAnnounced = stageFirstStep = false;
    barrierRelease = MULTI_NET_INVALID_FRAME;
    lastFrameProgress = stageStarted = SDL_GetTicks();
    reportedMatchFailure = false;
    matchFailure = NULL;
#if TARGET_OS_SIMULATOR
    simulatorPeerReadyAt = 0;
#endif
}

void LogSession(const char *event)
{
    char line[256];
    snprintf(line, sizeof(line), "netplay: %s build=" TH08_IOS_VERSION "-" TH08_IOS_BUILD
             " role=%d state=%d error=%d frame=%u remote=%u ack=%u desync=%u delay=%u port=%u",
             event, session.GetRole(), session.GetState(), session.GetError(), frame,
             session.GetLatestRemoteFrame(), session.GetLatestAcknowledgedFrame(),
             session.GetDesyncFrame(), session.GetInputDelay(), session.GetLocalPort());
    modern::LogStartup(line);
}

u32 Nonce()
{
    u32 value;
    do { value = arc4random(); } while (value == 0);
    return value;
}

bool Exchange(u16 buttons, u16 *p1, u16 *p2, u32 hashFrame = MULTI_NET_INVALID_FRAME, u32 hash = 0)
{
    if (captured != frame)
    {
        if (!session.CaptureLocalInput(frame, buttons, hashFrame, hash))
            return false;
        captured = frame;
    }
    if (!session.TryGetFrameInputs(frame, p1, p2))
        return false;
    ++frame;
    lastFrameProgress = SDL_GetTicks();
    return true;
}

i16 QuantizeDrag(f32 coordinate)
{
    if (coordinate != coordinate) return 0;
    if (coordinate < -64.0f) coordinate = -64.0f;
    if (coordinate > 64.0f) coordinate = 64.0f;
    return static_cast<i16>(coordinate * 16.0f);
}

void CaptureIosDrag(i16 *x, i16 *y)
{
    f32 dx = 0.0f, dy = 0.0f;
    if (!modern::ios::ConsumeDragDelta(&dx, &dy))
    {
        *x = *y = 0;
        return;
    }
    *x = QuantizeDrag(dx);
    *y = QuantizeDrag(dy);
}

u32 HashSimulation()
{
    u32 hash = g_Rng.GetSeed();
    hash = hash * 16777619u ^ g_GameManager.unk3DB94;
    hash = hash * 16777619u ^ g_GameManager.globals->score;
    hash = hash * 16777619u ^ static_cast<u32>(g_GameManager.currentStage);
    for (int slot = 0; slot < 2; ++slot)
    {
        const Player &player = slot ? g_Player2 : g_Player;
        hash = hash * 16777619u ^ static_cast<u32>(static_cast<i32>(player.position.x * 16.0f));
        hash = hash * 16777619u ^ static_cast<u32>(static_cast<i32>(player.position.y * 16.0f));
        hash = hash * 16777619u ^ player.playerState;
    }
    return hash;
}
}

bool Host(u16 port, u8 team, u8 selectedDifficulty, bool localOnly, u16 delay)
{
    Reset();
    difficulty = selectedDifficulty & 3;
    MultiNetWelcomePacket::SaveProgress snapshot[MULTI_NET_SAVE_SHOT_COUNT] = {};
    const bool opened = session.OpenHost(port, localOnly ? "127.0.0.1" : "0.0.0.0", team, delay,
                                         BuildFingerprint, Nonce(), Nonce(), 2, snapshot);
    LogSession(localOnly ? "host loopback opened" : "host opened");
    return opened;
}

bool Join(const char *ipv4, u16 port, u8 team, bool localOnly, u16 delay)
{
    Reset();
    const bool opened = session.OpenGuest(0, localOnly ? "127.0.0.1" : "0.0.0.0",
                                          ipv4, port, team, delay, BuildFingerprint, Nonce());
    LogSession(localOnly ? "guest loopback opened" : "guest opened");
    return opened;
}

bool OpenRelay(bool host, const char *ipv4, u16 port, const char *room, u8 team, u8 selectedDifficulty,
               u16 delay)
{
    const bool opened = host ? Host(0, team, selectedDifficulty, false, delay)
                             : Join(ipv4, port, team, false, delay);
    if (opened && session.UseRelay(ipv4, port, room))
        return true;
    Disconnect();
    return false;
}

void Disconnect()
{
    if (IsInRoom()) LogSession("closing room");
    session.Close(MULTI_NET_DISCONNECT_USER);
    PumpPlatformTransport();
    StopPlatformTransport();
    Reset();
}

void OnBackground()
{
    appSuspended = true;
    if (IsInRoom())
        LogSession("app backgrounded; keeping session for resume");
}

void OnForeground()
{
    appSuspended = false;
    if (!IsInRoom()) return;
    LogSession("app foregrounded; resuming transport");
    ResumePlatformTransport();
}

bool IsReconnecting() { return active && reconnecting; }

const char *Status()
{
    if (IsReconnecting()) return "Reconnecting";
    switch (session.GetState())
    {
    case MULTI_NET_STATE_LISTENING: return "Waiting for player 2";
    case MULTI_NET_STATE_CONNECTING: return "Connecting";
    case MULTI_NET_STATE_CONNECTED:
        return active ? "Playing" : (startRequested ? "Starting" : "Connected · waiting for host to start");
    case MULTI_NET_STATE_CLOSED: return "No session";
    default:
        switch (session.GetError())
        {
        case MULTI_NET_ERROR_BUILD_MISMATCH: return "Game versions differ";
        case MULTI_NET_ERROR_TIMEOUT: return "Connection timed out";
        case MULTI_NET_ERROR_REMOTE_CLOSED: return "The other player left";
        case MULTI_NET_ERROR_DESYNC: return "Game state diverged";
        case MULTI_NET_ERROR_ADDRESS: return "Invalid address";
        default: return "Connection failed";
        }
    }
}

u16 LocalPort() { return session.GetLocalPort(); }

bool IsInRoom()
{
    const MultiNetSessionState state = session.GetState();
    return state == MULTI_NET_STATE_CONNECTED || state == MULTI_NET_STATE_LISTENING ||
           state == MULTI_NET_STATE_CONNECTING;
}

bool IsActive() { return active; }
bool IsConnected() { return session.GetState() == MULTI_NET_STATE_CONNECTED; }
u16 InputDelay() { return session.GetInputDelay(); }

bool CanStart()
{
    return IsConnected() && session.GetRole() == MULTI_NET_ROLE_HOST &&
           session.GetLatestRemoteFrame() != MULTI_NET_INVALID_FRAME && !startRequested && !active;
}

void RequestStart()
{
    if (!CanStart()) return;
    startRequested = true;
    LogSession("host pressed start");
    RefreshLobby();
}

void Pump()
{
    if (appSuspended) return;
    PumpPlatformTransport();
    const u32 now = SDL_GetTicks();
    const MultiNetSessionState before = session.GetState();
    // The local UDP handshake cannot start until the Nearby bridge has a link.
    if (before != MULTI_NET_STATE_CONNECTING || !WaitingForNearbyLink())
        session.Pump(now, true);
    if (before != session.GetState())
    {
        // The first input deadline starts when the peer connects, not when
        // the room was opened. A host can wait arbitrarily long for a guest.
        if (session.GetState() == MULTI_NET_STATE_CONNECTED)
            lastFrameProgress = now;
        LogSession("session state changed");
        RefreshLobby();
    }
    if (active || launchPending || session.GetState() != MULTI_NET_STATE_CONNECTED)
        return;

#if TARGET_OS_SIMULATOR
    if (automatedMatch && CanStart())
    {
        if (simulatorPeerReadyAt == 0)
        {
            simulatorPeerReadyAt = now;
            LogSession("netplay-test: joined; holding room before Start");
        }
        if (now - simulatorPeerReadyAt >= 1500)
            RequestStart();
    }
#endif
    const bool host = session.GetRole() == MULTI_NET_ROLE_HOST;
    const u16 value = (host && !startRequested ? 0 : LobbyReadyBit) | (host ? difficulty << 12 : 0);
    u16 p1, p2;
    if (Exchange(value, &p1, &p2))
    {
        if ((p1 & p2 & LobbyReadyBit) != 0)
        {
            difficulty = (p1 & DifficultyMask) >> 12;
            launchPending = true;
            LogSession("peers agreed to start");
        }
    }
    else if (now - lastFrameProgress > 30000)
    {
        LogSession("lobby inputs stalled");
        Disconnect();
        ShowMatchError("Room synchronization timed out");
    }
    RefreshLobby();
}

void CheckSimulatorMatch()
{
#if TARGET_OS_SIMULATOR
    static bool attempted;
    if (attempted)
        return;
    attempted = true;
    const char *role = SDL_getenv("TH08_IOS_NETPLAY_TEST");
    if (role == NULL)
        return;
    if (SDL_strcmp(role, "host") == 0)
        automatedMatch = Host(38008, 0, 1, true);
    else if (SDL_strcmp(role, "guest") == 0)
        automatedMatch = Join("127.0.0.1", 38008, 1, true);
    const char *hold = SDL_getenv("TH08_IOS_NETPLAY_TEST_LOAD_HOLD_MS");
    if (hold && automatedMatch)
    {
        const long ms = strtol(hold, NULL, 10);
        if (ms > 0 && ms <= 15000) simulatorStageHoldMs = static_cast<u32>(ms);
    }
    modern::LogStartup(automatedMatch ? "netplay-test: simulator input enabled" : "netplay-test: socket failed");
#endif
}

bool TakeStart(u8 *team, u8 *selectedDifficulty)
{
    if (!launchPending || session.GetState() != MULTI_NET_STATE_CONNECTED)
        return false;
    launchPending = false;
    active = true;
    *team = session.GetHostTeam();
    *selectedDifficulty = difficulty;
    DismissLobby();
    return true;
}

void BeginStage()
{
    stagePending = true;
    simulationStep = false;
    stageReadyAnnounced = stageFirstStep = false;
    stageLoadFinished.store(false, std::memory_order_relaxed);
#if TARGET_OS_SIMULATOR
    simulatorStageHoldStarted = 0;
#endif
    ready = 0;
    barrierRelease = MULTI_NET_INVALID_FRAME;
    lastFrameProgress = stageStarted = SDL_GetTicks();
    LogSession("stage load began");
    current[0] = current[1] = previous[0] = previous[1] = 0;
    playerSamples[0].dragX = playerSamples[0].dragY = 0;
    playerSamples[1].dragX = playerSamples[1].dragY = 0;
}

void MarkStageLoaded()
{
    // Publish the stage worker's final simulation state before advertising readiness.
    stageLoadFinished.store(true, std::memory_order_release);
}

bool AdvanceGameplay(u16 local, u16 *sharedInput)
{
    simulationStep = false;
    if (!IsActive())
        return true;
    if (appSuspended)
    {
        *sharedInput = 0;
        return false;
    }
    const u32 now = SDL_GetTicks();
    if (!stagePending && IsConnected() && !reconnecting && now - lastFrameProgress > 900)
    {
        reconnecting = true;
        LogSession("waiting to resume synchronized inputs");
    }
    if (IsConnected() && (g_GameManager.unk38 == 2 ||
        (stagePending && now - stageStarted > 45000) || now - lastFrameProgress > 30000))
    {
        matchFailure = g_GameManager.unk38 == 2 ? "The stage could not load" :
            (stagePending ? "Stage synchronization timed out" : "Game input synchronization timed out");
        LogSession(matchFailure);
        session.Close(MULTI_NET_DISCONNECT_PROTOCOL);
    }
    if (session.GetState() != MULTI_NET_STATE_CONNECTED)
    {
        if (g_Supervisor.IsSubthreadRunning())
        {
            *sharedInput = 0;
            return true;
        }
        if (!reportedMatchFailure)
        {
            reportedMatchFailure = true;
            LogSession("returning to title after connection failure");
            ShowMatchError(matchFailure ? matchFailure : Status());
        }
        g_Supervisor.curState = SupervisorState_TitleScreen;
        *sharedInput = 0;
        return true;
    }

    // Process transport while the loader works. Each side can announce
    // readiness independently, while stage callbacks wait at the barrier.
    if (stagePending)
    {
        const bool loaded = stageLoadFinished.load(std::memory_order_acquire) && g_Supervisor.unk294 == 0;
        bool canAnnounce = loaded;
#if TARGET_OS_SIMULATOR
        if (loaded && automatedMatch && simulatorStageHoldMs)
        {
            if (!simulatorStageHoldStarted)
            {
                simulatorStageHoldStarted = now;
                LogSession("netplay-test: withholding stage ready");
            }
            canAnnounce = now - simulatorStageHoldStarted >= simulatorStageHoldMs;
        }
#endif
        if (canAnnounce && !stageReadyAnnounced)
        {
            stageReadyAnnounced = true;
            LogSession("local stage loader finished");
        }
        u16 p1, p2;
        // Input delay leaves already-buffered lobby packets after Start. Their
        // LobbyReadyBit must never count as completion of the stage loader.
        if (Exchange(stageReadyAnnounced ? StageReadyBit : 0, &p1, &p2))
        {
            if (p1 & StageReadyBit) ready |= 1;
            if (p2 & StageReadyBit) ready |= 2;
            if (ready == 3 && barrierRelease == MULTI_NET_INVALID_FRAME)
                barrierRelease = frame + session.GetInputDelay();
            if (frame == barrierRelease)
            {
                stagePending = false;
                stageFirstStep = true;
                LogSession("both stage loaders ready");
            }
        }
        *sharedInput = 0;
        return !loaded;
    }

    const bool hashNow = stageFirstStep || frame % 60 == 0;
#if TARGET_OS_SIMULATOR
    if (automatedMatch)
    {
        const bool moveRight = ((frame / 45) & 1) == session.GetLocalSlot();
        local = TH_BUTTON_SHOOT | (moveRight ? TH_BUTTON_RIGHT : TH_BUTTON_LEFT);
        if (frame % 600 == 240)
            local |= TH_BUTTON_BOMB;
    }
    const u32 completedFrame = frame;
#endif
    if (captured != frame)
    {
        i16 dragX = 0, dragY = 0;
        CaptureIosDrag(&dragX, &dragY);
        const u32 hash = hashNow ? HashSimulation() : 0;
        if (stageFirstStep || (hashNow && frame < 720))
        {
            char line[224];
            snprintf(line, sizeof(line), "netplay: state frame=%u hash=%08x ticks=%u score=%u rng=%04x"
                     " P1=(%.2f,%.2f/%u) P2=(%.2f,%.2f/%u)",
                     frame, hash, g_GameManager.unk3DB94, g_GameManager.globals->score, g_Rng.GetSeed(),
                     g_Player.position.x, g_Player.position.y, static_cast<unsigned>(g_Player.playerState),
                     g_Player2.position.x, g_Player2.position.y, static_cast<unsigned>(g_Player2.playerState));
            modern::LogStartup(line);
        }
        if (!session.CaptureLocalInput(frame, local & PlayButtons,
                hashNow ? frame : MULTI_NET_INVALID_FRAME, hash,
                dragX, dragY))
            return false;
        captured = frame;
    }
    if (!session.TryGetFrameSamples(frame, playerSamples))
        return false;
    if (reconnecting)
    {
        reconnecting = false;
        LogSession("synchronized inputs resumed");
    }
    stageFirstStep = false;
    ++frame;
    lastFrameProgress = now;
    previous[0] = current[0]; previous[1] = current[1];
    current[0] = playerSamples[0].buttons & PlayButtons;
    current[1] = playerSamples[1].buttons & PlayButtons;
    *sharedInput = current[0] | (current[1] & TH_BUTTON_MENU);
    simulationStep = true;
    if (frame % 300 == 0) LogSession("gameplay synchronized");
#if TARGET_OS_SIMULATOR
    if (automatedMatch && completedFrame % 120 == 0)
    {
        char line[192];
        snprintf(line, sizeof(line), "netplay-test: frame=%u P1=(%.2f,%.2f) P2=(%.2f,%.2f) inputs=%x/%x rng=%04x",
                 completedFrame, g_Player.position.x, g_Player.position.y, g_Player2.position.x,
                 g_Player2.position.y, current[0], current[1], g_Rng.GetSeed());
        modern::LogStartup(line);
    }
#endif
    return true;
}

bool HasSimulationStep() { return simulationStep; }

u16 PlayerButtons(const Player *player, bool wasPrevious)
{
    const int slot = player == &g_Player2 ? 1 : 0;
    return wasPrevious ? previous[slot] : current[slot];
}

bool PlayerDrag(const Player *player, f32 *x, f32 *y)
{
    const MultiNetInputSample &sample = playerSamples[player == &g_Player2 ? 1 : 0];
    *x = sample.dragX / 16.0f;
    *y = sample.dragY / 16.0f;
    return sample.dragX != 0 || sample.dragY != 0;
}

u8 TeamForPlayer(const Player *player)
{
    return player == &g_Player2 ? session.GetGuestTeam() : session.GetHostTeam();
}

u16 Seed() { return static_cast<u16>(session.GetRandomSeed()); }
}
}
