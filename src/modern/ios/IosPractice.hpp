#pragma once

namespace th08
{
namespace practice
{
struct Settings
{
    int stage, difficulty, team, spell;
    int lives, bombs, power, orbs; // -1 uses the game's normal starting value.
};

bool CanOpen();
bool IsOpen();
void ShowMenu();
bool QueueStart(Settings settings);
bool StartPending();
bool IsActive();
void ApplyStartingValues();
void EndRun();
bool CanQuickRestart();
void RequestQuickRestart();
bool TakeQuickRestart();
}
}
