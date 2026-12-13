#include "th_pch.h"
#ifdef TH08_IOS
#include "modern/netplay/IosNetplay.hpp"
#include "modern/ios/IosPractice.hpp"
#endif

#include "GameManager.hpp"
#include "AnmManager.hpp"
#include "AsciiManager.hpp"
#include "Background.hpp"
#include "BulletManager.hpp"
#include "EclManager.hpp"
#include "EnemyManager.hpp"
#include "Global.hpp"
#include "Gui.hpp"
#include "ItemManager.hpp"
#include "Player.hpp"
#include "ReplayManager.hpp"
#include "ResultScreen.hpp"
#include "ScoreDat.hpp"
#include "ScreenEffect.hpp"
#include "SoundPlayer.hpp"
#include "Spellcard.hpp"
#ifdef TH08_IOS
#include "modern/ios/ios_touch.hpp"
#endif

namespace th08
{

#if defined(TH08_MODERN_IOS)
namespace
{
u16 g_IosPauseRngSeed;
i16 g_IosReplayTimingMetric;
i32 g_IosPerformanceMetric = 320;
}
#endif

struct RankParams
{
    i32 rank;
    i32 minRank;
    i32 maxRank;
};
C_ASSERT(sizeof(RankParams) == 0xc);

DIFFABLE_STATIC_ARRAY_ASSIGN(RankParams, 6, g_RankParams) = {
    {10, 8, 16},
    {10, 8, 16},
    {8, 8, 12},
    {8, 8, 12},
    {16, 15, 16},
    {16, 15, 16},
};

typedef i32 TimeRequirementRow[4];
DIFFABLE_STATIC_ARRAY_ASSIGN(TimeRequirementRow, MAX_STAGES, g_TimeRequirementParams) = {
    {2000, 2500, 2700, 3000},
    {6500, 7200, 7200, 7200},
    {7500, 8500, 8800, 8800},
    {9999, 9999, 9999, 9999},
    {7500, 8500, 8500, 8500},
    {9999, 9999, 9999, 9999},
    {0, 0, 0, 0},
    {0, 0, 0, 0},
    {0, 0, 0, 0},
};

DIFFABLE_STATIC(GameManager, g_GameManager);
DIFFABLE_STATIC(ChainElem, g_GameManagerCalcChain);
DIFFABLE_STATIC(ChainElem, g_GameManagerDrawChain);

#ifdef TH08_IOS
char g_IosBulletAnmPath[] = "etama.anm";
char g_IosDemoReplayPath[] = "replay/th8_00.rpy";
char g_IosErrorSpellcard[] = "error: spell card initialization failed\n";
char g_IosErrorGui[] = "error: 2D initialization failed\n";
char g_IosErrorEffect[] = "error: effect initialization failed\n";
char g_IosErrorEnemy[] = "error: enemy initialization failed\n";
char g_IosErrorBullet[] = "error: bullet initialization failed\n";
char g_IosErrorBackground[] = "error: background initialization failed\n";
char g_IosErrorPlayer[] = "error: player initialization failed\n";

static const IosSpellPracticeMusic g_IosSpellPracticeMusic[] = {
    {1, 1, "th08_00.mid", 0, 0}, {12, 2, "th08_03.mid", 1, 0},
    {16, 3, "th08_04.mid", 0, 0}, {31, 4, "th08_05.mid", 1, 0},
    {35, 5, "th08_06.mid", 0, 0}, {53, 6, "th08_07.mid", 1, 0},
    {76, 8, "th08_09.mid", 1, 0}, {99, 9, "th08_10.mid", 1, 0},
    {118, 11, "th08_12.mid", 1, 0}, {122, 12, "th08_13.mid", 0, 0},
    {142, 13, "th08_14.mid", 1, 0}, {146, 15, "th08_13b.mid", 2, 1},
    {150, 12, "th08_13.mid", 0, 0}, {170, 14, "th08_15.mid", 1, 0},
    {190, 15, "th08_13b.mid", 2, 1}, {193, 16, "th08_18.mid", 0, 0},
    {204, 17, "th08_19.mid", 1, 0}, {222, 20, "th08_20.mid", 2, 0},
    {-1, 0, "", 0, 0},
};

const IosSpellPracticeMusic *GetIosSpellPracticeMusic(i32 index)
{
    if (index < 0 || index >= static_cast<i32>(ARRAY_SIZE(g_IosSpellPracticeMusic)))
        return NULL;
    return &g_IosSpellPracticeMusic[index];
}

const IosSpellPracticeMusic *FindIosSpellPracticeMusic(i32 spellCardNumber)
{
    for (i32 index = 0; g_IosSpellPracticeMusic[index].lastSpell >= 0; ++index)
    {
        if (spellCardNumber <= g_IosSpellPracticeMusic[index].lastSpell)
            return &g_IosSpellPracticeMusic[index];
    }
    return NULL;
}
#endif

void FUN_00438046();
i32 FUN_0043bbe1();
#if defined(TH08_MODERN_WEB) || defined(TH08_MODERN_IOS)
extern i32 &g_GuiMessageStageMode;
#else
extern i32 g_GuiMessageStageMode;
#endif

// FUNCTION: th08 0x439829
ZunBool GameManager::IsStageClearedWithoutRetries(i32 stage, i32 character, i32 difficulty)
{
    return IS_STAGE_CLEARED(this->clrdData[character].difficultiesClearedWithoutRetries[difficulty], stage);
}

// FUNCTION: th08 0x439856
ZunBool GameManager::IsStageClearedWithRetries(i32 stage, i32 character, i32 difficulty)
{
    return IS_STAGE_CLEARED(this->clrdData[character].difficultiesClearedWithRetries[difficulty], stage);
}

// FUNCTION: th08 0x439916
i32 FUN_00439916(i32 unused)
{
#ifdef TH08_IOS
    const IosSpellPracticeMusic *music =
        FindIosSpellPracticeMusic(static_cast<i32>(g_GameManager.currentSpellCardNumber));
    return music != NULL ? music->alternate : 0;
#else
    i32 i;

    i = 0;
    while (*reinterpret_cast<i32 *>(0x4C7670 + i * 0x14) >= 0)
    {
        if (static_cast<i32>(g_GameManager.currentSpellCardNumber) <=
            *reinterpret_cast<i32 *>(0x4C7670 + i * 0x14))
        {
            return *reinterpret_cast<i32 *>(0x4C7680 + i * 0x14);
        }
        i++;
    }
    return 0;
#endif
}

// FUNCTION: th08 0x439961
i32 FUN_00439961(i32 unused)
{
#ifdef TH08_IOS
    const IosSpellPracticeMusic *music =
        FindIosSpellPracticeMusic(static_cast<i32>(g_GameManager.currentSpellCardNumber));
    return music != NULL ? music->visible : 0;
#else
    i32 i;

    i = 0;
    while (*reinterpret_cast<i32 *>(0x4C7670 + i * 0x14) >= 0)
    {
        if (static_cast<i32>(g_GameManager.currentSpellCardNumber) <=
            *reinterpret_cast<i32 *>(0x4C7670 + i * 0x14))
        {
            return *reinterpret_cast<i32 *>(0x4C767C + i * 0x14);
        }
        i++;
    }
    return 0;
#endif
}

// FUNCTION: th08 0x4399ac
ZunBool GameManager::IsWithinPlayfield(f32 x, f32 y, f32 width, f32 height)
{
    if (width / 2.0f + x < 0.0f)
    {
        return FALSE;
    }
    if (x - width / 2.0f > 384.0f)
    {
        return FALSE;
    }
    if (height / 2.0f + y < 0.0f)
    {
        return FALSE;
    }
    if (y - height / 2.0f > 448.0f)
    {
        return FALSE;
    }

    return TRUE;
}

i32 GameManager::CalcAntiTamperChecksum()
{
    i32 sum;

    // There is zero chance ZUN actually used intptr_t here, but the codegen matches
    // and not making assumptions about pointer size is always nice
    sum = CalcChecksum((u8 *)&g_GameManager.globals->rng1,
                       (intptr_t)&globals->antiTamperValue - (intptr_t)&globals->rng1);
    sum += CalcChecksum((u8 *)&g_GameManager.globals->rng8, sizeof(g_GameManager.globals->rng8));
    sum += CalcChecksum((u8 *)g_GameManager.GetCfg(), sizeof(GameConfiguration));
    sum += CalcChecksum((u8 *)&g_Supervisor.cfg, sizeof(GameConfiguration));
    sum += CalcChecksum((u8 *)&this->hscr, sizeof(Hscr));

    return sum;
}

i32 GameManager::CalcChecksum(u8 *address, i32 size)
{
    i32 sum;
    i32 i;

    for (sum = 0, i = 0; i < size; i++, address++)
    {
        sum += *address;
        g_GameManager.globals->antiTamperValue += g_GameManager.globals->rng8[2];
    }

    return sum;
}



#pragma optimize("t", on)
// FUNCTION: th08 0x421ba0
i32 GameManager::ScaleIntBasedOnRank(i32 upper, i32 lower)
{
    return this->rank * (lower - upper) / 32 + upper;
}
#pragma optimize("", on)

#pragma optimize("t", on)
void GameManager::AddScore(i32 score)
{
    this->globals->score += score / 10;
}
#pragma optimize("", on)

#pragma optimize("t", on)
void GameManager::AddTimeOrbs(i32 amount)
{
    if (amount >= 0 || this->globals->currentTimeOrbs >= -amount)
    {
        this->globals->currentTimeOrbs += amount;
        this->globals->totalTimeOrbs += amount;
        this->hscr.numTimeOrbsCollected += amount;
        this->UpdateAntiTamper();
        if (amount > 0)
        {
            amount = amount + (this->globals->totalTimeOrbs & 1);
            this->globals->pointItemValue += 10 * (amount / 2);
        }
    }
    else
    {
        this->globals->currentTimeOrbs = 0;
    }
}
#pragma optimize("", on)


#pragma optimize("t", on)
i32 GameManager::GetTimeOrbs()
{
    return this->globals->currentTimeOrbs;
}

i32 GameManager::GetLastSpellTimeOrbThreshold()
{
    return this->globals->lastSpellTimeOrbThreshold;
}

#pragma optimize("", on)

i32 GameManager::GetBombsRemaining()
{
    return this->globals->bombsRemaining;
}

#pragma optimize("t", on)
i32 GameManager::GetDeaths()
{
    return this->globals->deaths;
}

i32 GameManager::GetBombsUsed()
{
    return this->globals->bombsUsed;
}
#pragma optimize("", on)

void GameManager::CollectExtend()
{
    if ((i32)this->globals->livesRemaining < 8)
    {
        this->AddLives(1);
        g_SoundPlayer.PlaySoundByIdx(SOUND_1UP, 0);
        this->IncreaseSubrank(200);
        g_Gui.flags.lifeDisplayUpdateFrames = 2;
    }
    else if ((i32)this->globals->bombsRemaining < 8)
    {
        this->AddToBombCount(1);
        g_SoundPlayer.PlaySoundByIdx(SOUND_1UP, 0);
        this->IncreaseSubrank(200);
        g_Gui.flags.bombDisplayUpdateFrames = 2;
    }
}

// FUNCTION: th08 0x439bc7
#define GM_U8(gm, off) (*reinterpret_cast<u8 *>(reinterpret_cast<u8 *>(gm) + (off)))
#define GM_I32(gm, off) (*reinterpret_cast<i32 *>(reinterpret_cast<u8 *>(gm) + (off)))
#define GM_U32(gm, off) (*reinterpret_cast<u32 *>(reinterpret_cast<u8 *>(gm) + (off)))
#define ABS_U8(addr) (*reinterpret_cast<u8 *>(addr))
#define ABS_I8(addr) (*reinterpret_cast<i8 *>(addr))
#define ABS_U16(addr) (*reinterpret_cast<u16 *>(addr))
#define ABS_I16(addr) (*reinterpret_cast<i16 *>(addr))
#define ABS_I32(addr) (*reinterpret_cast<i32 *>(addr))
#define ABS_U32(addr) (*reinterpret_cast<u32 *>(addr))
#define ABS_F32(addr) (*reinterpret_cast<f32 *>(addr))

#pragma var_order(checksum, antiTamperIdx, value, stageIdx, stage, musicIdx, clockTime, anmManager)
ChainCallbackResult GameManager::OnUpdate(GameManager *gameManager)
{
#ifdef TH08_IOS
    if (practice::IsActive() && practice::IsOpen())
        return CHAIN_CALLBACK_RESULT_BREAK;
    if (netplay::IsActive() && !netplay::HasSimulationStep())
    {
        // Keep the loader's progress counter moving without allowing this
        // process to run a gameplay tick before both peers are ready. The
        // worker can finish after Supervisor checked its state this frame.
        if (gameManager->unk38 == 1) ++gameManager->unk3c;
        return CHAIN_CALLBACK_RESULT_BREAK;
    }
#endif
    i32 checksum;
    AnmManager *anmManager;
    i8 clockTime;
    i32 musicIdx;
    i32 stage;
    i32 stageIdx;
    u32 value;
    u32 antiTamperIdx;

    g_GameManager.unk3DB94++;

    if (gameManager->flags.unk5_6 != 0)
    {
        if (gameManager->flags.unk5_6 == 2)
        {
            GM_U32(gameManager, 0x3DBAC) |= 0x60;
            g_GameManager.unk38 = 1;
            g_GameManager.unk3DB9C = -1;

            if (!g_GameManager.flags.isReplay)
        {
            if (g_GameManager.globals->numRetries == 0)
            {
                g_GameManager.clrdData[g_GameManager.shotType].difficultiesClearedWithoutRetries[g_GameManager.difficulty] |=
                    g_GameManager.unk3DDD0;
                g_GameManager.clrdData[SHOT_ALL].difficultiesClearedWithoutRetries[g_GameManager.difficulty] |= g_GameManager.unk3DDD0;
            }
            g_GameManager.clrdData[g_GameManager.shotType].difficultiesClearedWithRetries[g_GameManager.difficulty] |=
                g_GameManager.unk3DDD0;
            g_GameManager.clrdData[SHOT_ALL].difficultiesClearedWithRetries[g_GameManager.difficulty] |= g_GameManager.unk3DDD0;
        }
        gameManager->globals->displayScore = gameManager->globals->score;

        if (gameManager->flags.isPracticeMode)
            {
                g_GameManager.globals->displayScore = g_GameManager.globals->score;
                g_GameManager.unk3DB9C = 6;
                return CHAIN_CALLBACK_RESULT_BREAK;
            }

        if (g_GameManager.currentStage != STAGE6A && g_GameManager.currentStage != STAGE6B &&
            g_GameManager.currentStage != EXTRASTAGE)
        {
            if (g_GameManager.flags.isReplay)
            {
                stage = 0;
                for (stageIdx = g_GameManager.currentStage + 1; stageIdx < MAX_STAGES; stageIdx++)
                {
                    if (static_cast<ZunBool>(g_ReplayManager->replayData->header.stageReplayData[stageIdx] != NULL))
                    {
                        stage = stageIdx;
                        break;
                    }
                }
                if (stage == 0)
                    g_Supervisor.curState = SupervisorState_FinishReplay;
                else
                {
                    g_GameManager.currentStage = stage;
                    g_Supervisor.curState = SupervisorState_GameManagerReInit;
                }
            }
            else
            {
                clockTime = (i8)g_GameManager.globals->clockTime;
                if (clockTime >= 12)
                {
                    g_GameManager.flags.unk4 = 0;
                    g_GameManager.unk3DB9C = 9;
                    return CHAIN_CALLBACK_RESULT_BREAK;
                }
                g_GameManager.AdvanceToNextStage();
                g_Supervisor.curState = SupervisorState_GameManagerReInit;
            }
        }
        else if (g_GameManager.flags.isReplay)
        {
            g_GameManager.unk3DB9C = 7;
        }
        else if (g_GameManager.difficulty >= 4)
        {
            if (g_GameManager.difficulty == 4)
            {
                g_GameManager.clrdData[g_GameManager.shotType].difficultiesClearedWithoutRetries[g_GameManager.difficulty] |= 0x8000;
                g_GameManager.clrdData[SHOT_ALL].difficultiesClearedWithRetries[g_GameManager.difficulty] |= 0x8000;
            }
            g_GameManager.plst.playDataByDifficulty[g_GameManager.difficulty].clears++;
            g_GameManager.flags.unk4 = 1;
            g_GameManager.globals->displayScore = g_GameManager.globals->score;
            g_GameManager.unk3DB9C = 6;
            return CHAIN_CALLBACK_RESULT_BREAK;
        }
        else
        {
            g_GameManager.flags.unk4 = 1;
            g_GameManager.unk3DB9C = 9;
            return CHAIN_CALLBACK_RESULT_BREAK;
        }

            if (g_GameManager.unk3DB9C < 0)
                g_Gui.FUN_00438f58();
        }

        if ((((g_CurFrameInput & 0x1001) != 0) && ((g_CurFrameInput & 0x1001) != (g_LastFrameInput & 0x1001))) ||
            g_GameManager.flags.isReplay || g_GameManager.currentStage == STAGE6A ||
            g_GameManager.currentStage == STAGE6B || g_GameManager.currentStage == EXTRASTAGE)
        {
            GM_U32(gameManager, 0x3DBAC) &= ~0x60U;
            if (g_GameManager.unk3DB9C >= 0)
                g_Supervisor.curState = g_GameManager.unk3DB9C;
        }
    }

    if (gameManager->unk38 != 0)
    {
        if (gameManager->unk38 == 2)
            return CHAIN_CALLBACK_RESULT_EXIT_GAME_SUCCESS;
        gameManager->unk3c++;
        return CHAIN_CALLBACK_RESULT_BREAK;
    }

    if (gameManager->unk3de28 != 0)
    {
        FUN_00438046();
        g_AnmManager->ReleaseSurface(8);
#if !defined(TH08_MODERN_IOS)
        ABS_I32(0x17CEA54) = 0;
#endif
        if (gameManager->unk3de28 == 1)
        {
            if (!g_GameManager.flags.isSpellPractice)
            {
                #ifdef TH08_IOS
                g_Supervisor.PlayMusic(0, reinterpret_cast<char *>(
                    static_cast<intptr_t>(GetIosStageMusicContext(g_GameManager.currentStage, 0))));
                #else
                g_Supervisor.PlayMusic(0, reinterpret_cast<char *>(*reinterpret_cast<u32 *>(0x4C7240 + g_GameManager.currentStage * 0x0c)));
                #endif
            }
            else
            {
                #ifdef TH08_IOS
                const IosSpellPracticeMusic *music =
                    FindIosSpellPracticeMusic(g_GameManager.currentSpellCardNumber);
                if (music != NULL)
                    g_Supervisor.PlayMusic(0, reinterpret_cast<char *>(static_cast<intptr_t>(music->track)));
                #else
                musicIdx = 0;
                while (*reinterpret_cast<i32 *>(0x4C7670 + musicIdx * 0x14) >= 0)
                {
                    if (g_GameManager.currentSpellCardNumber <= *reinterpret_cast<i32 *>(0x4C7670 + musicIdx * 0x14))
                    {
                        g_Supervisor.PlayMusic(0, reinterpret_cast<char *>(*reinterpret_cast<u32 *>(0x4C7674 + musicIdx * 0x14)));
                        break;
                    }
                    musicIdx++;
                }
                #endif
            }
        }
        gameManager->unk3de28 = 0;
    }

    if (!gameManager->showRetryMenu && !gameManager->isInGameMenu && !gameManager->flags.isDemoMode &&
        !gameManager->unk2D && (g_CurFrameInput & TH_BUTTON_MENU) &&
        (g_CurFrameInput & TH_BUTTON_MENU) != (g_LastFrameInput & TH_BUTTON_MENU))
    {
        gameManager->isInGameMenu = 1;
        g_GameManager.arcadeRegionTopLeftPos.x = 32.0f;
        g_GameManager.arcadeRegionTopLeftPos.y = 16.0f;
        g_GameManager.arcadeRegionSize.x = 384.0f;
        g_GameManager.arcadeRegionSize.y = 448.0f;
        gameManager->unk3DB98 = 1;
        g_SoundPlayer.QueueCommand(6, 0, "Pause");
        g_SoundPlayer.PlaySoundByIdx(SOUND_PAUSE, 0);
        g_Supervisor.UpdateGameTime();
#if defined(TH08_MODERN_IOS)
        g_IosPauseRngSeed = *reinterpret_cast<u16 *>(&g_Rng);
#else
        *reinterpret_cast<u16 *>(0x164D522) = *reinterpret_cast<u16 *>(&g_Rng);
#endif
        gameManager->hscr.numPauses++;
        g_GameManager.UpdateAntiTamper();
#if defined(TH08_MODERN_IOS)
        *reinterpret_cast<u16 *>(&g_Rng) = g_IosPauseRngSeed;
#else
        *reinterpret_cast<u16 *>(&g_Rng) = *reinterpret_cast<u16 *>(0x164D522);
#endif
    }

#if !defined(TH08_MODERN_IOS)
    ABS_I32(0x17CE820) = (i32)gameManager->arcadeRegionTopLeftPos.x;
    ABS_I32(0x17CE824) = (i32)gameManager->arcadeRegionTopLeftPos.y;
    ABS_I32(0x17CE828) = (i32)gameManager->arcadeRegionSize.x;
    ABS_I32(0x17CE82C) = (i32)gameManager->arcadeRegionSize.y;
    ABS_F32(0x17CE830) = 0.0f;
    ABS_F32(0x17CE834) = 1.0f;
#endif
    anmManager = g_AnmManager;
    anmManager->cameraMode |= AnmCameraMode_Unset;

    if (g_GameManager.flags.isReplay && g_GameManager.replayMode == 1 && !g_Gui.IsDialogPresent())
    {
        gameManager->unk3de08++;
#if defined(TH08_MODERN_IOS)
#define TH08_REPLAY_TIMING_METRIC g_IosReplayTimingMetric
#else
#define TH08_REPLAY_TIMING_METRIC ABS_I16(0x17CE8F0)
#endif
        if ((TH08_REPLAY_TIMING_METRIC < 20 && gameManager->unk3de08 % 3 != 0) ||
            (TH08_REPLAY_TIMING_METRIC >= 20 && TH08_REPLAY_TIMING_METRIC < 30 && gameManager->unk3de08 % 2 != 0) ||
            (TH08_REPLAY_TIMING_METRIC >= 30 && TH08_REPLAY_TIMING_METRIC < 40 && gameManager->unk3de08 % 3 == 0) ||
            (TH08_REPLAY_TIMING_METRIC >= 40 && TH08_REPLAY_TIMING_METRIC < 50 && gameManager->unk3de08 % 6 == 0))
            return CHAIN_CALLBACK_RESULT_BREAK;
#undef TH08_REPLAY_TIMING_METRIC
    }

    if (gameManager->flags.isDemoMode)
    {
        if ((g_CurFrameInput & TH_BUTTON_ANY) != 0 &&
            (g_CurFrameInput & TH_BUTTON_ANY) != (g_LastFrameInput & TH_BUTTON_ANY))
            g_Supervisor.curState = SupervisorState_TitleScreen;
        gameManager->demoFrameCount++;
        if ((gameManager->currentDemoReplay == 0 && gameManager->demoFrameCount == 6000) ||
            (gameManager->currentDemoReplay == 1 && gameManager->demoFrameCount == 4800) ||
            (gameManager->currentDemoReplay == 2 && gameManager->demoFrameCount == 4920) ||
            (gameManager->currentDemoReplay == 3 && gameManager->demoFrameCount == 6900))
        {
            ScreenEffect::RegisterChain(SCREEN_EFFECT_ARCADE_FADE_OUT, 120, 0, 0, 0, 21);
            g_Supervisor.FadeOutMusic(3.0f);
        }
        if ((gameManager->currentDemoReplay == 0 && gameManager->demoFrameCount >= 6120) ||
            (gameManager->currentDemoReplay == 1 && gameManager->demoFrameCount >= 4920) ||
            (gameManager->currentDemoReplay == 2 && gameManager->demoFrameCount >= 5040) ||
            (gameManager->currentDemoReplay == 3 && gameManager->demoFrameCount == 7020))
        {
            g_Supervisor.curState = SupervisorState_TitleScreen;
            return CHAIN_CALLBACK_RESULT_BREAK;
        }
    }

    g_GameManager.globals->antiTamperValue = g_GameManager.globals->rng1[2];
    checksum = gameManager->CalcAntiTamperChecksum();
    g_GameManager.antiTamperExpectedValue = (f32)checksum + g_GameManager.globals->rng7[3];

    for (antiTamperIdx = 0; antiTamperIdx < 7; ++antiTamperIdx)
        if (gameManager->globals->rng1[antiTamperIdx] < 6543 || gameManager->globals->rng1[antiTamperIdx] > 106543)
            g_GameManager.antiTamperExpectedValue = -9999.0f;
    for (antiTamperIdx = 0; antiTamperIdx < 2; ++antiTamperIdx)
        if (gameManager->globals->rng3[antiTamperIdx] < 6543.0f || gameManager->globals->rng3[antiTamperIdx] > 106543.0f)
            g_GameManager.antiTamperExpectedValue = -9999.0f;

    gameManager->flags.unk2 = !gameManager->showRetryMenu && !gameManager->isInGameMenu;

    for (antiTamperIdx = 0; antiTamperIdx < 2; ++antiTamperIdx)
        if (gameManager->globals->rng2[antiTamperIdx] < 6543.0f || gameManager->globals->rng2[antiTamperIdx] > 106543.0f)
            g_GameManager.antiTamperExpectedValue = -9999.0f;
    for (antiTamperIdx = 0; antiTamperIdx < 8; ++antiTamperIdx)
        if (gameManager->globals->rng7[antiTamperIdx] < 6543 || gameManager->globals->rng7[antiTamperIdx] > 106543)
            g_GameManager.antiTamperExpectedValue = -9999.0f;

#if defined(TH08_MODERN_IOS)
    g_Supervisor.d3dDevice->Clear(0, NULL, D3DCLEAR_ZBUFFER, 0, 1.0f, 0);
#else
    g_Supervisor.d3dDevice->Clear(0, NULL, D3DCLEAR_ZBUFFER, ABS_U32(0x4E4B24), 1.0f, 0);
#endif

    if (gameManager->isInGameMenu == 1 || gameManager->isInGameMenu == 2 || gameManager->showRetryMenu)
        return CHAIN_CALLBACK_RESULT_BREAK;

    if (gameManager->globals->score >= 1000000000U)
        gameManager->globals->score = 999999999U;

    if (gameManager->globals->displayScore != gameManager->globals->score)
    {
        if (gameManager->globals->score < gameManager->globals->displayScore)
            gameManager->globals->score = gameManager->globals->displayScore;
        value = (gameManager->globals->score - gameManager->globals->displayScore) >> 5;
        if (value >= 578910)
            value = 578910;
        else if (value == 0)
            value = 1;
        if (gameManager->globals->unk0x10 < value)
            gameManager->globals->unk0x10 = value;
        if (gameManager->globals->displayScore + gameManager->globals->unk0x10 > gameManager->globals->score)
            gameManager->globals->unk0x10 = gameManager->globals->score - gameManager->globals->displayScore;
        gameManager->globals->displayScore += gameManager->globals->unk0x10;
        if (gameManager->globals->displayScore >= gameManager->globals->score)
        {
            gameManager->globals->unk0x10 = 0;
            gameManager->globals->displayScore = gameManager->globals->score;
        }
        if (gameManager->globals->displayedHighScore < gameManager->globals->displayScore)
        {
            gameManager->globals->displayedHighScore = gameManager->globals->displayScore;
            gameManager->globals->continuesUsedInHighScore = gameManager->globals->numRetries;
        }
    }

    for (antiTamperIdx = 0; antiTamperIdx < 3; ++antiTamperIdx)
        if (gameManager->globals->rng4[antiTamperIdx] < 6543.0f || gameManager->globals->rng4[antiTamperIdx] > 106543.0f)
            g_GameManager.antiTamperExpectedValue = -9999.0f;
    for (antiTamperIdx = 0; antiTamperIdx < 2; ++antiTamperIdx)
        if (gameManager->globals->rng5[antiTamperIdx] < 6543.0f || gameManager->globals->rng5[antiTamperIdx] > 106543.0f)
            g_GameManager.antiTamperExpectedValue = -9999.0f;
    for (antiTamperIdx = 0; antiTamperIdx < 5; ++antiTamperIdx)
        if (gameManager->globals->rng8[antiTamperIdx] < 6543 || gameManager->globals->rng8[antiTamperIdx] > 106543)
            g_GameManager.antiTamperExpectedValue = -9999.0f;

    if (*reinterpret_cast<u8 *>(reinterpret_cast<u8 *>(g_GameManager.GetCfg()) + 0x25))
    {
        g_GameManager.unk2D = 0;
        gameManager->unk3de08++;
#if defined(TH08_MODERN_IOS)
#define TH08_PERFORMANCE_METRIC g_IosPerformanceMetric
#else
#define TH08_PERFORMANCE_METRIC ABS_I32(0x160F3C8)
#endif
        if ((TH08_PERFORMANCE_METRIC >= 320 && gameManager->unk3de08 % 3 == 0) ||
            (TH08_PERFORMANCE_METRIC < 320 && TH08_PERFORMANCE_METRIC >= 224 && gameManager->unk3de08 % 4 == 0) ||
            (TH08_PERFORMANCE_METRIC < 224 && TH08_PERFORMANCE_METRIC >= 128 && gameManager->unk3de08 % 5 == 0))
        {
            g_GameManager.unk2D = 1;
            return CHAIN_CALLBACK_RESULT_BREAK;
        }
        if (TH08_PERFORMANCE_METRIC < 128)
            gameManager->unk3de08 = 0;
#undef TH08_PERFORMANCE_METRIC
    }

    g_GameManager.IsTampered();
    gameManager->unk3ddc0++;
    return CHAIN_CALLBACK_RESULT_CONTINUE;
}

#undef ABS_F32
#undef ABS_U32
#undef ABS_I32
#undef ABS_I16
#undef ABS_U16
#undef ABS_I8
#undef ABS_U8
#undef GM_U32
#undef GM_I32
#undef GM_U8

// FUNCTION: th08 0x43aa03
ChainCallbackResult GameManager::OnDraw(GameManager *gameManager)
{
    if (gameManager->isInGameMenu)
    {
        gameManager->isInGameMenu = 2;
    }
    if (g_Supervisor.curState != SupervisorState_GameManager)
    {
        return CHAIN_CALLBACK_RESULT_BREAK;
    }
    if (gameManager->flags.unk5_6 == 1)
    {
        return CHAIN_CALLBACK_RESULT_BREAK;
    }
    if (gameManager->unk38)
    {
        return CHAIN_CALLBACK_RESULT_BREAK;
    }
    return CHAIN_CALLBACK_RESULT_CONTINUE;
}

// FUNCTION: th08 0x43aa5c
ZunResult GameManager::RegisterChain()
{
    GameManager *mgr = &g_GameManager;

    g_GameManagerCalcChain.callback = (ChainCallback)GameManager::OnUpdate;
    g_GameManagerCalcChain.addedCallback = NULL;
    g_GameManagerCalcChain.deletedCallback = NULL;
    g_GameManagerCalcChain.addedCallback = (ChainLifetimeCallback)GameManager::AddedCallback;
    g_GameManagerCalcChain.deletedCallback = (ChainLifetimeCallback)GameManager::DeletedCallback;
    g_GameManagerCalcChain.arg = mgr;
    mgr->unk3ddc0 = 0;
    if (g_Chain.AddToCalcChain(&g_GameManagerCalcChain, 2))
    {
        return ZUN_ERROR;
    }

    g_GameManagerDrawChain.callback = (ChainCallback)GameManager::OnDraw;
    g_GameManagerDrawChain.addedCallback = NULL;
    g_GameManagerDrawChain.deletedCallback = NULL;
    g_GameManagerDrawChain.arg = mgr;
    g_Chain.AddToDrawChain(&g_GameManagerDrawChain, 5);
    return ZUN_SUCCESS;
}

// FUNCTION: th08 0x43aaf4
ZunResult GameManager::AddedCallback(GameManager *gameManager)
{
    if (g_Supervisor.curState != SupervisorState_GameManagerReInit &&
        g_Supervisor.curState != SupervisorState_SpellcardPracticeRestart &&
        g_Supervisor.curState != SupervisorState_GameManagerNextStageWeird)
    {
        g_Supervisor.unk164 = TRUE;
    }
    else
    {
        g_Supervisor.unk164 = FALSE;
    }
    g_GameManager.unk38 = 1;

    if (g_Supervisor.wantedState2 == SupervisorState_TitleScreen)
    {
        Float3 position;

        position.x = 500.0f;
        position.y = 440.0f;
        position.z = 0.0f;
        g_Supervisor.SetupLoadingVmsAndInitCapture(&position);
        g_Supervisor.StartEffect(0);
    }
    else
    {
        Float3 position;

        position.x = 280.0f;
        position.y = 430.0f;
        position.z = 0.0f;
        g_Supervisor.SetupLoadingVmsAndInitCapture(&position);
    }

    if (gameManager->flags.unk5_6 >= 2)
    {
        gameManager->flags.unk5_6 = 1;
    }
#ifdef TH08_IOS
    if (netplay::IsActive())
        netplay::BeginStage();
#endif
    g_Supervisor.ThreadStart((LPTHREAD_START_ROUTINE)GameManager::GameplaySetupThread, NULL);
    return ZUN_SUCCESS;
}

#define GM_BYTE(gm, off) (*reinterpret_cast<u8 *>(reinterpret_cast<u8 *>(gm) + (off)))
#define GM_WORD(gm, off) (*reinterpret_cast<u16 *>(reinterpret_cast<u8 *>(gm) + (off)))
#define GM_I32(gm, off) (*reinterpret_cast<i32 *>(reinterpret_cast<u8 *>(gm) + (off)))
#define GM_U32(gm, off) (*reinterpret_cast<u32 *>(reinterpret_cast<u8 *>(gm) + (off)))
#define CFG_BYTE(gm, off) (*reinterpret_cast<u8 *>(reinterpret_cast<u8 *>((gm)->GetCfg()) + (off)))
#define GLOBAL_BYTE(gm, off) (*reinterpret_cast<u8 *>(reinterpret_cast<u8 *>((gm)->GetGlobals()) + (off)))
#define GLOBAL_WORD(gm, off) (*reinterpret_cast<u16 *>(reinterpret_cast<u8 *>((gm)->GetGlobals()) + (off)))
#define GLOBAL_I32(gm, off) (*reinterpret_cast<i32 *>(reinterpret_cast<u8 *>((gm)->GetGlobals()) + (off)))
#define GLOBAL_U32(gm, off) (*reinterpret_cast<u32 *>(reinterpret_cast<u8 *>((gm)->GetGlobals()) + (off)))
#define GLOBAL_F32(gm, off) (*reinterpret_cast<f32 *>(reinterpret_cast<u8 *>((gm)->GetGlobals()) + (off)))

struct SetupPlayCountTable
{
    u8 prefix[0x2C];
    PlstPlayCounts counts[MAX_DIFFICULTIES + 2];
};
C_ASSERT(offsetof(SetupPlayCountTable, counts) == 0x2C);

// FUNCTION: th08 0x43abd7
#pragma var_order(gameManager, size, replaySeed, i, oldCfg, oldGlobals, newCfg, newGlobals, allocation, stageMode, configMode)
void __fastcall GameManager::GameplaySetupThread(void *unused)
{
    GameManager *gameManager;
    u32 size;
    u16 replaySeed;
    i32 i;
    GameConfiguration *oldCfg;
    ZunGlobals *oldGlobals;
    GameConfiguration *newCfg;
    ZunGlobals *newGlobals;
    void *allocation;
    i32 stageMode;
    i32 configMode;

    gameManager = &g_GameManager;
    gameManager->unk3c = 0;
    g_Supervisor.systemTime = timeGetTime();

    gameManager->unk3DDD0 = static_cast<u16>(1 << gameManager->currentStage);
    gameManager->currentStage2 = gameManager->currentStage;
    if (gameManager->difficulty < 4)
        gameManager->difficultyMask = 1 << gameManager->difficulty;
    else
        gameManager->difficultyMask = 0xf;

    gameManager->unk3dbaa = gameManager->shotType + gameManager->fullShotType;
    g_Supervisor.framerateMultiplier = 1.0f;
    GM_U32(gameManager, 0x3DBAC) &= ~0x400U;

    if (g_Supervisor.unk164 || gameManager->flags.isSpellPractice ||
        g_GameManager.flags.isPracticeMode || g_GameManager.difficulty >= 4)
    {
        if (gameManager->cfg)
        {
            oldCfg = gameManager->cfg;
            operator delete(oldCfg);
            gameManager->cfg = NULL;
        }
        if (gameManager->globals)
        {
            oldGlobals = gameManager->globals;
            operator delete(oldGlobals);
            gameManager->globals = NULL;
        }

#ifdef TH08_IOS
        if (netplay::IsActive())
            g_Rng.SetSeed(netplay::Seed());
#endif
        size = g_Rng.GetRandomU32InRange(0xffff) + 16;
        allocation = malloc(size);
#ifdef TH08_IOS
        // The retail executable briefly stored this decoy allocation in a
        // 32-bit field before freeing it. Keeping the native pointer local is
        // required on arm64; truncating it makes free() reject the address.
        gameManager->unk0x0 = 0;
        modern::LogStartup("gameplay: anti-tamper storage allocated");
#else
        gameManager->unk0x0 = reinterpret_cast<i32>(allocation);
#endif
        newCfg = static_cast<GameConfiguration *>(operator new(sizeof(GameConfiguration)));
        gameManager->cfg = newCfg;
        newGlobals = static_cast<ZunGlobals *>(operator new(sizeof(ZunGlobals)));
        gameManager->globals = newGlobals;
        GameManager::InitializeAntiTamper();
        *gameManager->cfg = g_Supervisor.cfg;
#ifdef TH08_IOS
        if (netplay::IsActive())
        {
            gameManager->cfg->lifeCount = 2;
            gameManager->cfg->slowMode = 0;
        }
#endif
#ifndef TH08_IOS
        allocation = reinterpret_cast<void *>(gameManager->unk0x0);
#endif
        free(allocation);
#ifdef TH08_IOS
        modern::LogStartup("gameplay: anti-tamper storage released");
#endif

        gameManager->character = 0;
        GLOBAL_WORD(gameManager, 0x22) = 0;
        if (g_GameManager.currentStage == 8)
            stageMode = 6;
        else
            stageMode = 0;
        GLOBAL_BYTE(gameManager, 0x28) = static_cast<u8>(stageMode);
        if (g_GameManager.difficulty >= 4)
            CFG_BYTE(gameManager, 0x1c) = 2;
        if (g_GameManager.flags.isPracticeMode)
            CFG_BYTE(gameManager, 0x1c) = 8;

        if (Player::RegisterChain(0)
#ifdef TH08_IOS
            || (netplay::IsActive() && Player::RegisterSecondPlayerChain())
#endif
            )
        {
            if (g_Supervisor.subthreadCloseRequestActive)
                goto thread_done;
            #ifdef TH08_IOS
            g_GameErrorContext.Log(g_IosErrorPlayer);
            #else
            g_GameErrorContext.Log(reinterpret_cast<char *>(0x4B5930));
            #endif
            goto setup_error;
        }

        if (!g_GameManager.flags.isReplay)
        {
            configMode = CFG_BYTE(gameManager, 0x1c);
            *reinterpret_cast<f32 *>(reinterpret_cast<u8 *>(g_GameManager.GetGlobals()) + 0x74) =
                static_cast<f32>(configMode);
            g_GameManager.UpdateAntiTamper();
            g_GameManager.SetBombCount(static_cast<i32>(
                *reinterpret_cast<f32 *>(reinterpret_cast<u8 *>(g_Player.GetPrimaryShtFile()) + 4)));
        }

        gameManager->InitArcadeRegionParams();
        GLOBAL_F32(gameManager, 0x98) = 0.0f;
        gameManager->UpdateAntiTamper();
        gameManager->unk3de04 = 0;
        gameManager->unk3DBA4 = 0;
        gameManager->unk3DBA0 = 0;
        GLOBAL_I32(gameManager, 0x00) = 0;
        GLOBAL_I32(gameManager, 0x08) = 0;
        GLOBAL_I32(gameManager, 0x10) = 0;
        GLOBAL_I32(gameManager, 0x14) = 100000;
        GLOBAL_BYTE(gameManager, 0x29) = 0;
        GLOBAL_I32(gameManager, 0x0c) = 0;
        GLOBAL_I32(gameManager, 0x30) = 0;

        if (gameManager->difficulty >= 4 || gameManager->flags.isPracticeMode ||
            gameManager->flags.isSpellPractice)
            CFG_BYTE(gameManager, 0x25) = 0;

        switch (g_GameManager.difficulty)
        {
        case 0:
            GLOBAL_I32(gameManager, 0x24) = 60000;
            break;
        case 1:
            GLOBAL_I32(gameManager, 0x24) = 100000;
            break;
        case 2:
            GLOBAL_I32(gameManager, 0x24) = 200000;
            break;
        case 3:
            GLOBAL_I32(gameManager, 0x24) = 300000;
            break;
        case 4:
            GLOBAL_I32(gameManager, 0x24) = 300000;
            break;
        }
        GLOBAL_I32(gameManager, 0x34) = 0;
        ItemManager::UpdatePointItemExtendThreshold();
        if (FUN_0043bbe1())
            goto setup_error;

        gameManager->InitRankParams();
        GLOBAL_F32(gameManager, 0x64) = 0.0f;
        GLOBAL_F32(gameManager, 0x68) = 0.0f;
        gameManager->UpdateAntiTamper();
        GLOBAL_F32(gameManager, 0x84) = 0.0f;
        GLOBAL_F32(gameManager, 0x88) = 0.0f;
        gameManager->UpdateAntiTamper();
        GLOBAL_I32(gameManager, 0x1c) = 0;
        gameManager->unk3de10 = 0;
        gameManager->unk3de18 = 0;
        gameManager->unk3de1c = 0;

        if (!g_GameManager.flags.isReplay && !g_GameManager.flags.isSpellPractice)
        {
            if (!CFG_BYTE(gameManager, 0x25))
            {
                IncrementTruncate(&g_GameManager.plst.playDataByDifficulty[g_GameManager.difficulty].attemptsTotal, 999999);
                IncrementTruncate(&reinterpret_cast<SetupPlayCountTable *>(&g_GameManager.plst)->counts[MAX_DIFFICULTIES + 1].attemptsTotal, 999999);
                IncrementTruncate(reinterpret_cast<u32 *>(&g_GameManager.plst.playDataByDifficulty[g_GameManager.difficulty].attemptsPerCharacter[gameManager->shotType]), 999999);
                IncrementTruncate(reinterpret_cast<u32 *>(&g_GameManager.plst.playDataTotals.attemptsPerCharacter[gameManager->shotType]), 999999);
                if (g_Supervisor.curState == 10)
                {
                    IncrementTruncate(reinterpret_cast<u32 *>(&g_GameManager.plst.playDataByDifficulty[g_GameManager.difficulty].unk0x34), 999999);
                    IncrementTruncate(reinterpret_cast<u32 *>(&reinterpret_cast<SetupPlayCountTable *>(&g_GameManager.plst)->counts[MAX_DIFFICULTIES + 1].unk0x34), 999999);
                }
                if (g_GameManager.flags.isPracticeMode && !g_GameManager.flags.isSpellPractice)
                {
                    IncrementTruncate(reinterpret_cast<u32 *>(&g_GameManager.plst.playDataByDifficulty[g_GameManager.difficulty].practices), 999999);
                    IncrementTruncate(reinterpret_cast<u32 *>(&reinterpret_cast<SetupPlayCountTable *>(&g_GameManager.plst)->counts[MAX_DIFFICULTIES + 1].practices), 999999);
                }
            }
        }
        else
        {
            CFG_BYTE(gameManager, 0x25) = 0;
        }
    }
    else
    {
        GLOBAL_I32(gameManager, 0x00) = GLOBAL_I32(gameManager, 0x08);
        GLOBAL_I32(gameManager, 0x10) = 0;
        GLOBAL_F32(gameManager, 0x68) = 0.0f;
        gameManager->UpdateAntiTamper();
        GLOBAL_F32(gameManager, 0x88) = 0.0f;
        gameManager->UpdateAntiTamper();
        if (Player::RegisterChain(0)
#ifdef TH08_IOS
            || (netplay::IsActive() && Player::RegisterSecondPlayerChain())
#endif
            )
        {
            if (g_Supervisor.subthreadCloseRequestActive)
                goto thread_done;
            #ifdef TH08_IOS
            g_GameErrorContext.Log(g_IosErrorPlayer);
            #else
            g_GameErrorContext.Log(reinterpret_cast<char *>(0x4B5930));
            #endif
            goto setup_error;
        }
    }

    gameManager->subRank = 0;
    GLOBAL_I32(gameManager, 0x2c) = 0;
    GLOBAL_I32(gameManager, 0x04) = 0;
    gameManager->isInGameMenu = 0;
    GM_U32(gameManager, 0x3DBAC) &= ~0x180U;
    GM_U32(gameManager, 0x3DBAC) &= ~0x2000U;
    gameManager->unk3de14 = 0;
    gameManager->unk3de20 = 0;
    gameManager->unk3de24 = 0;
    GLOBAL_WORD(gameManager, 0x20) = GLOBAL_WORD(gameManager, 0x22);
    GLOBAL_I32(gameManager, 0x3c) = 0;
    GLOBAL_I32(gameManager, 0x44) = 0;
    if (!g_GameManager.flags.isSpellPractice)
        GLOBAL_I32(gameManager, 0x40) = g_TimeRequirementParams[gameManager->currentStage][g_GameManager.difficulty];
    else
        GLOBAL_I32(gameManager, 0x40) = 0;

    if (gameManager->flags.isPracticeMode)
    {
        if (!gameManager->flags.isSpellPractice)
        {
            switch (gameManager->currentStage)
            {
            case 0:
                GLOBAL_F32(gameManager, 0x98) = 0.0f;
                gameManager->UpdateAntiTamper();
                break;
            case 1:
                GLOBAL_F32(gameManager, 0x98) = 112.0f;
                gameManager->UpdateAntiTamper();
                break;
            default:
                GLOBAL_F32(gameManager, 0x98) = 128.0f;
                gameManager->UpdateAntiTamper();
                break;
            }
        }
        else
        {
            if (gameManager->currentSpellCardNumber <= 1)
            {
                GLOBAL_F32(gameManager, 0x98) = 30.0f;
                gameManager->UpdateAntiTamper();
            }
            else if (gameManager->currentSpellCardNumber <= 12)
            {
                GLOBAL_F32(gameManager, 0x98) = 80.0f;
                gameManager->UpdateAntiTamper();
            }
            else
            {
                GLOBAL_F32(gameManager, 0x98) = 128.0f;
                gameManager->UpdateAntiTamper();
            }
        }
    }

#ifdef TH08_IOS
    practice::ApplyStartingValues();
#endif
    if (g_GameManager.flags.isReplay)
    {
        gameManager->InitRankParams();
        ReplayManager::RegisterChain(1, g_GameManager.replayFilename);
        replaySeed = *reinterpret_cast<u16 *>(&g_Rng);
        gameManager->UpdateAntiTamper();
        *reinterpret_cast<u16 *>(&g_Rng) = replaySeed;
    }
    *reinterpret_cast<u16 *>(&gameManager->unk3ddbc) = *reinterpret_cast<u16 *>(&g_Rng);

    if (Background::RegisterChain(gameManager->currentStage))
    {
        if (g_Supervisor.subthreadCloseRequestActive)
            goto thread_done;
        #ifdef TH08_IOS
        g_GameErrorContext.Log(g_IosErrorBackground);
        #else
        g_GameErrorContext.Log(reinterpret_cast<char *>(0x4B5904));
        #endif
        goto setup_error;
    }
    #ifdef TH08_IOS
    if (BulletManager::RegisterChain(g_IosBulletAnmPath))
    #else
    if (BulletManager::RegisterChain(reinterpret_cast<char *>(0x4B4CA0)))
    #endif
    {
        if (g_Supervisor.subthreadCloseRequestActive)
            goto thread_done;
        #ifdef TH08_IOS
        g_GameErrorContext.Log(g_IosErrorBullet);
        #else
        g_GameErrorContext.Log(reinterpret_cast<char *>(0x4B58DC));
        #endif
        goto setup_error;
    }
    if (EnemyManager::RegisterChain())
    {
        if (g_Supervisor.subthreadCloseRequestActive)
            goto thread_done;
        #ifdef TH08_IOS
        g_GameErrorContext.Log(g_IosErrorEnemy);
        #else
        g_GameErrorContext.Log(reinterpret_cast<char *>(0x4B58B8));
        #endif
        goto setup_error;
    }
    if (EffectManager::RegisterChain())
    {
        if (g_Supervisor.subthreadCloseRequestActive)
            goto thread_done;
        #ifdef TH08_IOS
        g_GameErrorContext.Log(g_IosErrorEffect);
        #else
        g_GameErrorContext.Log(reinterpret_cast<char *>(0x4B588C));
        #endif
        goto setup_error;
    }
    if (Gui::RegisterChain())
    {
        if (g_Supervisor.subthreadCloseRequestActive)
            goto thread_done;
        #ifdef TH08_IOS
        g_GameErrorContext.Log(g_IosErrorGui);
        #else
        g_GameErrorContext.Log(reinterpret_cast<char *>(0x4B5864));
        #endif
        goto setup_error;
    }
    if (Spellcard::RegisterChain())
    {
        if (g_Supervisor.subthreadCloseRequestActive)
            goto thread_done;
        #ifdef TH08_IOS
        g_GameErrorContext.Log(g_IosErrorSpellcard);
        #else
        g_GameErrorContext.Log(reinterpret_cast<char *>(0x4B5834));
        #endif
        goto setup_error;
    }

    if (!g_GameManager.flags.isReplay)
        #ifdef TH08_IOS
        ReplayManager::RegisterChain(0, g_IosDemoReplayPath);
        #else
        ReplayManager::RegisterChain(0, reinterpret_cast<const char *>(0x4B5820));
        #endif

    if (g_GameManager.flags.isSpellPractice)
    {
        switch (g_GameManager.currentStage)
        {
        case 5:
            g_GameManager.IsSpellNumberEqualTo(212);
            break;
        case 6:
            if (!g_GameManager.IsSpellNumberInRange(119, 122))
                g_GuiMessageStageMode = 2;
            break;
        case 7:
            if (!g_GameManager.IsSpellNumberInRange(147, 150))
                g_GuiMessageStageMode = 2;
            break;
        case 8:
            if (!g_GameManager.IsSpellNumberInRange(191, 193) &&
                !g_GameManager.IsSpellNumberEqualTo(213))
                g_GuiMessageStageMode = 2;
            break;
        }
    }

    if (!g_Supervisor.unk16c)
    {
        if (g_GameManager.flags.isSpellPractice)
        {
            #ifdef TH08_IOS
            const IosSpellPracticeMusic *music =
                FindIosSpellPracticeMusic(g_GameManager.currentSpellCardNumber);
            if (music != NULL)
                g_Supervisor.LoadMusic(0, const_cast<char *>(music->path));
            #else
            i = 0;
            while (*reinterpret_cast<i32 *>(0x4C7670 + i * 0x14) >= 0)
            {
                if (g_GameManager.currentSpellCardNumber <= *reinterpret_cast<i32 *>(0x4C7670 + i * 0x14))
                {
                    g_Supervisor.LoadMusic(0, *reinterpret_cast<char **>(0x4C7678 + i * 0x14));
                    break;
                }
                ++i;
            }
            #endif
        }
        else
        {
            u8 *stageData = reinterpret_cast<u8 *>(g_Background.GetStageAnmSecondary());
            g_Supervisor.LoadMusic(0, reinterpret_cast<char *>(stageData + 0x290));
            if (*reinterpret_cast<i8 *>(stageData + 0x310) != 0x20)
                g_Supervisor.LoadMusic(1, reinterpret_cast<char *>(stageData + 0x310));
            if (*reinterpret_cast<i8 *>(stageData + 0x390) != 0x20)
                g_Supervisor.LoadMusic(2, reinterpret_cast<char *>(stageData + 0x390));
        }
    }

    gameManager->showRetryMenu = 0;
    GM_U32(gameManager, 0x3DBAC) |= 4U;
    if (g_Supervisor.unk16c && g_GameManager.flags.isSpellPractice &&
        !FUN_00439916(g_GameManager.currentSpellCardNumber))
        gameManager->unk3de28 = 2;
    else
        gameManager->unk3de28 = 1;

    if (g_Supervisor.curState != 3)
    {
        g_Supervisor.lagNumerator = 0.0f;
        g_Supervisor.lagDenominator = 0.0f;
    }

    gameManager->unk2C = 0;
    GLOBAL_I32(gameManager, 0x08) = 0;
    GM_U32(gameManager, 0x3DBAC) &= ~0x10U;
    g_AsciiManager.Reset();
    g_AsciiManager.InitializeVms();
    g_GameManager.unk2D = 0;
    g_EclCallbackPublishedEnemyField24 = 0;
    Supervisor::CalculateFps(0);

    if (g_GameManager.flags.isReplay)
    {
        while (gameManager->unk3c < 80)
            Sleep(17);
    }
    else
    {
        while (gameManager->unk3c < 30)
            Sleep(17);
    }

    g_Supervisor.FUN_00448972();
#ifdef TH08_IOS
    // The retail loading screen waits for a fresh Z/skip edge before it
    // releases stageTransitionState.  Mobile toggle/drag shooting is
    // deliberately suppressed throughout the stage-clear tally, so relying
    // on that edge deadlocks the next stage on a black loading frame.  At
    // this point all stage resources are loaded and the minimum loading time
    // has elapsed, so complete only stage-clear initiated transitions.
    if (gameManager->flags.unk5_6 == 1 && gameManager->flags.unk9)
    {
        char message[160];
        snprintf(message, sizeof(message),
                 "stage-transition: resources ready stage=%d waitFrames=%d; auto-advancing",
                 gameManager->currentStage, gameManager->unk3c);
        modern::LogStartup(message);
        gameManager->flags.unk5_6 = 0;
    }
#endif
    while (gameManager->flags.unk5_6 != 0)
        Sleep(17);

    g_GameManager.unk38 = 0;
    g_Supervisor.runningSubthreadHandle = NULL;
    g_Supervisor.subthreadCloseRequestActive = FALSE;
    g_Supervisor.unk290 = FALSE;
    g_Supervisor.unk174 = 60;
    GM_U32(gameManager, 0x3DBAC) &= ~0x200U;
#ifdef TH08_IOS
    {
        char message[128];
        snprintf(message, sizeof(message),
                 "stage-transition: gameplay ready stage=%d flags=%08x",
                 gameManager->currentStage,
                 static_cast<unsigned int>(GM_U32(gameManager, 0x3DBAC)));
        modern::LogStartup(message);
    }
#endif
    g_Supervisor.unk16c = 0;
    g_ScreenEffectCounter = 2;
#ifdef TH08_IOS
    netplay::MarkStageLoaded();
#endif
    goto thread_done;

setup_error:
    g_GameManager.unk38 = 2;
    g_Supervisor.FUN_00448972();
    g_Supervisor.runningSubthreadHandle = NULL;
    g_Supervisor.subthreadCloseRequestActive = FALSE;
    g_Supervisor.unk290 = FALSE;
    g_Supervisor.unk16c = 0;
    g_ScreenEffectCounter = 2;

thread_done:
    (void)unused;
}

#undef GM_BYTE
#undef GM_WORD
#undef GM_I32
#undef GM_U32
#undef CFG_BYTE
#undef GLOBAL_BYTE
#undef GLOBAL_WORD
#undef GLOBAL_I32
#undef GLOBAL_U32
#undef GLOBAL_F32

// FUNCTION: th08 0x43b936
void GameManager::InitRankParams()
{
    this->rank = g_RankParams[g_GameManager.difficulty].rank;
    this->minRank = g_RankParams[g_GameManager.difficulty].minRank;
    this->maxRank = g_RankParams[g_GameManager.difficulty].maxRank;
}

#pragma var_order(sum, i)
void GameManager::InitializeAntiTamper()
{
    i32 sum;
    u32 i;

    g_GameManager.globals->rng6 = g_Rng.GetRandomU32InRange(ANTITAMPER_RNG_RANGE) + ANTITAMPER_RNG_ADD;
    for (i = 0; i < ARRAY_SIZE(g_GameManager.globals->rng1); i++)
    {
        g_GameManager.globals->rng1[i] = g_Rng.GetRandomU32InRange(ANTITAMPER_RNG_RANGE) + ANTITAMPER_RNG_ADD;
    }
    for (i = 0; i < ARRAY_SIZE(g_GameManager.globals->rng7); i++)
    {
        g_GameManager.globals->rng7[i] = g_Rng.GetRandomU32InRange(ANTITAMPER_RNG_RANGE) + ANTITAMPER_RNG_ADD;
    }
    for (i = 0; i < ARRAY_SIZE(g_GameManager.globals->rng2); i++)
    {
        g_GameManager.globals->rng2[i] = g_Rng.GetRandomF32InRange(ANTITAMPER_RNG_RANGE) + ANTITAMPER_RNG_ADD;
    }
    for (i = 0; i < ARRAY_SIZE(g_GameManager.globals->rng3); i++)
    {
        g_GameManager.globals->rng3[i] = g_Rng.GetRandomF32InRange(ANTITAMPER_RNG_RANGE) + ANTITAMPER_RNG_ADD;
    }
    for (i = 0; i < ARRAY_SIZE(g_GameManager.globals->rng4); i++)
    {
        g_GameManager.globals->rng4[i] = g_Rng.GetRandomF32InRange(ANTITAMPER_RNG_RANGE) + ANTITAMPER_RNG_ADD;
    }
    for (i = 0; i < ARRAY_SIZE(g_GameManager.globals->rng5); i++)
    {
        g_GameManager.globals->rng5[i] = g_Rng.GetRandomF32InRange(ANTITAMPER_RNG_RANGE) + ANTITAMPER_RNG_ADD;
    }
    for (i = 0; i < ARRAY_SIZE(g_GameManager.globals->rng8); i++)
    {
        g_GameManager.globals->rng8[i] = g_Rng.GetRandomU32InRange(ANTITAMPER_RNG_RANGE) + ANTITAMPER_RNG_ADD;
    }
    g_GameManager.globals->antiTamperValue = g_GameManager.globals->rng1[2];
    sum = g_GameManager.CalcAntiTamperChecksum();
    g_GameManager.globals->antiTamperChecksum = sum;
    g_GameManager.antiTamperExpectedValue = (f32)sum + (f32)g_GameManager.globals->rng7[3];
}

// FUNCTION: th08 0x43bbe1
#pragma var_order(catk, i, scoreDat, j)
i32 FUN_0043bbe1()
{
    Catk *catk;
    i32 i;
    ScoreDat *scoreDat;
    i32 j;

    catk = g_GameManager.catkData;
    ResultScreen::RegisterChain(2);
    memset(g_GameManager.catkData, 0, sizeof(g_GameManager.catkData));

    for (i = 0; i < SPELLCARD_COUNT_SPELLCARDS; ++i, ++catk)
    {
        catk->base.magic = CATK_MAGIC;
        catk->base.unkLen = sizeof(Catk);
        catk->base.th8kLen = sizeof(Catk);
        catk->base.version = 3;
        catk->spellcardNumber = static_cast<u16>(i);
        for (j = 0; j < 7; ++j)
        {
            catk->inGameHistory.attempts[j] = 0;
            catk->inGameHistory.captures[j] = 0;
            catk->inGameHistory.maxBonus[j] = 0;
        }
    }

    scoreDat = ScoreDat::OpenScore("score.dat");
    if (scoreDat == NULL)
    {
        g_GameErrorContext.Log("error : スコアファイルの作成に失敗しました\r\n");
        return ZUN_ERROR;
    }

    g_GameManager.globals->displayedHighScore =
        ScoreDat::GetHighScore(scoreDat, NULL, g_GameManager.shotType, g_GameManager.difficulty,
                               &g_GameManager.globals->continuesUsedInHighScore);
    ScoreDat::ParseCATK(scoreDat, g_GameManager.catkData);
    ScoreDat::ParseCLRD(scoreDat, g_GameManager.clrdData);
    ScoreDat::ParsePSCR(scoreDat, g_GameManager.pscrData);

    if ((*reinterpret_cast<u32 *>(reinterpret_cast<u8 *>(&g_GameManager) + 0x3dbac) & 1U) != 0)
    {
        g_GameManager.globals->displayedHighScore =
            g_GameManager.pscrData[g_GameManager.shotType]
                .highScores[g_GameManager.currentStage][g_GameManager.difficulty];
        g_GameManager.pscrData[g_GameManager.shotType]
            .attempts[g_GameManager.currentStage][g_GameManager.difficulty]++;
        g_GameManager.pscrData[g_GameManager.shotType].shotNumber = 1;
    }

    ScoreDat::ReleaseScore(scoreDat);
    memcpy(g_GameManager.catkData2, g_GameManager.catkData, sizeof(g_GameManager.catkData));
    memset(&g_GameManager.hscr, 0, sizeof(g_GameManager.hscr));
    g_GameManager.hscr.character = g_GameManager.shotType;
    g_GameManager.hscr.difficulty = static_cast<u8>(g_GameManager.difficulty);
    g_GameManager.hscr.cfg = g_Supervisor.cfg;
    g_GameManager.unk3DB94 = 0;
    return ZUN_SUCCESS;
}


// FUNCTION: th08 0x43be09
void __fastcall IncrementTruncate(u32 *value, i32 unused)
{
    if (*value < 999999u)
    {
        (*value)++;
    }
}

// FUNCTION: th08 0x43be2c
ZunResult GameManager::DeletedCallback(GameManager *gameManager)
{
    g_ScreenEffectCounter = 1;
    g_EclCallbackPublishedEnemyField24 = 0;

    if (g_Supervisor.curState != SupervisorState_GameManagerReInit &&
        g_Supervisor.curState != SupervisorState_SpellcardPracticeRestart &&
        g_Supervisor.curState != SupervisorState_GameManagerNextStageWeird)
    {
        g_Supervisor.unk168 = TRUE;
    }
    else
    {
        g_Supervisor.unk168 = FALSE;
    }

    if (!g_GameManager.flags.isSpellPractice || g_Supervisor.unk168)
    {
        g_Supervisor.StopAudio();
        if (g_Supervisor.cfg.musicMode == MIDI && g_Supervisor.midiOutput != NULL)
        {
            MidiOutput *midiOutput = g_Supervisor.midiOutput;

            midiOutput->StopPlayback();
            midiOutput->ParseFile(30);
            midiOutput->Play();
        }
    }

    while (g_SoundPlayer.ProcessQueues())
    {
    }
    Spellcard::CutChain();
    Background::CutChain();
    BulletManager::CutChain();
    Player::CutChain();
    EnemyManager::CutChain();
    EffectManager::CutChain();
    Gui::CutChain();

    if (!g_GameManager.flags.isReplay)
    {
        ReplayManager::StopRecording();
    }
    if (!g_GameManager.flags.isReplay)
    {
        g_Supervisor.UpdateGameTime();
    }
    g_Supervisor.systemTime = 0;
    g_Supervisor.UpdatePlayTime();
    gameManager->flags.unk2 = FALSE;
    g_AsciiManager.Reset();
    g_GameManager.unk2D = FALSE;
    g_GameManager.unk3ddc0 = 0;
    return ZUN_SUCCESS;
}

void GameManager::CutChain()
{
    g_Chain.Cut(&g_GameManagerCalcChain);
    g_Chain.Cut(&g_GameManagerDrawChain);
    if (g_GameManager.globals->score >= 1000000000)
    {
        g_GameManager.globals->score = 999999999;
    }
    g_GameManager.globals->displayScore = g_GameManager.globals->score;
    g_Supervisor.framerateMultiplier = 1.0f;
}

void GameManager::IncreaseSubrank(int amount)
{
    this->subRank += amount;
    while (this->subRank >= 100)
    {
        this->rank++;
        this->subRank -= 100;
    }
    if (this->rank > this->maxRank)
    {
        this->rank = this->maxRank;
    }
}

void GameManager::DecreaseSubrank(int amount)
{
    this->subRank -= amount;
    while (this->subRank < 0)
    {
        this->rank--;
        this->subRank += 100;
    }
    if (this->rank < this->minRank)
    {
        this->rank = this->minRank;
    }
}

// FUNCTION: th08 0x43c0bb
void GameManager::AddToYoukaiGauge(i32 amount, i32 forceUpdate)
{
    if (g_Player.bombState.frameStop && !forceUpdate)
        return;

    this->globals->youkaiGauge += amount;
    if (this->globals->youkaiGauge < this->youkaiGaugeHumanLimit)
        this->globals->youkaiGauge = this->youkaiGaugeHumanLimit;
    else if (this->globals->youkaiGauge > this->youkaiGaugeYoukaiLimit)
        this->globals->youkaiGauge = this->youkaiGaugeYoukaiLimit;

    this->globals->youkaiGaugeCopy = this->globals->youkaiGauge;
}

// FUNCTION: th08 0x43c15f
ZunBool GameManager::IsExtraUnlockedForCharacter(i32 character)
{
    if (character > SHOT_YOUMU_YUYUKO)
        return TRUE;
    if (character < 0)
        return FALSE;

    const Clrd &progress = this->clrdData[character];
    u16 noRetryFlags = progress.difficultiesClearedWithoutRetries[EASY] |
                       progress.difficultiesClearedWithoutRetries[NORMAL] |
                       progress.difficultiesClearedWithoutRetries[HARD] |
                       progress.difficultiesClearedWithoutRetries[LUNATIC];
    if ((noRetryFlags & EXTRA_UNLOCKED_FLAG) != 0)
        return TRUE;

#ifdef TH08_IOS
    // Some iOS builds reached the end of Final B and recorded its stage bit,
    // but did not run Ending::AddedCallback before the app was suspended or
    // terminated.  Treating that durable no-retry completion as equivalent to
    // the retail unlock bit repairs those saves without granting Extra for a
    // run that used continues.
    if ((noRetryFlags & ZUN_BIT(STAGE6B)) != 0)
        return TRUE;

    // A legacy save can contain the aggregate SHOT_ALL completion while the
    // per-team chapter was lost during migration.  Use that aggregate only as
    // a read-time fallback; normal score writing still preserves both records.
    if (character != SHOT_ALL)
    {
        const Clrd &aggregate = this->clrdData[SHOT_ALL];
        const u16 aggregateNoRetryFlags = aggregate.difficultiesClearedWithoutRetries[EASY] |
                                           aggregate.difficultiesClearedWithoutRetries[NORMAL] |
                                           aggregate.difficultiesClearedWithoutRetries[HARD] |
                                           aggregate.difficultiesClearedWithoutRetries[LUNATIC];
        if ((aggregateNoRetryFlags & EXTRA_UNLOCKED_FLAG) != 0 ||
            (aggregateNoRetryFlags & ZUN_BIT(STAGE6B)) != 0)
            return TRUE;
    }
#endif

    return FALSE;
}

// FUNCTION: th08 0x43c1e9
ZunBool GameManager::IsExtraUnlocked()
{
    return this->IsExtraUnlockedForCharacter(SHOT_REIMU_YUKARI) ||
           this->IsExtraUnlockedForCharacter(SHOT_MARISA_ALICE) ||
           this->IsExtraUnlockedForCharacter(SHOT_SAKUYA_REMILIA) ||
           this->IsExtraUnlockedForCharacter(SHOT_YOUMU_YUYUKO);
}

// FUNCTION: th08 0x43c23b
ZunBool GameManager::IsSpellPracticeUnlockedForCharacter(i32 character)
{
    return (character > SHOT_YOUMU_YUYUKO) ||
           (this->clrdData[character].difficultiesClearedWithRetries[EASY] & SPELL_PRACTICE_UNLOCKED_FLAG ||
            this->clrdData[character].difficultiesClearedWithRetries[NORMAL] & SPELL_PRACTICE_UNLOCKED_FLAG ||
            this->clrdData[character].difficultiesClearedWithRetries[HARD] & SPELL_PRACTICE_UNLOCKED_FLAG ||
            this->clrdData[character].difficultiesClearedWithRetries[LUNATIC] & SPELL_PRACTICE_UNLOCKED_FLAG);
}

// FUNCTION: th08 0x43c2c5
ZunBool GameManager::IsSpellPracticeUnlocked()
{
    return this->IsSpellPracticeUnlockedForCharacter(SHOT_REIMU_YUKARI) ||
           this->IsSpellPracticeUnlockedForCharacter(SHOT_MARISA_ALICE) ||
           this->IsSpellPracticeUnlockedForCharacter(SHOT_SAKUYA_REMILIA) ||
           this->IsSpellPracticeUnlockedForCharacter(SHOT_YOUMU_YUYUKO);
}


// Leftover from PCB.
// FUNCTION: th08 0x43c317
ZunBool GameManager::IsPhantasmUnlocked()
{
    return FALSE;
}

// FUNCTION: th08 0x43c322
ZunBool GameManager::IsReplayPractice()
{
    return this->flags.isReplay && g_ReplayManager->replayData->isPractice;
}

#pragma var_order(timeOrbs1, threshold1, timeOrbs2, threshold2, timeOrbs3, threshold3, timeOrbs4, threshold4, timeOrbs5, threshold5, timeOrbs6, threshold6)
i32 GameManager::GetClockTimeIncrement()
{
    i32 timeOrbs1;
    i32 threshold1;
    i32 timeOrbs2;
    i32 threshold2;
    i32 timeOrbs3;
    i32 threshold3;
    i32 timeOrbs4;
    i32 threshold4;
    i32 timeOrbs5;
    i32 threshold5;
    i32 timeOrbs6;
    i32 threshold6;

    // ZUN bloat: each stage keeps its own pair of temporaries.
    switch (g_GameManager.currentStage)
    {
    case STAGE1:
        timeOrbs1 = g_GameManager.globals->currentTimeOrbs;
        threshold1 = g_GameManager.globals->lastSpellTimeOrbThreshold;
        if (timeOrbs1 >= threshold1)
        {
            return 1;
        }
        else
        {
            return 2;
        }
    case STAGE2:
        timeOrbs2 = g_GameManager.globals->currentTimeOrbs;
        threshold2 = g_GameManager.globals->lastSpellTimeOrbThreshold;
        if (timeOrbs2 >= threshold2)
        {
            return 1;
        }
        else
        {
            return 2;
        }
    case STAGE3:
        timeOrbs3 = g_GameManager.globals->currentTimeOrbs;
        threshold3 = g_GameManager.globals->lastSpellTimeOrbThreshold;
        if (timeOrbs3 >= threshold3)
        {
            return 1;
        }
        else
        {
            return 2;
        }
    case STAGE4A:
        timeOrbs4 = g_GameManager.globals->currentTimeOrbs;
        threshold4 = g_GameManager.globals->lastSpellTimeOrbThreshold;
        if (timeOrbs4 >= threshold4)
        {
            return 1;
        }
        else
        {
            return 2;
        }
    case STAGE4B:
        timeOrbs5 = g_GameManager.globals->currentTimeOrbs;
        threshold5 = g_GameManager.globals->lastSpellTimeOrbThreshold;
        if (timeOrbs5 >= threshold5)
        {
            return 1;
        }
        else
        {
            return 2;
        }
    case STAGE5:
        timeOrbs6 = g_GameManager.globals->currentTimeOrbs;
        threshold6 = g_GameManager.globals->lastSpellTimeOrbThreshold;
        if (timeOrbs6 >= threshold6)
        {
            return 1;
        }
        else
        {
            return 2;
        }
    case STAGE6A:
        return 0;
    case STAGE6B:
        return 0;
    default:
        return 4;
    }
}

void GameManager::AdvanceToNextStage()
{
    switch (this->currentStage)
    {
    case STAGE1:
        this->currentStage = STAGE2;
        break;
    case STAGE2:
        this->currentStage = STAGE3;
        break;
    case STAGE3:
        switch (g_GameManager.shotType)
        {
        case SHOT_REIMU_YUKARI:
        case SHOT_REIMU:
        case SHOT_YUKARI:
            this->currentStage = STAGE4B;
            break;
        case SHOT_MARISA_ALICE:
        case SHOT_MARISA:
        case SHOT_ALICE:
            this->currentStage = STAGE4A;
            break;
        case SHOT_SAKUYA_REMILIA:
        case SHOT_SAKUYA:
        case SHOT_REMILIA:
            this->currentStage = STAGE4A;
            break;
        case SHOT_YOUMU_YUYUKO:
        case SHOT_YOUMU:
        case SHOT_YUYUKO:
            this->currentStage = STAGE4B;
            break;
        }
        break;
    case STAGE4A:
    case STAGE4B:
        this->currentStage = STAGE5;
        break;
    case STAGE5:
        this->currentStage = g_GameManager.flags.isGoingToFinalB ? STAGE6B : STAGE6A;
        break;
    case STAGE6A:
        this->currentStage = STAGE6B; // Was Kaguya meant to be a TLB at one point???
        break;
    }
}

GameManager::GameManager()
{
    memset(this, 0, sizeof(GameManager));
    this->arcadeRegionTopLeftPos.x = 32.0f;
    this->arcadeRegionTopLeftPos.y = 16.0f;
    this->arcadeRegionSize.x = 384.0f;
    this->arcadeRegionSize.y = 448.0f;
    this->currentDemoReplay = 3;
}

void GameManager::AddLives(int lives)
{
    if (this->IsTampered())
    {
        CRASH_GAME();
    }
    this->globals->livesRemaining += lives;
    this->UpdateAntiTamper();
}

void GameManager::InitArcadeRegionParams()
{
    this->arcadeRegionTopLeftPos.x = 32.0f;
    this->arcadeRegionTopLeftPos.y = 16.0f;
    this->arcadeRegionSize.x = 384.0f;
    this->arcadeRegionSize.y = 448.0f;
    this->playerMovementTopLeftPos.x = 8.0f;
    this->playerMovementTopLeftPos.y = 16.0f;
    this->playerMovementAreaSize.x = 368.0f;
    this->playerMovementAreaSize.y = 416.0f;
}

}; // Namespace th08
