#pragma once

#include "MultiNetSession.hpp"

namespace th08
{
struct Player;

namespace netplay
{
bool Host(u16 port, u8 team, u8 difficulty, bool localOnly = false, u16 delay = 4);
bool Join(const char *ipv4, u16 port, u8 team, bool localOnly = false, u16 delay = 4);
bool OpenRelay(bool host, const char *ipv4, u16 port, const char *room, u8 team, u8 difficulty, u16 delay);
bool CanStart();
void RequestStart();
bool IsConnected();
u16 InputDelay();
void Disconnect();
void Pump();
const char *Status();
u16 LocalPort();
bool IsInRoom();
bool IsActive();
bool TakeStart(u8 *team, u8 *difficulty);
void CheckSimulatorMatch();
void BeginStage();
void MarkStageLoaded();
bool AdvanceGameplay(u16 local, u16 *sharedInput);
bool HasSimulationStep();
u16 PlayerButtons(const Player *player, bool previous);
bool PlayerDrag(const Player *player, f32 *x, f32 *y);
u8 TeamForPlayer(const Player *player);
u16 Seed();
void ShowLobby();
bool IsLobbyOpen();
void DismissLobby();
void RefreshLobby();
void ShowMatchError(const char *message);
void PumpPlatformTransport();
void StopPlatformTransport();
bool WaitingForNearbyLink();
void ResumePlatformTransport();
void OnBackground();
void OnForeground();
bool IsReconnecting();
}
}
