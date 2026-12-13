#ifdef _WIN32
#include <winsock.h>
typedef int MultiNetSocketLength;
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
typedef socklen_t MultiNetSocketLength;
#endif
#include <string.h>
#include <stdio.h>

#include "MultiNetSession.hpp"

namespace th08
{

namespace
{

const size_t MULTI_NET_INVALID_SOCKET_HANDLE = static_cast<size_t>(~static_cast<size_t>(0));
const u32 MULTI_NET_RESEND_INTERVAL_MS = 250;
const u32 MULTI_NET_INPUT_RESEND_INTERVAL_MS = 50;
const u32 MULTI_NET_CONNECT_TIMEOUT_MS = 30000;
const u32 MULTI_NET_CONNECTED_TIMEOUT_MS = 5000;
const u32 MULTI_NET_WIRE_BUFFER_SIZE = 512;
const u32 MULTI_NET_MAX_PACKETS_PER_PUMP = 64;

u16 ClampInputDelay(u16 delay)
{
    if (delay < MULTI_NET_MIN_INPUT_DELAY)
        return MULTI_NET_MIN_INPUT_DELAY;
    if (delay > MULTI_NET_MAX_INPUT_DELAY)
        return MULTI_NET_MAX_INPUT_DELAY;
    return delay;
}

u32 MakeSessionId(u32 hostNonce, u32 clientNonce, u32 randomSeed)
{
    u32 value = hostNonce ^ (clientNonce * 0x9E3779B9) ^ randomSeed ^ 0x54483038;
    if (value == 0)
        value = 1;
    return value;
}

} // namespace

MultiNetSession::MultiNetSession()
{
    socketHandle = MULTI_NET_INVALID_SOCKET_HANDLE;
    ResetState();
}

MultiNetSession::~MultiNetSession()
{
    Close(MULTI_NET_DISCONNECT_USER);
}

void MultiNetSession::ResetState()
{
    u32 i;
    remoteAddress = 0;
    remotePort = 0;
    role = MULTI_NET_ROLE_NONE;
    state = MULTI_NET_STATE_CLOSED;
    error = MULTI_NET_ERROR_NONE;
    buildFingerprint = 0;
    localNonce = 0;
    remoteNonce = 0;
    sessionId = 0;
    randomSeed = 0;
    requestedInputDelay = MULTI_NET_MIN_INPUT_DELAY;
    inputDelay = MULTI_NET_MIN_INPUT_DELAY;
    localTeam = 0;
    hostTeam = 0;
    guestTeam = 0;
    localSlot = 0;
    initialLives = 0;
    lastSendTime = 0;
    lastReceiveTime = 0;
    currentTime = 0;
    lastRelayRegistration = 0;
    relayRegistration[0] = '\0';
    latestLocalFrame = MULTI_NET_INVALID_FRAME;
    latestRemoteFrame = MULTI_NET_INVALID_FRAME;
    latestAcknowledgedFrame = MULTI_NET_INVALID_FRAME;
    desyncFrame = MULTI_NET_INVALID_FRAME;
    latestStateHashFrame = MULTI_NET_INVALID_FRAME;
    latestStateHash = 0;
    pendingRemoteHashFrame = MULTI_NET_INVALID_FRAME;
    pendingRemoteHash = 0;
    saveRevision = 0;
    peerConfirmed = false;
    memset(saveProgress, 0, sizeof(saveProgress));
    localInputs.Reset();
    remoteInputs.End();
    for (i = 0; i < MULTI_NET_INPUT_HISTORY_SIZE; ++i)
    {
        localHashes[i].frame = 0;
        localHashes[i].hash = 0;
        localHashes[i].occupied = false;
    }
}

bool MultiNetSession::OpenSocket(u16 localPort, u32 bindAddress)
{
#ifdef _WIN32
    WSADATA data;
#endif
    SOCKET sock;
    sockaddr_in local;
#ifdef _WIN32
    u_long nonBlocking = 1;

    if (WSAStartup(MAKEWORD(1, 1), &data) != 0)
        return false;
#endif
    sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET)
    {
#ifdef _WIN32
        WSACleanup();
#endif
        return false;
    }
    memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_port = htons(localPort);
    local.sin_addr.s_addr = bindAddress;
    if (bind(sock, reinterpret_cast<const sockaddr *>(&local), sizeof(local)) == SOCKET_ERROR)
    {
#ifdef _WIN32
        closesocket(sock);
        WSACleanup();
#else
        close(sock);
#endif
        return false;
    }
#ifdef _WIN32
    if (ioctlsocket(sock, FIONBIO, &nonBlocking) == SOCKET_ERROR)
    {
        closesocket(sock);
        WSACleanup();
        return false;
    }
#else
    {
        int flags = fcntl(sock, F_GETFL, 0);
        if (flags < 0 || fcntl(sock, F_SETFL, flags | O_NONBLOCK) < 0)
        {
            close(sock);
            return false;
        }
    }
#endif
    socketHandle = static_cast<size_t>(sock);
    return true;
}

bool MultiNetSession::OpenHost(u16 localPort, const char *bindAddress,
                               u8 selectedTeam, u16 delay,
                               u32 fingerprint, u32 hostNonce, u32 seed,
                               u8 hostInitialLives,
                               const MultiNetWelcomePacket::SaveProgress
                                   initialSaveProgress[MULTI_NET_SAVE_SHOT_COUNT])
{
    u32 localAddress;
    Close(MULTI_NET_DISCONNECT_USER);
    ResetState();
    if (hostNonce == 0 || seed == 0 || initialSaveProgress == NULL)
    {
        state = MULTI_NET_STATE_ERROR;
        error = MULTI_NET_ERROR_ENTROPY;
        return false;
    }
    localAddress = bindAddress != NULL ? inet_addr(bindAddress) : INADDR_NONE;
    if (localAddress == INADDR_NONE)
    {
        state = MULTI_NET_STATE_ERROR;
        error = MULTI_NET_ERROR_ADDRESS;
        return false;
    }
    if (selectedTeam >= 4 || hostInitialLives > MULTI_NET_MAX_INITIAL_LIVES ||
        !OpenSocket(localPort, localAddress))
    {
        state = MULTI_NET_STATE_ERROR;
        error = selectedTeam >= 4 || hostInitialLives > MULTI_NET_MAX_INITIAL_LIVES
                    ? MULTI_NET_ERROR_PROTOCOL
                    : MULTI_NET_ERROR_SOCKET;
        return false;
    }
    role = MULTI_NET_ROLE_HOST;
    state = MULTI_NET_STATE_LISTENING;
    buildFingerprint = fingerprint;
    localNonce = hostNonce;
    randomSeed = seed;
    requestedInputDelay = ClampInputDelay(delay);
    inputDelay = requestedInputDelay;
    localTeam = selectedTeam;
    hostTeam = selectedTeam;
    localSlot = 0;
    initialLives = hostInitialLives;
    memcpy(saveProgress, initialSaveProgress, sizeof(saveProgress));
    saveRevision = 1;
    return true;
}

bool MultiNetSession::OpenGuest(u16 localPort, const char *bindAddress,
                                const char *hostAddress, u16 hostPort,
                                u8 selectedTeam, u16 delay, u32 fingerprint, u32 clientNonce)
{
    u32 address;
    u32 localAddress;
    Close(MULTI_NET_DISCONNECT_USER);
    ResetState();
    if (clientNonce == 0)
    {
        state = MULTI_NET_STATE_ERROR;
        error = MULTI_NET_ERROR_ENTROPY;
        return false;
    }
    if (hostAddress == NULL || bindAddress == NULL || selectedTeam >= 4)
    {
        state = MULTI_NET_STATE_ERROR;
        error = MULTI_NET_ERROR_ADDRESS;
        return false;
    }
    address = inet_addr(hostAddress);
    localAddress = inet_addr(bindAddress);
    if (address == INADDR_NONE || localAddress == INADDR_NONE)
    {
        state = MULTI_NET_STATE_ERROR;
        error = MULTI_NET_ERROR_ADDRESS;
        return false;
    }
    if (!OpenSocket(localPort, localAddress))
    {
        state = MULTI_NET_STATE_ERROR;
        error = MULTI_NET_ERROR_SOCKET;
        return false;
    }
    role = MULTI_NET_ROLE_GUEST;
    state = MULTI_NET_STATE_CONNECTING;
    remoteAddress = address;
    remotePort = htons(hostPort);
    buildFingerprint = fingerprint;
    localNonce = clientNonce;
    requestedInputDelay = ClampInputDelay(delay);
    inputDelay = requestedInputDelay;
    localTeam = selectedTeam;
    guestTeam = selectedTeam;
    localSlot = 1;
    SendHello();
    return true;
}

void MultiNetSession::Close(u16 reason)
{
    if (socketHandle != MULTI_NET_INVALID_SOCKET_HANDLE)
    {
        if (state == MULTI_NET_STATE_CONNECTED)
            SendDisconnect(reason, sessionId, remoteAddress, remotePort);
#ifdef _WIN32
        closesocket(static_cast<SOCKET>(socketHandle));
        WSACleanup();
#else
        close(static_cast<SOCKET>(socketHandle));
#endif
        socketHandle = MULTI_NET_INVALID_SOCKET_HANDLE;
    }
    if (state != MULTI_NET_STATE_ERROR)
        state = MULTI_NET_STATE_CLOSED;
}

bool MultiNetSession::UseRelay(const char *ipv4, u16 port, const char *room)
{
    const size_t length = room != NULL ? strlen(room) : 0;
    if (ipv4 == NULL || port == 0 || length == 0 || length > 24 ||
        (state != MULTI_NET_STATE_LISTENING && state != MULTI_NET_STATE_CONNECTING))
        return false;
    for (size_t i = 0; i < length; ++i)
    {
        const char c = room[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_'))
            return false;
    }
    const u32 address = inet_addr(ipv4);
    if (address == INADDR_NONE || address == INADDR_ANY)
        return false;
    remoteAddress = address;
    remotePort = htons(port);
    snprintf(relayRegistration, sizeof(relayRegistration), "THR1 REGISTER %s %s 1 %08x",
             room, role == MULTI_NET_ROLE_HOST ? "host" : "guest", localNonce);
    return true;
}

void MultiNetSession::SendHello()
{
    MultiNetHelloPacket packet;
    u8 data[MULTI_NET_WIRE_BUFFER_SIZE];
    u32 size;
    sockaddr_in remote;
    packet.buildFingerprint = buildFingerprint;
    packet.clientNonce = localNonce;
    packet.capabilities = 0;
    packet.requestedInputDelay = requestedInputDelay;
    packet.selectedTeam = localTeam;
    if (!EncodeMultiNetHelloPacket(packet, data, sizeof(data), &size))
        return;
    remote.sin_family = AF_INET;
    remote.sin_port = remotePort;
    remote.sin_addr.s_addr = remoteAddress;
    memset(remote.sin_zero, 0, sizeof(remote.sin_zero));
    if (sendto(static_cast<SOCKET>(socketHandle), reinterpret_cast<const char *>(data), size, 0,
               reinterpret_cast<const sockaddr *>(&remote), sizeof(remote)) == SOCKET_ERROR)
    {
        error = MULTI_NET_ERROR_SOCKET;
        state = MULTI_NET_STATE_ERROR;
    }
}

void MultiNetSession::SendWelcome()
{
    MultiNetWelcomePacket packet;
    u8 data[MULTI_NET_WIRE_BUFFER_SIZE];
    u32 size;
    sockaddr_in remote;
    packet.sessionId = sessionId;
    packet.hostNonce = localNonce;
    packet.echoedClientNonce = remoteNonce;
    packet.randomSeed = randomSeed;
    packet.inputDelay = inputDelay;
    packet.hostTeam = hostTeam;
    packet.guestTeam = guestTeam;
    packet.assignedSlot = 1;
    packet.initialLives = initialLives;
    packet.saveRevision = saveRevision;
    memcpy(packet.saveProgress, saveProgress, sizeof(packet.saveProgress));
    if (!EncodeMultiNetWelcomePacket(packet, data, sizeof(data), &size))
        return;
    remote.sin_family = AF_INET;
    remote.sin_port = remotePort;
    remote.sin_addr.s_addr = remoteAddress;
    memset(remote.sin_zero, 0, sizeof(remote.sin_zero));
    if (sendto(static_cast<SOCKET>(socketHandle), reinterpret_cast<const char *>(data), size, 0,
               reinterpret_cast<const sockaddr *>(&remote), sizeof(remote)) == SOCKET_ERROR)
    {
        error = MULTI_NET_ERROR_SOCKET;
        state = MULTI_NET_STATE_ERROR;
    }
}

void MultiNetSession::SendInput(u32 latestFrame, u32 hashFrame, u32 hash)
{
    MultiNetInputPacket packet;
    u8 data[MULTI_NET_WIRE_BUFFER_SIZE];
    u32 size;
    sockaddr_in remote;
    packet.sessionId = sessionId;
    packet.latestFrame = latestFrame;
    packet.acknowledgedFrame = latestRemoteFrame;
    packet.stateHashFrame = hashFrame;
    packet.stateHash = hash;
    packet.senderSlot = localSlot;
    packet.sampleCount = static_cast<u8>(localInputs.BuildRedundantSamples(latestFrame, packet.samples));
    if (!EncodeMultiNetInputPacket(packet, data, sizeof(data), &size))
        return;
    remote.sin_family = AF_INET;
    remote.sin_port = remotePort;
    remote.sin_addr.s_addr = remoteAddress;
    memset(remote.sin_zero, 0, sizeof(remote.sin_zero));
    if (sendto(static_cast<SOCKET>(socketHandle), reinterpret_cast<const char *>(data), size, 0,
               reinterpret_cast<const sockaddr *>(&remote), sizeof(remote)) == SOCKET_ERROR)
    {
        error = MULTI_NET_ERROR_SOCKET;
        state = MULTI_NET_STATE_ERROR;
    }
}

void MultiNetSession::SendDisconnect(u16 reason, u32 packetSessionId, u32 address, u16 port)
{
    MultiNetDisconnectPacket packet;
    u8 data[MULTI_NET_WIRE_BUFFER_SIZE];
    u32 size;
    sockaddr_in remote;
    packet.sessionId = packetSessionId;
    packet.reason = reason;
    packet.senderSlot = localSlot;
    if (!EncodeMultiNetDisconnectPacket(packet, data, sizeof(data), &size))
        return;
    remote.sin_family = AF_INET;
    remote.sin_port = port;
    remote.sin_addr.s_addr = address;
    memset(remote.sin_zero, 0, sizeof(remote.sin_zero));
    if (sendto(static_cast<SOCKET>(socketHandle), reinterpret_cast<const char *>(data), size, 0,
               reinterpret_cast<const sockaddr *>(&remote), sizeof(remote)) == SOCKET_ERROR)
    {
        error = MULTI_NET_ERROR_SOCKET;
        state = MULTI_NET_STATE_ERROR;
    }
}

void MultiNetSession::Pump(u32 nowMilliseconds, bool allowResume)
{
    if (socketHandle == MULTI_NET_INVALID_SOCKET_HANDLE)
        return;
    currentTime = nowMilliseconds;
    if (relayRegistration[0] && (lastRelayRegistration == 0 ||
                                nowMilliseconds - lastRelayRegistration >= 1000))
    {
        sockaddr_in relay;
        memset(&relay, 0, sizeof(relay));
        relay.sin_family = AF_INET;
        relay.sin_addr.s_addr = remoteAddress;
        relay.sin_port = remotePort;
        sendto(static_cast<SOCKET>(socketHandle), relayRegistration, strlen(relayRegistration),
               0, reinterpret_cast<const sockaddr *>(&relay), sizeof(relay));
        lastRelayRegistration = nowMilliseconds;
    }
    if (state == MULTI_NET_STATE_CONNECTING && lastReceiveTime == 0)
        lastReceiveTime = nowMilliseconds;
    ReceivePackets(nowMilliseconds);
    if (role == MULTI_NET_ROLE_GUEST && state == MULTI_NET_STATE_CONNECTING &&
        nowMilliseconds - lastSendTime >= MULTI_NET_RESEND_INTERVAL_MS)
    {
        SendHello();
        lastSendTime = nowMilliseconds;
    }
    else if (role == MULTI_NET_ROLE_HOST && state == MULTI_NET_STATE_CONNECTED && !peerConfirmed &&
             nowMilliseconds - lastSendTime >= MULTI_NET_RESEND_INTERVAL_MS)
    {
        SendWelcome();
        lastSendTime = nowMilliseconds;
    }
    else if (state == MULTI_NET_STATE_CONNECTED && latestLocalFrame != MULTI_NET_INVALID_FRAME &&
             nowMilliseconds - lastSendTime >= MULTI_NET_INPUT_RESEND_INTERVAL_MS)
    {
        SendInput(latestLocalFrame, latestStateHashFrame, latestStateHash);
        lastSendTime = nowMilliseconds;
    }
    if (state == MULTI_NET_STATE_CONNECTING && lastReceiveTime != 0 &&
        nowMilliseconds - lastReceiveTime > MULTI_NET_CONNECT_TIMEOUT_MS)
    {
        error = MULTI_NET_ERROR_TIMEOUT;
        state = MULTI_NET_STATE_DISCONNECTED;
    }
    else if (state == MULTI_NET_STATE_CONNECTED && lastReceiveTime != 0 &&
             nowMilliseconds - lastReceiveTime >
                 (allowResume ? MULTI_NET_CONNECT_TIMEOUT_MS : MULTI_NET_CONNECTED_TIMEOUT_MS))
    {
        error = MULTI_NET_ERROR_TIMEOUT;
        state = MULTI_NET_STATE_DISCONNECTED;
    }
}

void MultiNetSession::ReceivePackets(u32 nowMilliseconds)
{
    u8 data[MULTI_NET_WIRE_BUFFER_SIZE];
    sockaddr_in sender;
    MultiNetSocketLength senderSize;
    int received;
    MultiNetPacketType type;
    u32 packetCount;
    for (packetCount = 0; packetCount < MULTI_NET_MAX_PACKETS_PER_PUMP; ++packetCount)
    {
        senderSize = sizeof(sender);
        received = recvfrom(static_cast<SOCKET>(socketHandle), reinterpret_cast<char *>(data),
                            sizeof(data), 0, reinterpret_cast<sockaddr *>(&sender), &senderSize);
        if (received == SOCKET_ERROR)
        {
#ifdef _WIN32
            if (WSAGetLastError() != WSAEWOULDBLOCK)
#else
            if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
#endif
            {
                error = MULTI_NET_ERROR_SOCKET;
                state = MULTI_NET_STATE_ERROR;
            }
            break;
        }
        const char relayError[] = "THR1 REGISTER_FAILED ";
        if (relayRegistration[0] && IsRemoteEndpoint(sender.sin_addr.s_addr, sender.sin_port) &&
            received >= static_cast<int>(sizeof(relayError) - 1) &&
            memcmp(data, relayError, sizeof(relayError) - 1) == 0)
        {
            state = MULTI_NET_STATE_ERROR;
            error = MULTI_NET_ERROR_PROTOCOL;
            break;
        }
        if (!GetMultiNetPacketType(data, received, &type))
            continue;
        if (type == MULTI_NET_PACKET_HELLO)
            HandleHello(data, received, sender.sin_addr.s_addr, sender.sin_port, nowMilliseconds);
        else if (type == MULTI_NET_PACKET_WELCOME)
            HandleWelcome(data, received, sender.sin_addr.s_addr, sender.sin_port, nowMilliseconds);
        else if (type == MULTI_NET_PACKET_INPUT)
            HandleInput(data, received, sender.sin_addr.s_addr, sender.sin_port, nowMilliseconds);
        else if (type == MULTI_NET_PACKET_DISCONNECT)
            HandleDisconnect(data, received, sender.sin_addr.s_addr, sender.sin_port);
    }
}

void MultiNetSession::HandleHello(const u8 *data, u32 size, u32 address, u16 port, u32 now)
{
    MultiNetHelloPacket packet;
    if (role != MULTI_NET_ROLE_HOST || !DecodeMultiNetHelloPacket(data, size, &packet))
        return;
    if (state == MULTI_NET_STATE_CONNECTED)
    {
        if (!peerConfirmed && IsRemoteEndpoint(address, port) &&
            packet.clientNonce == remoteNonce && packet.buildFingerprint == buildFingerprint &&
            packet.selectedTeam == guestTeam)
            SendWelcome();
        return;
    }
    if (state != MULTI_NET_STATE_LISTENING)
        return;
    if (relayRegistration[0] && !IsRemoteEndpoint(address, port))
        return;
    if (packet.buildFingerprint != buildFingerprint)
    {
        SendDisconnect(MULTI_NET_DISCONNECT_BUILD_MISMATCH, packet.clientNonce, address, port);
        return;
    }
    remoteAddress = address;
    remotePort = port;
    remoteNonce = packet.clientNonce;
    guestTeam = packet.selectedTeam;
    inputDelay = requestedInputDelay > packet.requestedInputDelay
                     ? requestedInputDelay
                     : packet.requestedInputDelay;
    sessionId = MakeSessionId(localNonce, remoteNonce, randomSeed);
    remoteInputs.Begin(sessionId, localSlot);
    state = MULTI_NET_STATE_CONNECTED;
    lastReceiveTime = now;
    SendWelcome();
    lastSendTime = now;
}

void MultiNetSession::HandleWelcome(const u8 *data, u32 size, u32 address, u16 port, u32 now)
{
    MultiNetWelcomePacket packet;
    if (role != MULTI_NET_ROLE_GUEST || !IsRemoteEndpoint(address, port) ||
        (state != MULTI_NET_STATE_CONNECTING && state != MULTI_NET_STATE_CONNECTED) ||
        !DecodeMultiNetWelcomePacket(data, size, &packet) ||
        packet.echoedClientNonce != localNonce || packet.guestTeam != localTeam)
        return;
    if (state == MULTI_NET_STATE_CONNECTED &&
        (packet.sessionId != sessionId || packet.hostNonce != remoteNonce ||
         packet.randomSeed != randomSeed || packet.inputDelay != inputDelay ||
         packet.hostTeam != hostTeam || packet.assignedSlot != localSlot))
        return;
    if (state == MULTI_NET_STATE_CONNECTING)
        remoteInputs.Begin(packet.sessionId, packet.assignedSlot);
    remoteNonce = packet.hostNonce;
    sessionId = packet.sessionId;
    randomSeed = packet.randomSeed;
    inputDelay = packet.inputDelay;
    hostTeam = packet.hostTeam;
    guestTeam = packet.guestTeam;
    localSlot = packet.assignedSlot;
    initialLives = packet.initialLives;
    if (packet.saveRevision >= saveRevision)
    {
        saveRevision = packet.saveRevision;
        memcpy(saveProgress, packet.saveProgress, sizeof(saveProgress));
    }
    state = MULTI_NET_STATE_CONNECTED;
    lastReceiveTime = now;
}

void MultiNetSession::UpdateHostSaveProgress(
    const MultiNetWelcomePacket::SaveProgress updatedSaveProgress[MULTI_NET_SAVE_SHOT_COUNT])
{
    if (role != MULTI_NET_ROLE_HOST || updatedSaveProgress == NULL)
        return;
    memcpy(saveProgress, updatedSaveProgress, sizeof(saveProgress));
    ++saveRevision;
    if (saveRevision == 0)
        saveRevision = 1;
    if (state == MULTI_NET_STATE_CONNECTED)
    {
        SendWelcome();
        lastSendTime = currentTime;
    }
}

void MultiNetSession::UpdateHostInitialLives(u8 updatedInitialLives)
{
    if (role != MULTI_NET_ROLE_HOST ||
        updatedInitialLives > MULTI_NET_MAX_INITIAL_LIVES ||
        initialLives == updatedInitialLives)
        return;
    initialLives = updatedInitialLives;
    ++saveRevision;
    if (saveRevision == 0)
        saveRevision = 1;
    if (state == MULTI_NET_STATE_CONNECTED)
    {
        SendWelcome();
        lastSendTime = currentTime;
    }
}

void MultiNetSession::HandleInput(const u8 *data, u32 size, u32 address, u16 port, u32 now)
{
    MultiNetInputPacket packet;
    if (state != MULTI_NET_STATE_CONNECTED || !IsRemoteEndpoint(address, port) ||
        !DecodeMultiNetInputPacket(data, size, &packet) || packet.sessionId != sessionId ||
        packet.senderSlot == localSlot)
        return;
    if (!remoteInputs.AcceptRemotePacket(packet))
        return;
    if (latestRemoteFrame == MULTI_NET_INVALID_FRAME || packet.latestFrame > latestRemoteFrame)
        latestRemoteFrame = packet.latestFrame;
    if (packet.acknowledgedFrame != MULTI_NET_INVALID_FRAME &&
        (latestAcknowledgedFrame == MULTI_NET_INVALID_FRAME ||
         packet.acknowledgedFrame > latestAcknowledgedFrame))
        latestAcknowledgedFrame = packet.acknowledgedFrame;
    CompareRemoteHash(packet.stateHashFrame, packet.stateHash);
    peerConfirmed = true;
    lastReceiveTime = now;
}

void MultiNetSession::HandleDisconnect(const u8 *data, u32 size, u32 address, u16 port)
{
    MultiNetDisconnectPacket packet;
    if (!IsRemoteEndpoint(address, port) || !DecodeMultiNetDisconnectPacket(data, size, &packet) ||
        packet.senderSlot == localSlot ||
        (state == MULTI_NET_STATE_CONNECTING
             ? packet.reason != MULTI_NET_DISCONNECT_BUILD_MISMATCH || packet.sessionId != localNonce
             : state != MULTI_NET_STATE_CONNECTED || packet.sessionId != sessionId))
        return;
    if (packet.reason == MULTI_NET_DISCONNECT_BUILD_MISMATCH)
        error = MULTI_NET_ERROR_BUILD_MISMATCH;
    else if (packet.reason == MULTI_NET_DISCONNECT_PROTOCOL)
        error = MULTI_NET_ERROR_PROTOCOL;
    else
        error = MULTI_NET_ERROR_REMOTE_CLOSED;
    state = MULTI_NET_STATE_DISCONNECTED;
}

bool MultiNetSession::IsRemoteEndpoint(u32 address, u16 port) const
{
    return address == remoteAddress && port == remotePort;
}

bool MultiNetSession::CaptureLocalInput(u32 simulationFrame, u16 buttons,
                                        u32 hashFrame, u32 hash, i16 dragX, i16 dragY)
{
    u32 scheduledFrame;
    if (state != MULTI_NET_STATE_CONNECTED)
        return false;
    remoteInputs.SetLocalFrame(simulationFrame);
    scheduledFrame = simulationFrame + inputDelay;
    if (!localInputs.Insert(scheduledFrame, buttons, dragX, dragY))
        return false;
    latestLocalFrame = scheduledFrame;
    StoreLocalHash(hashFrame, hash);
    latestStateHashFrame = hashFrame;
    latestStateHash = hash;
    SendInput(latestLocalFrame, hashFrame, hash);
    lastSendTime = currentTime;
    return true;
}

bool MultiNetSession::TryGetFrameInputs(u32 frame, u16 *p1Buttons, u16 *p2Buttons) const
{
    MultiNetInputSample samples[2];
    if (p1Buttons == NULL || p2Buttons == NULL || !TryGetFrameSamples(frame, samples))
        return false;
    *p1Buttons = samples[0].buttons;
    *p2Buttons = samples[1].buttons;
    return true;
}

bool MultiNetSession::TryGetFrameSamples(u32 frame, MultiNetInputSample samples[2]) const
{
    if (samples == NULL || state != MULTI_NET_STATE_CONNECTED)
        return false;
    MultiNetInputSample &local = samples[localSlot];
    MultiNetInputSample &remote = samples[localSlot ^ 1];
    local.frame = remote.frame = frame;
    local.buttons = remote.buttons = 0;
    local.dragX = local.dragY = remote.dragX = remote.dragY = 0;
    return frame < inputDelay ||
           (localInputs.TryGet(frame, &local.buttons, &local.dragX, &local.dragY) &&
            remoteInputs.TryGetRemoteInput(frame, &remote.buttons, &remote.dragX, &remote.dragY));
}

void MultiNetSession::StoreLocalHash(u32 frame, u32 hash)
{
    if (frame == MULTI_NET_INVALID_FRAME)
        return;
    HashEntry &entry = localHashes[frame % MULTI_NET_INPUT_HISTORY_SIZE];
    entry.frame = frame;
    entry.hash = hash;
    entry.occupied = true;
    if (pendingRemoteHashFrame == frame)
    {
        if (pendingRemoteHash != hash)
        {
            desyncFrame = frame;
            error = MULTI_NET_ERROR_DESYNC;
            state = MULTI_NET_STATE_ERROR;
        }
        pendingRemoteHashFrame = MULTI_NET_INVALID_FRAME;
        pendingRemoteHash = 0;
    }
}

void MultiNetSession::CompareRemoteHash(u32 frame, u32 hash)
{
    const HashEntry &entry = localHashes[frame % MULTI_NET_INPUT_HISTORY_SIZE];
    if (frame == MULTI_NET_INVALID_FRAME)
        return;
    if (!entry.occupied || entry.frame != frame)
    {
        pendingRemoteHashFrame = frame;
        pendingRemoteHash = hash;
        return;
    }
    if (entry.hash != hash)
    {
        desyncFrame = frame;
        error = MULTI_NET_ERROR_DESYNC;
        state = MULTI_NET_STATE_ERROR;
    }
}

MultiNetSessionState MultiNetSession::GetState() const { return state; }
MultiNetSessionError MultiNetSession::GetError() const { return error; }
MultiNetRole MultiNetSession::GetRole() const { return role; }
u16 MultiNetSession::GetLocalPort() const
{
    sockaddr_in address;
    MultiNetSocketLength addressSize = sizeof(address);
    if (socketHandle == MULTI_NET_INVALID_SOCKET_HANDLE ||
        getsockname(static_cast<SOCKET>(socketHandle),
                    reinterpret_cast<sockaddr *>(&address), &addressSize) == SOCKET_ERROR)
        return 0;
    return ntohs(address.sin_port);
}

u8 MultiNetSession::GetLocalSlot() const { return localSlot; }
u8 MultiNetSession::GetHostTeam() const { return hostTeam; }
u8 MultiNetSession::GetGuestTeam() const { return guestTeam; }
u16 MultiNetSession::GetInputDelay() const { return inputDelay; }
u32 MultiNetSession::GetSessionId() const { return sessionId; }
u32 MultiNetSession::GetRandomSeed() const { return randomSeed; }
u32 MultiNetSession::GetLatestRemoteFrame() const { return latestRemoteFrame; }
u32 MultiNetSession::GetLatestAcknowledgedFrame() const { return latestAcknowledgedFrame; }
u32 MultiNetSession::GetDesyncFrame() const { return desyncFrame; }
u8 MultiNetSession::GetInitialLives() const { return initialLives; }
u32 MultiNetSession::GetSaveRevision() const { return saveRevision; }
const MultiNetWelcomePacket::SaveProgress *MultiNetSession::GetSaveProgress() const
{
    return saveProgress;
}

} // namespace th08
