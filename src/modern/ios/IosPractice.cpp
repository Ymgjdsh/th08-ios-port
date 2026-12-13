#include "th_pch.h"
#include "IosPractice.hpp"
#include "ios_touch.hpp"
#include "GameManager.hpp"
#include "Spellcard.hpp"
#include "Supervisor.hpp"
#include "TitleScreen.hpp"
#include "modern/netplay/IosNetplay.hpp"
#include <TargetConditionals.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace th08
{
namespace practice
{
namespace
{
Settings pending, current;
bool queued, active, quickRestart;

// Original practice writes progress. Keep our custom runs isolated, including
// the alternate spell history buffer used when leaving a slowed-down run.
struct ProgressSnapshot
{
    Plst plst;
    Flsp flsp;
    Catk catk[SPELLCARD_COUNT_SPELLCARDS];
    Catk catk2[SPELLCARD_COUNT_SPELLCARDS];
    Clrd clrd[SHOT_ALL + 1];
    Pscr pscr[SHOT_ALL];
} progress;

bool IsValid(const Settings &s)
{
    if (s.stage < STAGE1 || s.stage >= MAX_STAGES ||
        s.team < SHOT_REIMU_YUKARI || s.team > SHOT_YOUMU_YUYUKO ||
        s.lives < -1 || s.lives > 8 || s.bombs < -1 || s.bombs > 8 ||
        s.power < -1 || s.power > 128 || s.orbs < -1 || s.orbs > 9999)
        return false;
    if (s.spell == -1)
        return s.stage == EXTRASTAGE ? s.difficulty == EXTRA :
                                      s.difficulty >= EASY && s.difficulty <= LUNATIC;
    if (s.spell < 0 || s.spell >= SPELLCARD_COUNT_IN_GAME_SPELLCARDS)
        return false;
    for (int n = 0; n < g_SpellcardCountPerStage[s.stage]; ++n)
        if (g_SpellcardNumbersPerStage[s.stage][n] == s.spell)
            return Spellcard::GetDifficultyFromSpellCard(s.spell) <= EXTRA;
    return false;
}
}

bool CanOpen()
{
    return !active && !queued && !netplay::IsInRoom() && !netplay::IsLobbyOpen() &&
           g_Supervisor.curState == SupervisorState_TitleScreen &&
           TitleScreen::IosReadyStartMenuCursor() >= 0;
}

bool QueueStart(Settings settings)
{
    if (!CanOpen() || !IsValid(settings)) return false;
    pending = settings;
    queued = true;
    return true;
}

bool StartPending()
{
#if TARGET_OS_SIMULATOR
    static bool probeAttempted;
    if (!probeAttempted && CanOpen())
    {
        probeAttempted = true;
        const char *probe = std::getenv("TH08_IOS_PRACTICE_TEST");
        if (probe && strcmp(probe, "menu") == 0)
            ShowMenu();
        else if (probe && (strcmp(probe, "stage") == 0 || strcmp(probe, "spell") == 0))
        {
            const Settings sample = {STAGE1, NORMAL, SHOT_REIMU_YUKARI,
                strcmp(probe, "spell") == 0 ? g_SpellcardNumbersPerStage[STAGE1][0] : -1,
                2, 3, 80, 100};
            QueueStart(sample);
        }
    }
#endif
    if (!queued) return false;
    queued = false;
    if (!CanOpen()) return false;
    current = pending;
    progress.plst = g_GameManager.plst;
    progress.flsp = g_GameManager.flsp;
    memcpy(progress.catk, g_GameManager.catkData, sizeof(progress.catk));
    memcpy(progress.catk2, g_GameManager.catkData2, sizeof(progress.catk2));
    memcpy(progress.clrd, g_GameManager.clrdData, sizeof(progress.clrd));
    memcpy(progress.pscr, g_GameManager.pscrData, sizeof(progress.pscr));
    active = true;
    g_GameManager.flags.isDemoMode = FALSE;
    g_GameManager.flags.isPracticeMode = TRUE;
    g_GameManager.flags.isSpellPractice = current.spell >= 0;
    g_GameManager.shotType = current.team;
    g_GameManager.fullShotType = 0;
    g_GameManager.currentStage = current.stage;
    g_GameManager.currentSpellCardNumber = current.spell < 0 ? 0 : current.spell;
    g_GameManager.difficulty = current.spell >= 0 ?
        Spellcard::GetDifficultyFromSpellCard(current.spell) : current.difficulty;
    g_GameManager.SetIsReplayWeird(FALSE);
    g_Supervisor.StopAudio();
    g_Supervisor.curState = SupervisorState_GameManager;
    modern::LogStartup("thprac: entering custom practice");
    return true;
}

bool IsActive() { return active; }

void ApplyStartingValues()
{
    if (!active || !g_GameManager.IsPracticeMode() || g_GameManager.IsReplay() || netplay::IsActive())
        return;
    if (current.lives >= 0 && current.spell < 0) g_GameManager.SetLives(current.lives);
    if (current.bombs >= 0 && current.spell < 0) g_GameManager.SetBombCount(current.bombs);
    if (current.power >= 0) g_GameManager.SetPower(current.power);
    if (current.orbs > 0) g_GameManager.AddTimeOrbs(current.orbs);
    char message[168];
    std::snprintf(message, sizeof(message),
                  "thprac: initialized stage=%d spell=%d team=%d difficulty=%d lives=%d bombs=%d power=%d orbs=%d",
                  current.stage, current.spell, current.team, g_GameManager.difficulty,
                  static_cast<int>(g_GameManager.globals->livesRemaining), g_GameManager.GetBombsRemaining(),
                  g_GameManager.GetPower(), g_GameManager.GetTimeOrbs());
    modern::LogStartup(message);
}

void EndRun()
{
    if (!active) return;
    quickRestart = false;
    active = false;
    g_GameManager.plst = progress.plst;
    g_GameManager.flsp = progress.flsp;
    memcpy(g_GameManager.catkData, progress.catk, sizeof(progress.catk));
    memcpy(g_GameManager.catkData2, progress.catk2, sizeof(progress.catk2));
    memcpy(g_GameManager.clrdData, progress.clrd, sizeof(progress.clrd));
    memcpy(g_GameManager.pscrData, progress.pscr, sizeof(progress.pscr));
    // Do not redirect the title to the retail practice screens on exit.
    g_GameManager.flags.isPracticeMode = FALSE;
    g_GameManager.flags.isSpellPractice = FALSE;
    modern::LogStartup("thprac: returned to title; restored normal progress");
}

bool CanQuickRestart()
{
    return active && g_Supervisor.curState == SupervisorState_GameManager &&
           g_GameManager.isInGameMenu != 0 && g_GameManager.showRetryMenu == 0;
}

void RequestQuickRestart() { if (CanQuickRestart()) quickRestart = true; }

bool TakeQuickRestart()
{
    const bool restart = quickRestart && CanQuickRestart();
    quickRestart = false;
    if (restart) modern::LogStartup("thprac: requested quick restart from touch menu");
    return restart;
}
}
}
