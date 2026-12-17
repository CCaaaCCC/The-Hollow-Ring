#include "LitShapesApp.h"
#include "AppInternal.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

#define NOMINMAX
#include <windows.h>
#include <imm.h>

using Microsoft::WRL::ComPtr;
using namespace DirectX;
using namespace DirectX::PackedVector;
using namespace appdetail;

void LitShapesApp::UpdateImgui(const GameTimer& gt)
{
    (void)gt;

    D3DApp::UpdateImgui(gt);

    if (mScreenFlash > 0.0f)
    {
        const float alpha = Clampf(mScreenFlash / 0.35f, 0.0f, 1.0f) * 0.42f;
        ImGui::GetBackgroundDrawList()->AddRectFilled(
            ImVec2(0.0f, 0.0f), ImGui::GetIO().DisplaySize,
            IM_COL32((int)mScreenFlashColor.x, (int)mScreenFlashColor.y,
                     (int)mScreenFlashColor.z, (int)(alpha * 255.0f)));
    }

    const SurvivalGame::RunState state = mGame.GetState();
    // The Win32 backend reports a DPI-scaled client rect while the frame is
    // presented through the swap chain. Scale the UI layout space so overlays
    // sit at the visual edges on high-DPI displays.
    const ImGuiIO& io = ImGui::GetIO();
    const float uiScale = UiLayoutScale();
    const float uiWidth = io.DisplaySize.x * uiScale;
    const float uiHeight = io.DisplaySize.y * uiScale;
    const ImVec2 screenCenter(uiWidth * 0.5f, uiHeight * 0.5f);

    if (state != SurvivalGame::RunState::Ready)
    {
        ImGui::SetNextWindowPos(ImVec2(18.0f, 18.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.46f);
        const ImGuiWindowFlags hudFlags =
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBringToFrontOnFocus;

        ImGui::Begin("##hud", nullptr, hudFlags);
        ImGui::TextColored(ImVec4(0.82f, 0.20f, 0.12f, 1.0f), "THE HOLLOW RING");
        ImGui::Text("MODE       %s", SurvivalGame::PresetName(mGame.GetDifficultyPreset()));
        ImGui::Text("SEED       %08X", mCurrentSeed);
        ImGui::Text("VITALITY   %d / %d", mGame.GetHealth(), mGame.GetMaxHealth());
        ImGui::Text("TIME       %.1f", mGame.GetSurvivalTime());
        {
            // Compact day/night cycle readout under TIME.
            const float dayTime = mGame.GetDayTime();
            if (dayTime < 52.0f)
            {
                ImGui::TextColored(ImVec4(0.95f, 0.92f, 0.78f, 1.0f),
                                   "CYCLE      DAY (%ds -> DUSK)",
                                   (int)std::ceil(52.0f - dayTime));
            }
            else if (dayTime < 60.0f)
            {
                ImGui::TextColored(ImVec4(1.0f, 0.62f, 0.18f, 1.0f),
                                   "CYCLE      DUSK (NIGHT RISING)");
            }
            else if (dayTime < 112.0f)
            {
                ImGui::TextColored(ImVec4(0.60f, 0.56f, 1.0f, 1.0f),
                                   "CYCLE      NIGHT (%ds -> DAWN)",
                                   (int)std::ceil(112.0f - dayTime));
            }
            else
            {
                ImGui::TextColored(ImVec4(0.72f, 0.95f, 1.0f, 1.0f),
                                   "CYCLE      DAWN (LIGHT BREAKS)");
            }
        }
        ImGui::Text("SCORE      %d", mGame.GetScore());
        ImGui::Text("SHARDS     %d", mGame.GetShards());
        ImGui::Text("BEST       %d", CurrentBestScore());
        ImGui::Text("PYLONS     %d / %d", mGame.GetDestroyedPylonCount(),
                    mGame.GetPylonCount());
        ImGui::Text("KILLS      %d", mGame.GetKillCount());
        ImGui::Text("SKULLS     %d / %d", mGame.GetActiveEnemyCount(), SurvivalGame::MaxEnemies);
        ImGui::Text("RISEN      %d / %d", mGame.GetActiveZombieCount(), SurvivalGame::MaxZombies);
        ImGui::Text("WARDENS    %d / %d", mGame.GetActiveWardenCount(), SurvivalGame::MaxWardens);
        ImGui::Text("LICHES     %d / %d", mGame.GetActiveLichCount(), SurvivalGame::MaxLiches);
        if (mGame.IsSlowedByHex())
            ImGui::TextColored(ImVec4(0.72f, 0.40f, 1.0f, 1.0f), "CURSED");
        if (mGame.GetInvulnerableRemaining() > 0.0f)
            ImGui::TextColored(ImVec4(0.35f, 0.85f, 1.0f, 1.0f), "VEIL");
        if (mGame.GetDashCharge01() >= 1.0f)
        {
            ImGui::TextColored(ImVec4(0.35f, 0.85f, 1.0f, 1.0f), "DASH READY (SHIFT)");
        }
        else
        {
            ImGui::Text("DASH");
            ImGui::SameLine();
            ImGui::ProgressBar(mGame.GetDashCharge01(), ImVec2(110.0f, 8.0f), "");
        }
        ImGui::Text("SWING");
        ImGui::SameLine();
        ImGui::ProgressBar(mGame.GetMeleeCooldown01(), ImVec2(110.0f, 8.0f), "");
        ImGui::Text("SOULFIRE");
        ImGui::SameLine();
        ImGui::ProgressBar(mGame.GetBoltCooldown01(), ImVec2(110.0f, 8.0f), "");
        ImGui::Text("GUARD");
        ImGui::SameLine();
        ImGui::ProgressBar(mGame.GetBlockCharge01(), ImVec2(110.0f, 8.0f), "");
        if (mGame.GetSoulMeter01() >= 1.0f)
            ImGui::TextColored(ImVec4(0.35f, 0.90f, 1.0f, 1.0f), "SOUL NOVA READY (E)");
        else
        {
            ImGui::Text("SOUL");
            ImGui::SameLine();
            ImGui::ProgressBar(mGame.GetSoulMeter01(), ImVec2(110.0f, 8.0f), "");
        }
        ImGui::End();
    }

    const SurvivalGame::GamePhase gamePhase = mGame.GetPhase();
    if (state == SurvivalGame::RunState::Playing &&
        (gamePhase == SurvivalGame::GamePhase::BossIntro ||
         gamePhase == SurvivalGame::GamePhase::BossFight) &&
        mGame.GetBoss().MaxHealth > 0)
    {
        const SurvivalGame::Boss& boss = mGame.GetBoss();
        const float ratio = boss.MaxHealth > 0
            ? Clampf((float)boss.Health / (float)boss.MaxHealth, 0.0f, 1.0f)
            : 0.0f;

        ImGui::SetNextWindowPos(ImVec2(uiWidth * 0.5f, 22.0f),
                                ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.55f);
        ImGui::Begin("##bossbar", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImGui::TextColored(ImVec4(0.95f, 0.35f, 0.45f, 1.0f), "THE HOLLOW KING");
        ImGui::ProgressBar(ratio, ImVec2(460.0f, 14.0f), "");
        ImGui::Text("PHASE %d / 3", boss.Phase);
        ImGui::End();
    }

    if (state == SurvivalGame::RunState::Playing &&
        (gamePhase == SurvivalGame::GamePhase::Purify ||
         gamePhase == SurvivalGame::GamePhase::BossIntro ||
         gamePhase == SurvivalGame::GamePhase::BossFight))
    {
        const SurvivalGame::Player& player = mGame.GetPlayer();
        const bool bossObjective =
            gamePhase == SurvivalGame::GamePhase::BossIntro ||
            gamePhase == SurvivalGame::GamePhase::BossFight;

        float objectiveX = 0.0f;
        float objectiveZ = 0.0f;
        float distanceSq = 1.0e30f;
        bool hasObjective = false;

        if (bossObjective)
        {
            // BossIntro: the king rises at the arena centre; BossFight: track
            // the live boss position.
            if (gamePhase == SurvivalGame::GamePhase::BossFight &&
                mGame.IsBossActive())
            {
                const SurvivalGame::Boss& boss = mGame.GetBoss();
                objectiveX = boss.X;
                objectiveZ = boss.Z;
            }
            const float dx = objectiveX - player.X;
            const float dz = objectiveZ - player.Z;
            distanceSq = dx * dx + dz * dz;
            hasObjective = true;
        }
        else
        {
            float closestDistanceSq = 1.0e30f;
            for (int i = 0; i < mGame.GetPylonCount(); ++i)
            {
                const SurvivalGame::Pylon& pylon = mGame.GetPylon(i);
                if (!pylon.InUse || !pylon.Alive)
                    continue;

                const float dx = pylon.X - player.X;
                const float dz = pylon.Z - player.Z;
                const float candidateSq = dx * dx + dz * dz;
                if (candidateSq < closestDistanceSq)
                {
                    closestDistanceSq = candidateSq;
                    objectiveX = pylon.X;
                    objectiveZ = pylon.Z;
                    hasObjective = true;
                }
            }
            distanceSq = closestDistanceSq;
        }

        if (hasObjective)
        {
            const float dx = objectiveX - player.X;
            const float dz = objectiveZ - player.Z;
            const float targetYaw = std::atan2(dx, dz);
            const float relativeYaw = std::atan2(
                std::sin(targetYaw - mCameraYaw),
                std::cos(targetYaw - mCameraYaw));
            const float distance = std::sqrt(distanceSq);

            ImDrawList* drawList = ImGui::GetForegroundDrawList();
            const ImVec2 panelCenter(uiWidth * 0.5f, 34.0f);
            const ImVec2 panelMin(panelCenter.x - 124.0f, panelCenter.y - 17.0f);
            const ImVec2 panelMax(panelCenter.x + 124.0f, panelCenter.y + 17.0f);
            const ImU32 borderColor = bossObjective
                ? IM_COL32(205, 80, 235, 150)
                : IM_COL32(75, 190, 210, 135);
            const ImU32 arrowColor = bossObjective
                ? IM_COL32(238, 95, 255, 255)
                : IM_COL32(85, 225, 235, 255);
            const ImU32 textColor = bossObjective
                ? IM_COL32(246, 224, 250, 255)
                : IM_COL32(220, 244, 246, 255);
            drawList->AddRectFilled(panelMin, panelMax, IM_COL32(7, 12, 16, 215), 8.0f);
            drawList->AddRect(panelMin, panelMax, borderColor, 8.0f,
                              ImDrawFlags_None, 1.0f);

            const ImVec2 arrowCenter(panelCenter.x - 88.0f, panelCenter.y);
            const float cosine = std::cos(relativeYaw);
            const float sine = std::sin(relativeYaw);
            auto rotateArrowPoint = [&](float x, float y)
            {
                return ImVec2(arrowCenter.x + x * cosine - y * sine,
                              arrowCenter.y + x * sine + y * cosine);
            };
            drawList->AddTriangleFilled(rotateArrowPoint(0.0f, -8.0f),
                                       rotateArrowPoint(-5.5f, 5.0f),
                                       rotateArrowPoint(5.5f, 5.0f),
                                       arrowColor);

            char objectiveText[64] = {};
            if (bossObjective)
            {
                std::snprintf(objectiveText, sizeof(objectiveText),
                              "THE HOLLOW KING   %d m", (int)std::lround(distance));
            }
            else
            {
                std::snprintf(objectiveText, sizeof(objectiveText),
                              "NEXT PYLON   %d m", (int)std::lround(distance));
            }
            drawList->AddText(ImVec2(panelCenter.x - 72.0f, panelCenter.y - 7.0f),
                              textColor, objectiveText);
        }
    }

    if (state == SurvivalGame::RunState::Playing ||
        state == SurvivalGame::RunState::Paused)
    {
        // Minimap: absolute world XZ, north up, no rotation with the camera.
        ImDrawList* drawList = ImGui::GetForegroundDrawList();
        drawList->PushClipRectFullScreen();

        const ImVec2 mapCenter(uiWidth - 86.0f, 86.0f);
        constexpr float mapRadius = 62.0f;
        const float mapScale = mapRadius / SurvivalGame::WorldRadius;
        auto mapPos = [&](float x, float z)
        {
            return ImVec2(mapCenter.x + x * mapScale, mapCenter.y - z * mapScale);
        };

        drawList->AddCircleFilled(mapCenter, mapRadius, IM_COL32(8, 10, 12, 165), 48);
        drawList->AddCircle(mapCenter, mapRadius, IM_COL32(130, 140, 150, 190), 48, 1.6f);
        drawList->AddCircle(mapCenter, SurvivalGame::ArenaRadius * mapScale,
                            IM_COL32(105, 80, 140, 150), 32, 1.0f);

        const SurvivalGame::Player& player = mGame.GetPlayer();
        const ImVec2 playerPos = mapPos(player.X, player.Z);

        for (int i = 0; i < mGame.GetPylonCount(); ++i)
        {
            const SurvivalGame::Pylon& pylon = mGame.GetPylon(i);
            if (!pylon.InUse)
                continue;

            const ImVec2 p = mapPos(pylon.X, pylon.Z);
            ImU32 color = pylon.Alive
                ? IM_COL32(70, 220, 235, 235)
                : IM_COL32(95, 100, 105, 190);
            if (pylon.Alive && mPylonFlash[i] > 0.0f)
                color = IM_COL32(255, 70, 55, 255);

            constexpr float diamond = 4.2f;
            ImVec2 points[4] = {
                ImVec2(p.x, p.y - diamond),
                ImVec2(p.x + diamond, p.y),
                ImVec2(p.x, p.y + diamond),
                ImVec2(p.x - diamond, p.y)
            };
            drawList->AddConvexPolyFilled(points, 4, color);

            // Alive pylon diamond border encodes its guard archetype:
            // BoneVolley = white, RisenPack = amber, HexWard = purple.
            if (pylon.Alive)
            {
                ImU32 edge = IM_COL32(240, 248, 250, 240);
                if (pylon.Archetype == SurvivalGame::PylonArchetype::RisenPack)
                    edge = IM_COL32(250, 180, 60, 245);
                else if (pylon.Archetype == SurvivalGame::PylonArchetype::HexWard)
                    edge = IM_COL32(190, 110, 255, 245);
                drawList->AddPolyline(points, 4, edge, ImDrawFlags_Closed, 1.5f);
            }
        }

        for (int i = 0; i < mGame.GetActiveEnemyCount(); ++i)
        {
            const SurvivalGame::Enemy& enemy = mGame.GetEnemy(i);
            if (!enemy.Active)
                continue;
            drawList->AddCircleFilled(mapPos(enemy.X, enemy.Z), 2.6f,
                                      IM_COL32(235, 75, 60, 220));
        }

        for (int i = 0; i < mGame.GetActiveZombieCount(); ++i)
        {
            const SurvivalGame::Zombie& zombie = mGame.GetZombie(i);
            if (!zombie.Active)
                continue;
            drawList->AddCircleFilled(mapPos(zombie.X, zombie.Z), 2.6f,
                                      IM_COL32(240, 150, 55, 220));
        }

        for (int i = 0; i < mGame.GetActiveWardenCount(); ++i)
        {
            const SurvivalGame::Warden& warden = mGame.GetWarden(i);
            if (!warden.Active)
                continue;
            drawList->AddCircleFilled(mapPos(warden.X, warden.Z), 3.8f,
                                      IM_COL32(225, 95, 45, 235));
        }

        for (int i = 0; i < mGame.GetActiveLichCount(); ++i)
        {
            const SurvivalGame::Lich& lich = mGame.GetLich(i);
            if (!lich.Active)
                continue;
            drawList->AddCircleFilled(mapPos(lich.X, lich.Z), 3.4f,
                                      IM_COL32(120, 235, 130, 235));
        }

        if (mGame.IsBossActive())
        {
            const SurvivalGame::Boss& boss = mGame.GetBoss();
            const ImVec2 bossPos = mapPos(boss.X, boss.Z);
            drawList->AddCircleFilled(bossPos, 5.0f, IM_COL32(235, 90, 255, 255));
            drawList->AddCircle(bossPos, 7.5f, IM_COL32(255, 220, 255, 200), 16, 1.2f);
        }

        drawList->AddCircleFilled(playerPos, 3.2f, IM_COL32(245, 245, 240, 255));
        drawList->AddCircle(playerPos, 5.0f, IM_COL32(245, 245, 240, 120), 12, 0.8f);

        drawList->PopClipRect();
    }

    const ImGuiWindowFlags overlayFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus;

    if (state == SurvivalGame::RunState::Playing &&
        mGame.GetPhase() == SurvivalGame::GamePhase::Choosing)
    {
        ImGui::SetNextWindowPos(screenCenter, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.92f);
        ImGui::Begin("##shop", nullptr, overlayFlags);
        ImGui::TextColored(ImVec4(0.72f, 0.45f, 1.0f, 1.0f), "RITUAL SPOILS");
        ImGui::Separator();
        ImGui::Text("The broken pylon releases its hoard.");
        ImGui::Text("SHARDS  %d", mGame.GetShards());
        if (mGame.IsShopCoreBought())
        {
            ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.30f, 1.0f),
                               "CHOSEN FOR THIS PYLON");
        }
        ImGui::Spacing();

        for (int i = 0; i < 3; ++i)
        {
            const SurvivalGame::UpgradeOffer& offer = mGame.GetUpgradeOffer(i);
            if (!offer.Valid)
            {
                ImGui::TextDisabled("-");
                continue;
            }

            const int level = mGame.GetUpgradeLevel(offer.Kind);
            const int maxLevel = SurvivalGame::GetUpgradeMaxLevel(offer.Kind);
            const int cost = mGame.GetUpgradeCost(i);
            const bool coreBought = mGame.IsShopCoreBought();
            const bool chosenHere = coreBought && mGame.GetShopChosenSlot() == i;
            ImGui::Text("%d. %s   Lv %d / %d", i + 1,
                        SurvivalGame::UpgradeName(offer.Kind), level, maxLevel);
            ImGui::TextDisabled("   %s", SurvivalGame::UpgradeDescription(offer.Kind));

            const bool affordable = !coreBought && mGame.GetShards() >= cost &&
                                    level < maxLevel;
            if (!affordable)
                ImGui::BeginDisabled();
            const std::string label = coreBought
                ? "CHOSEN FOR THIS PYLON##buy" + std::to_string(i)
                : "BUY (" + std::to_string(i + 1) + ")   " +
                  std::to_string(cost) + " SHARDS##buy" + std::to_string(i);
            if (ImGui::Button(label.c_str(), ImVec2(320.0f, 30.0f)))
            {
                if (mGame.TryBuyUpgrade(i))
                    mAudio.PlayBlock(0.0f);
            }
            if (!affordable)
                ImGui::EndDisabled();
            if (chosenHere)
            {
                ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.30f, 1.0f),
                                   "   TAKEN THIS PYLON");
            }
            ImGui::Spacing();
        }

        ImGui::Separator();
        {
            // Reroll and Mend are extra shard sinks outside the core card slot.
            const int rerollCost = mGame.GetShopRerollCost();
            const bool canReroll = mGame.CanRerollShop();
            if (!canReroll)
                ImGui::BeginDisabled();
            const std::string rerollLabel =
                "REROLL SPOILS  (4)   " + std::to_string(rerollCost) +
                " SHARDS##reroll";
            if (ImGui::Button(rerollLabel.c_str(), ImVec2(320.0f, 28.0f)))
            {
                if (mGame.TryRerollShop())
                    mAudio.PlayBlock(0.0f);
            }
            if (!canReroll)
                ImGui::EndDisabled();

            const bool canMend = mGame.CanMendInShop();
            if (!canMend)
                ImGui::BeginDisabled();
            const char* mendLabel = mGame.IsShopMendUsed()
                ? "MEND VESSEL  (5)   USED##mend"
                : "MEND VESSEL  (5)   4 SHARDS   +1 VITALITY##mend";
            if (ImGui::Button(mendLabel, ImVec2(320.0f, 28.0f)))
            {
                if (mGame.TryMendInShop())
                    mAudio.PlayBlock(0.0f);
            }
            if (!canMend)
                ImGui::EndDisabled();
        }

        ImGui::Separator();
        ImGui::TextDisabled("1/2/3 buy 1 core card   4 reroll   5 mend   Space continues.");
        if (ImGui::Button("CONTINUE  (SPACE)", ImVec2(320.0f, 38.0f)))
        {
            mGame.ContinueShopping();
            SetMouseLookEnabled(true);
            mAudio.PlayPerfectBlock(0.0f);
        }

        ImGui::End();
    }

    if (state == SurvivalGame::RunState::Ready)
    {
        ImGui::SetNextWindowPos(screenCenter, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.82f);
        ImGui::Begin("##ready", nullptr, overlayFlags);
        ImGui::TextColored(ImVec4(0.82f, 0.20f, 0.12f, 1.0f), "THE HOLLOW RING");
        ImGui::Separator();
        ImGui::Text("The dead do not tire. The risen do hunger.");
        ImGui::TextDisabled("Purge every ritual pylon to break the ring.");
        ImGui::Spacing();
        ImGui::TextDisabled("CHOOSE YOUR FATE   (A / D  or  <- / ->)");
        for (int i = 0; i < 3; ++i)
        {
            const auto preset = (SurvivalGame::DifficultyPreset)i;
            if (ImGui::Selectable(SurvivalGame::PresetName(preset),
                                  mSelectedPreset == preset,
                                  ImGuiSelectableFlags_None,
                                  ImVec2(132.0f, 24.0f)))
            {
                mSelectedPreset = preset;
                mGame.SetDifficultyPreset(preset);
            }
            ImGui::SameLine();
            ImGui::TextDisabled("BEST %d", mBestScores[i]);
        }
        ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 300.0f);
        ImGui::TextWrapped("%s", PresetBlurb(mSelectedPreset));
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (ImGui::Button("BEGIN  (SPACE)", ImVec2(260.0f, 42.0f)))
            StartGame();
        if (ImGui::Button("QUIT", ImVec2(260.0f, 28.0f)))
            PostQuitMessage(0);
        ImGui::Spacing();
        ImGui::Text("WASD   MOVE        SHIFT  DASH");
        ImGui::Text("J/LMB  SWING       K/RMB  SOULFIRE");
        ImGui::Text("Q/MMB  GUARD       E      SOUL NOVA");
        ImGui::Text("1/2/3  BUY  4 REROLL  5 MEND   ESC/P PAUSE");
        ImGui::Text("MOUSE  LOOK        F1     DEBUG");
        ImGui::End();
    }
    else if (state == SurvivalGame::RunState::Paused)
    {
        ImGui::SetNextWindowPos(screenCenter, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.86f);
        ImGui::Begin("##paused", nullptr, overlayFlags);
        ImGui::TextColored(ImVec4(0.82f, 0.20f, 0.12f, 1.0f), "PAUSED");
        ImGui::Separator();
        ImGui::Text("MODE %s    TIME %.1f    SCORE %d",
                    SurvivalGame::PresetName(mGame.GetDifficultyPreset()),
                    mGame.GetSurvivalTime(), mGame.GetScore());
        ImGui::Text("PYLONS %d / %d    KILLS %d",
                    mGame.GetDestroyedPylonCount(), mGame.GetPylonCount(),
                    mGame.GetKillCount());
        ImGui::Text("SEED %08X", mCurrentSeed);
        ImGui::Text("The ring waits.");
        ImGui::Text("Press ESC / P / SPACE to resume.");
        ImGui::Spacing();
        ImGui::TextDisabled("SETTINGS");
        ImGui::SliderFloat("Sensitivity##pause", &mMouseSensitivity, 0.2f, 2.5f, "%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            SaveSettings();
        if (ImGui::Checkbox("Invert Y##pause", &mInvertY))
            SaveSettings();
        if (ImGui::Checkbox("Bloom##pause", &mBloomEnabled))
            SaveSettings();
        if (ImGui::Checkbox("Shadows##pause", &mShadowsEnabled))
            SaveSettings();
        if (ImGui::Checkbox("Vertical Sync (recommended)##pause", &mVSyncEnabled))
            SaveSettings();
        {
            int quality = (int)mQuality;
            if (ImGui::Combo("Quality##pause", &quality,
                             "Low (no bloom/shadows)\0Medium (bloom + 2K shadows)\0High (bloom + 4K shadows)\0"))
            {
                ApplyQualityPreset((QualityPreset)quality, true);
            }
        }
        ImGui::Spacing();
        if (ImGui::Button("RESUME", ImVec2(190.0f, 36.0f)))
            ResumeGame();
        if (ImGui::Button("RESTART  (R)", ImVec2(190.0f, 36.0f)))
            RestartGame(false);
        if (ImGui::Button("RETRY SAME SEED  (T)", ImVec2(190.0f, 30.0f)))
            RestartGame(true);
        if (ImGui::Button("CHANGE FATE  (M)", ImVec2(190.0f, 30.0f)))
            ReturnToMenu();
        if (ImGui::Button("QUIT", ImVec2(190.0f, 36.0f)))
            PostQuitMessage(0);
        ImGui::End();
    }
    else if (state == SurvivalGame::RunState::GameOver)
    {
        ImGui::SetNextWindowPos(screenCenter, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.88f);
        ImGui::Begin("##gameover", nullptr, overlayFlags);
        ImGui::TextColored(ImVec4(0.82f, 0.16f, 0.10f, 1.0f), "YOU ARE CONSUMED");
        ImGui::Separator();
        ImGui::Text("MODE       %s", SurvivalGame::PresetName(mGame.GetDifficultyPreset()));
        ImGui::Text("SURVIVED   %.1f s", mGame.GetSurvivalTime());
        ImGui::Text("PYLONS     %d / %d", mGame.GetDestroyedPylonCount(),
                    mGame.GetPylonCount());
        ImGui::Text("KILLS      %d", mGame.GetKillCount());
        ImGui::Text("SCORE      %d", mGame.GetScore());
        ImGui::Text("BEST       %d", CurrentBestScore());
        ImGui::Text("SEED       %08X", mCurrentSeed);
        if (mGame.IsNewBestScore())
            ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.22f, 1.0f), "NEW RITUAL RECORD");
        ImGui::Spacing();
        if (ImGui::Button("RESTART  (R / SPACE)", ImVec2(190.0f, 40.0f)))
            RestartGame(false);
        if (ImGui::Button("RETRY SAME SEED  (T)", ImVec2(190.0f, 30.0f)))
            RestartGame(true);
        if (ImGui::Button("CHANGE FATE  (M)", ImVec2(190.0f, 30.0f)))
            ReturnToMenu();
        if (ImGui::Button("QUIT", ImVec2(190.0f, 32.0f)))
            PostQuitMessage(0);
        ImGui::End();
    }
    else if (state == SurvivalGame::RunState::Victory)
    {
        ImGui::SetNextWindowPos(screenCenter, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.90f);
        ImGui::Begin("##victory", nullptr, overlayFlags);
        ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.95f, 1.0f), "THE HOLLOW RING IS BROKEN");
        ImGui::Separator();
        ImGui::Text("MODE       %s", SurvivalGame::PresetName(mGame.GetDifficultyPreset()));
        ImGui::Text("TIME       %.1f s", mGame.GetSurvivalTime());
        ImGui::Text("KILLS      %d", mGame.GetKillCount());
        ImGui::Text("SCORE      %d", mGame.GetScore());
        if (CurrentBestTime() > 0.0f)
            ImGui::Text("BEST CLEAR %.1f s", CurrentBestTime());
        ImGui::Text("SEED       %08X", mCurrentSeed);
        if (mVictoryNewBest)
            ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.22f, 1.0f), "NEW BEST");
        ImGui::Spacing();
        if (ImGui::Button("RESTART  (SPACE / R)", ImVec2(210.0f, 40.0f)))
            RestartGame(false);
        if (ImGui::Button("RETRY SAME SEED  (T)", ImVec2(210.0f, 30.0f)))
            RestartGame(true);
        if (ImGui::Button("CHANGE FATE  (M)", ImVec2(210.0f, 30.0f)))
            ReturnToMenu();
        if (ImGui::Button("QUIT", ImVec2(210.0f, 32.0f)))
            PostQuitMessage(0);
        ImGui::End();
    }

    if (state == SurvivalGame::RunState::Playing &&
        gamePhase != SurvivalGame::GamePhase::Choosing)
    {
        ImDrawList* drawList = ImGui::GetForegroundDrawList();
        const ImU32 reticleColor = mGame.GetSoulMeter01() >= 1.0f
            ? IM_COL32(95, 225, 255, 245)
            : IM_COL32(235, 245, 245, 220);
        drawList->AddCircle(screenCenter, 4.5f, IM_COL32(5, 9, 12, 230), 16, 2.8f);
        drawList->AddCircle(screenCenter, 3.2f, reticleColor, 16, 1.2f);
        drawList->AddCircleFilled(screenCenter, 1.0f, reticleColor);

        if (mGame.GetSurvivalTime() < 18.0f)
        {
            constexpr const char* controlsTip =
                "WASD MOVE   |   J SWING   |   K SOULFIRE   |   Q PARRY   |   SHIFT DASH";
            const ImVec2 textSize = ImGui::CalcTextSize(controlsTip);
            const ImVec2 tipCenter(uiWidth * 0.5f, uiHeight - 28.0f);
            const ImVec2 tipMin(tipCenter.x - textSize.x * 0.5f - 12.0f,
                                tipCenter.y - textSize.y * 0.5f - 7.0f);
            const ImVec2 tipMax(tipCenter.x + textSize.x * 0.5f + 12.0f,
                                tipCenter.y + textSize.y * 0.5f + 7.0f);
            drawList->AddRectFilled(tipMin, tipMax, IM_COL32(7, 12, 16, 190), 6.0f);
            drawList->AddText(ImVec2(tipCenter.x - textSize.x * 0.5f,
                                     tipCenter.y - textSize.y * 0.5f),
                              IM_COL32(205, 220, 224, 235), controlsTip);
        }
    }

    if (mShowDebug)
    {
        ImGui::SetNextWindowPos(ImVec2(uiWidth - 340.0f, 18.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.60f);
        const ImGuiWindowFlags debugFlags =
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBringToFrontOnFocus;

        ImGui::Begin("Debug (F1)", nullptr, debugFlags);
        ImGui::Text("STATE      %s", RunStateName(state));
        ImGui::Text("MODE       %s", SurvivalGame::PresetName(mGame.GetDifficultyPreset()));
        ImGui::Text("DAY        %.1f s  daylight %.2f", mGame.GetDayTime(), mGame.GetDaylightFactor());
        ImGui::Text("FIREBALLS  %d", mGame.GetActiveFireballCount());
        ImGui::Text("BOLTS      %d   KILLS %d", mGame.GetActiveBoltCount(),
                    mGame.GetKillCount());
        ImGui::Text("PYLONS     %d / %d destroyed", mGame.GetDestroyedPylonCount(),
                    mGame.GetPylonCount());
        ImGui::Text("WINDUPS    %d", mGame.GetWindupCount());
        ImGui::Text("PLAYER     %.1f %.1f", mGame.GetPlayer().X, mGame.GetPlayer().Z);
        ImGui::Text("SKIN       %s clips=%d",
                    mUseSkinnedPlayer ? "skinned" : (mUseKnightModel ? "static" : "ghost"),
                    (int)mPlayerClips.size());
        if (mUseSkinnedPlayer)
        {
            const SurvivalGame::Player& player = mGame.GetPlayer();
            const float speed = std::sqrt(player.VelX * player.VelX + player.VelZ * player.VelZ);
            ImGui::Text("ANIM       %s%s  spd=%.1f",
                        mPlayerAnim.ActionClip.empty() ? "locomotion" : mPlayerAnim.ActionClip.c_str(),
                        mPlayerAnim.ActionClip.empty() ? "" : " (action)", speed);
        }
        ImGui::Text("CAMERA     yaw %.2f pitch %.2f", mCameraYaw, mCameraPitch);
        ImGui::Text("AUDIO      %s", mAudio.IsEnabled() ? "on" : "off");
        ImGui::Separator();
        for (int i = 0; i < mGame.GetActiveEnemyCount(); ++i)
        {
            const SurvivalGame::Enemy& enemy = mGame.GetEnemy(i);
            const float dx = enemy.X - mGame.GetPlayer().X;
            const float dz = enemy.Z - mGame.GetPlayer().Z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            ImGui::Text("%d %-10s d=%4.1f cd=%4.2f", i,
                        EnemyPhaseName(enemy.Phase), dist, enemy.AttackCooldown);
        }
        for (int i = 0; i < mGame.GetActiveZombieCount(); ++i)
        {
            const SurvivalGame::Zombie& zombie = mGame.GetZombie(i);
            const float dx = zombie.X - mGame.GetPlayer().X;
            const float dz = zombie.Z - mGame.GetPlayer().Z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            ImGui::Text("R%d %-9s d=%4.1f cd=%4.2f", i,
                        ZombiePhaseName(zombie.Phase), dist, zombie.HitCooldown);
        }
        for (int i = 0; i < mGame.GetActiveWardenCount(); ++i)
        {
            const SurvivalGame::Warden& warden = mGame.GetWarden(i);
            const float dx = warden.X - mGame.GetPlayer().X;
            const float dz = warden.Z - mGame.GetPlayer().Z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            ImGui::Text("W%d %-9s d=%4.1f hp=%d", i,
                        WardenPhaseName(warden.Phase), dist, warden.Health);
        }
        for (int i = 0; i < mGame.GetActiveLichCount(); ++i)
        {
            const SurvivalGame::Lich& lich = mGame.GetLich(i);
            const float dx = lich.X - mGame.GetPlayer().X;
            const float dz = lich.Z - mGame.GetPlayer().Z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            ImGui::Text("L%d %-9s d=%4.1f hp=%d hex=%.1f", i,
                        lich.Phase == SurvivalGame::LichPhase::Spawning ? "Spawning" : "Hover",
                        dist, lich.Health, lich.HexCooldown);
        }
        ImGui::Text("CURSED     %s", mGame.IsSlowedByHex() ? "yes" : "no");
        ImGui::End();

        ImGui::SetNextWindowPos(ImVec2(uiWidth - 348.0f, 360.0f), ImGuiCond_Always);
        // Fixed height with scrolling: the render/tuning panel keeps growing and
        // silently clipped off-screen on smaller windows.
        ImGui::SetNextWindowSize(
            ImVec2(330.0f, std::max(220.0f, uiHeight - 400.0f)), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.60f);
        ImGui::Begin("Render (F1)", nullptr,
                     ImGuiWindowFlags_NoSavedSettings);
        // Quality tier and GPU timing first: these are the numbers being
        // watched while profiling, so they must not need scrolling (M0-1 / M10-1).
        {
            int quality = (int)mQuality;
            if (ImGui::Combo("Quality", &quality,
                             "Low (no bloom/shadows)\0Medium (bloom + 2K shadows)\0High (bloom + 4K shadows)\0"))
            {
                ApplyQualityPreset((QualityPreset)quality, true);
            }
        }
        ImGui::Text("Shadow Map   %u x %u", mShadowMapSize, mShadowMapSize);
        ImGui::Checkbox("Show GPU Timing", &mShowGpuTiming);
        if (mShowGpuTiming)
        {
            if (mGpuTimingActive)
            {
                ImGui::Text("GPU frame    %.3f ms (%.0f fps)", mGpuFrameMs,
                            mGpuFrameMs > 0.0f ? 1000.0f / mGpuFrameMs : 0.0f);
            }
            else
            {
                ImGui::TextDisabled("GPU timestamps unavailable");
            }
        }
        // S0: previous frame's scene submission stats (main + shadow passes).
        ImGui::Text("Draws        %u  (main+shadow)", mStatDrawCalls);
        ImGui::Text("Visible      %u", mStatVisibleItems);
        ImGui::Text("Triangles    %llu", (unsigned long long)mStatTriangles);
        {
            int loadedTextures = 0;
            for (const auto& entry : mTextureSets)
            {
                if (entry.second.SrvIndex != 0)
                    ++loadedTextures;
            }
            ImGui::Text("Textures     %d / %d", loadedTextures, (int)mTextureSets.size());
        }

        ImGui::Separator();
        ImGui::SliderFloat("Mouse Sensitivity", &mMouseSensitivity, 0.2f, 2.5f, "%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            SaveSettings();
        if (ImGui::Checkbox("Invert Y", &mInvertY))
            SaveSettings();
        if (ImGui::Checkbox("Bloom", &mBloomEnabled))
            SaveSettings();
        if (ImGui::Checkbox("Sun/Moon Shadows", &mShadowsEnabled))
            SaveSettings();
        if (ImGui::Checkbox("Vertical Sync (recommended)", &mVSyncEnabled))
            SaveSettings();
        ImGui::Checkbox("Shadow Map View", &mDebugShadowMap);
        if (ImGui::Checkbox("Procedural Materials", &mProceduralMaterials))
            SaveSettings();
        ImGui::Checkbox("Texture Detail", &mTextureDetailEnabled);
        ImGui::SliderFloat("Bloom Intensity", &mBloomIntensity, 0.0f, 2.0f, "%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            SaveSettings();
        ImGui::SliderFloat("Bloom Threshold", &mBloomThreshold, 0.0f, 3.0f, "%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            SaveSettings();
        ImGui::SliderFloat("Exposure", &mExposure, 0.2f, 2.5f, "%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            SaveSettings();
        // M9-2: the inlined gameplay numbers are now tunable live. Difficulty
        // tiers stay untouched (D12); these are formation/aim/spawn knobs.
        if (ImGui::CollapsingHeader("Gameplay Tuning"))
        {
            SurvivalGame::Tuning& tuning = mGame.MutableTuning();
            ImGui::SliderFloat("Formation Near", &tuning.FormationRadiusNear, 6.0f, 20.0f, "%.1f m");
            ImGui::SliderFloat("Formation Far", &tuning.FormationRadiusFar, 6.0f, 24.0f, "%.1f m");
            ImGui::SliderFloat("Backoff Radius", &tuning.BackoffDistance, 3.0f, 12.0f, "%.1f m");
            ImGui::SliderFloat("Attack Band Min", &tuning.AttackBandMin, 4.0f, 14.0f, "%.1f m");
            ImGui::SliderFloat("Attack Band Max", &tuning.AttackBandMax, 8.0f, 22.0f, "%.1f m");
            ImGui::SliderFloat("Aim Spread", &tuning.AimSpreadDegrees, 0.0f, 10.0f, "%.1f deg");
            ImGui::SliderFloat("Bearing Min", &tuning.AttackBearingMinDegrees, 0.0f, 120.0f, "%.0f deg");
            ImGui::SliderFloat("Bearing Max", &tuning.AttackBearingMaxDegrees, 90.0f, 180.0f, "%.0f deg");
            ImGui::SliderFloat("Spawn Clearance", &tuning.SpawnPlayerClearance, 6.0f, 24.0f, "%.1f m");
            ImGui::SliderFloat("Spawn Hard Floor", &tuning.SpawnHardFloor, 4.0f, 20.0f, "%.1f m");
            ImGui::SliderFloat("Zombie Sway", &tuning.ZombieSwayAmount, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Warden Band Max", &tuning.WardenEngageMax, 6.0f, 18.0f, "%.1f m");
            // The sliders bypass SetTuning(), so re-establish min <= max here.
            mGame.ClampTuning();
            if (ImGui::Button("Reset Tuning"))
                mGame.SetTuning(SurvivalGame::Tuning{});
            ImGui::TextDisabled("Prop colliders (build time): tree %.2f crypt %.2f headstone %.2f",
                                mPropTuning.Tree, mPropTuning.Crypt, mPropTuning.Headstone);
        }
        ImGui::End();
    }

    ImGui::Render();
}

float LitShapesApp::GetEnemyPan(const SurvivalGame::Enemy& enemy) const
{
    const SurvivalGame::Player& player = mGame.GetPlayer();
    float dx = enemy.X - player.X;
    float dz = enemy.Z - player.Z;
    const float length = std::sqrt(dx * dx + dz * dz);
    if (length < 1e-4f)
        return 0.0f;

    dx /= length;
    dz /= length;
    const float rightX = std::cos(mCameraYaw);
    const float rightZ = -std::sin(mCameraYaw);
    return Clampf((dx * rightX + dz * rightZ) * 0.85f, -1.0f, 1.0f);
}

float LitShapesApp::GetZombiePan(const SurvivalGame::Zombie& zombie) const
{
    const SurvivalGame::Player& player = mGame.GetPlayer();
    float dx = zombie.X - player.X;
    float dz = zombie.Z - player.Z;
    const float length = std::sqrt(dx * dx + dz * dz);
    if (length < 1e-4f)
        return 0.0f;

    dx /= length;
    dz /= length;
    const float rightX = std::cos(mCameraYaw);
    const float rightZ = -std::sin(mCameraYaw);
    return Clampf((dx * rightX + dz * rightZ) * 0.85f, -1.0f, 1.0f);
}
