#include "LitShapesApp.h"
#include "AppInternal.h"

#include <algorithm>
#include <cassert>
#include <cmath>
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

LRESULT LitShapesApp::MsgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_KEYUP && wParam == VK_ESCAPE)
        return 0;

    if (msg == WM_KEYDOWN)
    {
        const bool repeat = (lParam & (1LL << 30)) != 0;
        if (!repeat)
        {
            if (wParam == VK_ESCAPE)
            {
                TogglePause();
                return 0;
            }
            if (wParam == VK_F1)
            {
                mShowDebug = !mShowDebug;
                return 0;
            }
        }
    }

    if (msg == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE)
        PauseGame();

    if (msg == WM_SIZE && wParam == SIZE_MINIMIZED)
        PauseGame();

    if (msg == WM_ENTERSIZEMOVE)
        PauseGame();

    return D3DApp::MsgProc(hwnd, msg, wParam, lParam);
}

void LitShapesApp::OnMouseDown(WPARAM btnState, int x, int y)
{
    (void)x;
    (void)y;

    if (ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureMouse)
        return;

    if (mGame.GetState() == SurvivalGame::RunState::Ready &&
        btnState == WM_LBUTTONDOWN)
        StartGame();
    else if (mGame.GetState() == SurvivalGame::RunState::Playing)
        SetMouseLookEnabled(true);
}

void LitShapesApp::OnMouseMove(WPARAM btnState, int x, int y)
{
    (void)btnState;

    if (!mLookEnabled || mGame.GetState() != SurvivalGame::RunState::Playing)
        return;
    if (ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureMouse)
        return;

    POINT center = { mClientWidth / 2, mClientHeight / 2 };
    const int dx = x - center.x;
    const int dy = y - center.y;

    if (dx != 0 || dy != 0)
    {
        mCameraYaw += (float)dx * 0.0030f * mMouseSensitivity;
        const float pitchSign = mInvertY ? -1.0f : 1.0f;
        mCameraPitch = Clampf(
            mCameraPitch + (float)dy * 0.0025f * mMouseSensitivity * pitchSign,
            XMConvertToRadians(6.0f), XMConvertToRadians(60.0f));
    }

    POINT screenCenter = center;
    ClientToScreen(mhMainWnd, &screenCenter);
    SetCursorPos(screenCenter.x, screenCenter.y);
}

void LitShapesApp::StartGame()
{
    if (mGame.GetState() != SurvivalGame::RunState::Ready)
        return;

    // Rebuild the run with the preset chosen in the start menu (the initial
    // ResetRun at boot only used the default).
    mCurrentSeed = GenerateRunSeed();
    mGame.SetDifficultyPreset(mSelectedPreset);
    mGame.SetSeed(mCurrentSeed);
    RepositionPylons(mCurrentSeed);
    mGame.ResetRun();
    mGame.StartRun();
    mAudio.ResetTransientSounds();
    mAudio.SetPaused(false);

    mVisualTime = 0.0f;
    mScreenFlash = 0.0f;
    mTrailAccumulator = 0.0f;
    mBoltTrailAccumulator = 0.0f;
    mEmberAccumulator = 0.0f;
    mTrailFireballCursor = 0;
    mTrailBoltCursor = 0;
    mSwingTimer = 0.0f;
    mSmoothPlayerYaw = 0.0f;
    mNovaTimer = 0.0f;
    ResetPlayerAnimation();
    mVictoryNewBest = false;
    mMeleeWasDown = d3dUtil::IsKeyDown('J') || d3dUtil::IsKeyDown(VK_LBUTTON);
    mBoltWasDown = d3dUtil::IsKeyDown('K') || d3dUtil::IsKeyDown(VK_RBUTTON);
    mUltimateWasDown = d3dUtil::IsKeyDown('E');
    for (float& flash : mPylonFlash)
        flash = 0.0f;
    for (ZombieActor& actor : mZombieActors)
        actor.DeathTimer = 0.0f;
    for (ModelActor& actor : mWardenActors)
        actor.DeathTimer = 0.0f;
    for (ModelActor& actor : mLichActors)
        actor.DeathTimer = 0.0f;
    for (WardenAnimState& anim : mWardenAnim)
        anim = WardenAnimState{};
    mBossActor.DeathTimer = 0.0f;
    mBossNovaTimer = 0.0f;
    for (auto& particle : mTrailParticles)
        particle.Age = particle.Lifetime;
    for (RenderItem* item : mTrailItems)
        item->Visible = false;

    mCameraYaw = 0.0f;
    mCameraPitch = XMConvertToRadians(18.0f);
    mCameraDistance = 7.0f;
    mCameraSnap = true;

    SetMouseLookEnabled(true);
}

void LitShapesApp::RestartGame(bool sameSeed)
{
    if (mGame.GetState() != SurvivalGame::RunState::Paused &&
        mGame.GetState() != SurvivalGame::RunState::GameOver &&
        mGame.GetState() != SurvivalGame::RunState::Victory)
        return;

    if (!sameSeed)
        mCurrentSeed = GenerateRunSeed();

    CommitBestScore();
    mGame.SetSeed(mCurrentSeed);
    RepositionPylons(mCurrentSeed);
    mGame.RestartRun();
    mAudio.ResetTransientSounds();
    mAudio.SetPaused(false);

    mVisualTime = 0.0f;
    mScreenFlash = 0.0f;
    mTrailAccumulator = 0.0f;
    mBoltTrailAccumulator = 0.0f;
    mEmberAccumulator = 0.0f;
    mTrailFireballCursor = 0;
    mTrailBoltCursor = 0;
    mSwingTimer = 0.0f;
    mSmoothPlayerYaw = 0.0f;
    mNovaTimer = 0.0f;
    ResetPlayerAnimation();
    mVictoryNewBest = false;
    mMeleeWasDown = d3dUtil::IsKeyDown('J') || d3dUtil::IsKeyDown(VK_LBUTTON);
    mBoltWasDown = d3dUtil::IsKeyDown('K') || d3dUtil::IsKeyDown(VK_RBUTTON);
    mUltimateWasDown = d3dUtil::IsKeyDown('E');
    for (float& flash : mPylonFlash)
        flash = 0.0f;
    for (ZombieActor& actor : mZombieActors)
        actor.DeathTimer = 0.0f;
    for (ModelActor& actor : mWardenActors)
        actor.DeathTimer = 0.0f;
    for (ModelActor& actor : mLichActors)
        actor.DeathTimer = 0.0f;
    for (WardenAnimState& anim : mWardenAnim)
        anim = WardenAnimState{};
    mBossActor.DeathTimer = 0.0f;
    mBossNovaTimer = 0.0f;
    for (auto& particle : mTrailParticles)
        particle.Age = particle.Lifetime;
    for (RenderItem* item : mTrailItems)
        item->Visible = false;

    mCameraYaw = 0.0f;
    mCameraPitch = XMConvertToRadians(18.0f);
    mCameraDistance = 7.0f;
    mCameraSnap = true;

    SetMouseLookEnabled(true);
}

void LitShapesApp::ReturnToMenu()
{
    if (mGame.GetState() != SurvivalGame::RunState::Paused &&
        mGame.GetState() != SurvivalGame::RunState::GameOver &&
        mGame.GetState() != SurvivalGame::RunState::Victory)
    {
        return;
    }

    CommitBestScore();
    mGame.SetDifficultyPreset(mSelectedPreset);
    mGame.ResetRun();
    mAudio.ResetTransientSounds();
    mAudio.SetPaused(false);

    mScreenFlash = 0.0f;
    mShakeTime = 0.0f;
    mFovKick = 0.0f;
    mEmberAccumulator = 0.0f;
    mSwingTimer = 0.0f;
    mSmoothPlayerYaw = 0.0f;
    mNovaTimer = 0.0f;
    ResetPlayerAnimation();
    for (auto& particle : mTrailParticles)
        particle.Age = particle.Lifetime;
    for (RenderItem* item : mTrailItems)
        item->Visible = false;

    mCameraYaw = 0.0f;
    mCameraPitch = XMConvertToRadians(18.0f);
    mCameraDistance = 7.0f;
    mCameraSnap = true;
    SetMouseLookEnabled(false);
}

void LitShapesApp::PauseGame()
{
    if (mGame.GetState() != SurvivalGame::RunState::Playing)
        return;

    mGame.SetPaused(true);
    mAudio.SetPaused(true);
    SetMouseLookEnabled(false);
}

void LitShapesApp::ResumeGame()
{
    if (mGame.GetState() != SurvivalGame::RunState::Paused)
        return;

    mGame.SetPaused(false);
    mAudio.SetPaused(false);
    // A shop paused mid-choice keeps the cursor free.
    SetMouseLookEnabled(mGame.GetPhase() != SurvivalGame::GamePhase::Choosing);
}

void LitShapesApp::TogglePause()
{
    if (mGame.GetState() == SurvivalGame::RunState::Playing)
        PauseGame();
    else if (mGame.GetState() == SurvivalGame::RunState::Paused)
        ResumeGame();
}

void LitShapesApp::PollHotkeys()
{
    // The game exposes no text fields, so global hotkeys stay active even when
    // ImGui has keyboard focus on one of the menu windows.
    const bool spaceDown = d3dUtil::IsKeyDown(VK_SPACE);
    const bool rDown = d3dUtil::IsKeyDown('R');
    const bool pDown = d3dUtil::IsKeyDown('P');
    const bool tDown = d3dUtil::IsKeyDown('T');
    const bool digit1Down = d3dUtil::IsKeyDown('1');
    const bool digit2Down = d3dUtil::IsKeyDown('2');
    const bool digit3Down = d3dUtil::IsKeyDown('3');
    const bool digit4Down = d3dUtil::IsKeyDown('4');
    const bool digit5Down = d3dUtil::IsKeyDown('5');

    // Pylon shop hotkeys: 1/2/3 buy one core card, 4 rerolls, 5 mends,
    // Space/Enter continues.
    if (mGame.GetState() == SurvivalGame::RunState::Playing &&
        mGame.GetPhase() == SurvivalGame::GamePhase::Choosing)
    {
        if (digit1Down && !mDigit1WasDown && mGame.TryBuyUpgrade(0))
            mAudio.PlayBlock(0.0f);
        if (digit2Down && !mDigit2WasDown && mGame.TryBuyUpgrade(1))
            mAudio.PlayBlock(0.0f);
        if (digit3Down && !mDigit3WasDown && mGame.TryBuyUpgrade(2))
            mAudio.PlayBlock(0.0f);
        if (digit4Down && !mDigit4WasDown && mGame.TryRerollShop())
            mAudio.PlayBlock(0.0f);
        if (digit5Down && !mDigit5WasDown && mGame.TryMendInShop())
            mAudio.PlayBlock(0.0f);
        if (spaceDown && !mSpaceWasDown)
        {
            mGame.ContinueShopping();
            SetMouseLookEnabled(true);
            mAudio.PlayPerfectBlock(0.0f);
        }
    }
    else if (spaceDown && !mSpaceWasDown)
    {
        if (mGame.GetState() == SurvivalGame::RunState::Ready)
            StartGame();
        else if (mGame.GetState() == SurvivalGame::RunState::GameOver ||
                 mGame.GetState() == SurvivalGame::RunState::Victory)
            RestartGame();
        else if (mGame.GetState() == SurvivalGame::RunState::Paused)
            ResumeGame();
    }

    if (rDown && !mRWasDown &&
        (mGame.GetState() == SurvivalGame::RunState::GameOver ||
         mGame.GetState() == SurvivalGame::RunState::Paused ||
         mGame.GetState() == SurvivalGame::RunState::Victory))
    {
        RestartGame();
    }

    if (tDown && !mTWasDown &&
        (mGame.GetState() == SurvivalGame::RunState::GameOver ||
         mGame.GetState() == SurvivalGame::RunState::Paused ||
         mGame.GetState() == SurvivalGame::RunState::Victory))
    {
        RestartGame(true);
    }

    if (pDown && !mPWasDown)
        TogglePause();

    // Return to the start menu (difficulty can be re-picked there).
    const bool mDown = d3dUtil::IsKeyDown('M');
    if (mDown && !mMWasDown &&
        (mGame.GetState() == SurvivalGame::RunState::Paused ||
         mGame.GetState() == SurvivalGame::RunState::GameOver ||
         mGame.GetState() == SurvivalGame::RunState::Victory))
    {
        ReturnToMenu();
    }

    // Menu-only: left/right or A/D cycles the chosen difficulty preset.
    const bool leftDown = d3dUtil::IsKeyDown(VK_LEFT) || d3dUtil::IsKeyDown('A');
    const bool rightDown = d3dUtil::IsKeyDown(VK_RIGHT) || d3dUtil::IsKeyDown('D');
    if (mGame.GetState() == SurvivalGame::RunState::Ready)
    {
        int delta = 0;
        if (leftDown && !mLeftWasDown)
            delta -= 1;
        if (rightDown && !mRightWasDown)
            delta += 1;

        if (delta != 0)
        {
            const int count = 3;
            int index = ((int)mSelectedPreset + delta + count) % count;
            mSelectedPreset = (SurvivalGame::DifficultyPreset)index;
            mGame.SetDifficultyPreset(mSelectedPreset);
        }
    }

    mSpaceWasDown = spaceDown;
    mRWasDown = rDown;
    mPWasDown = pDown;
    mTWasDown = tDown;
    mDigit1WasDown = digit1Down;
    mDigit2WasDown = digit2Down;
    mDigit3WasDown = digit3Down;
    mDigit4WasDown = digit4Down;
    mDigit5WasDown = digit5Down;
    mLeftWasDown = leftDown;
    mRightWasDown = rightDown;
    mMWasDown = mDown;
}

void LitShapesApp::SetMouseLookEnabled(bool enabled)
{
    if (mLookEnabled == enabled)
        return;

    mLookEnabled = enabled;

    if (enabled)
    {
        SetCapture(mhMainWnd);
        while (ShowCursor(FALSE) >= 0) {}

        POINT center = { mClientWidth / 2, mClientHeight / 2 };
        ClientToScreen(mhMainWnd, &center);
        SetCursorPos(center.x, center.y);
    }
    else
    {
        if (GetCapture() == mhMainWnd)
            ReleaseCapture();
        while (ShowCursor(TRUE) < 0) {}
    }
}

void LitShapesApp::ProcessGameEvents()
{
    const SurvivalGame::Event* events = mGame.GetEvents();
    const int eventCount = mGame.GetEventCount();

    auto enemyPan = [&](int enemyIndex) -> float
    {
        if (enemyIndex < 0 || enemyIndex >= SurvivalGame::MaxEnemies)
            return 0.0f;
        return GetEnemyPan(mGame.GetEnemy(enemyIndex));
    };

    auto positionPan = [&](float x, float z) -> float
    {
        const SurvivalGame::Player& player = mGame.GetPlayer();
        float dx = x - player.X;
        float dz = z - player.Z;
        const float length = std::sqrt(dx * dx + dz * dz);
        if (length < 1e-4f)
            return 0.0f;
        dx /= length;
        dz /= length;
        const float rightX = std::cos(mCameraYaw);
        const float rightZ = -std::sin(mCameraYaw);
        return Clampf((dx * rightX + dz * rightZ) * 0.85f, -1.0f, 1.0f);
    };

    for (int i = 0; i < eventCount; ++i)
    {
        const SurvivalGame::Event& event = events[i];
        switch (event.Type)
        {
        case SurvivalGame::EventType::ChargeStarted:
            mAudio.StartCharge(event.EnemyIndex, enemyPan(event.EnemyIndex));
            break;

        case SurvivalGame::EventType::FireballFired:
            mAudio.StopCharge(event.EnemyIndex);
            mAudio.PlayFireball(enemyPan(event.EnemyIndex));
            break;

        case SurvivalGame::EventType::PlayerHit:
            mScreenFlashColor = XMFLOAT3(150.0f, 10.0f, 8.0f);
            mScreenFlash = 0.35f;
            AddCameraShake(0.45f, 0.30f);
            mAudio.PlayPlayerHit();
            mAudio.StopAllCharges();
            mSwingTimer = 0.0f;
            TriggerPlayerAction("Hit");
            break;

        case SurvivalGame::EventType::DashStarted:
            mAudio.PlayDash();
            mFovKick = 6.0f;
            mSwingTimer = 0.0f;
            TriggerPlayerAction("Dash");
            break;

        case SurvivalGame::EventType::MeleeSwung:
            mSwingTimer = PlayerSwingDuration;
            TriggerPlayerAction("Attack");
            mAudio.PlaySwing();
            break;

        case SurvivalGame::EventType::MeleeHit:
            EmitBurst(event.X, event.Z, 10, mMaterials["fireTrail"].get(), 1.0f);
            AddCameraShake(0.12f, 0.05f);
            mAudio.PlayMeleeHit();
            break;

        case SurvivalGame::EventType::BoltFired:
            TriggerPlayerAction("Cast");
            mAudio.PlayBoltFire(0.0f);
            break;

        case SurvivalGame::EventType::BoltBurst:
            EmitBurst(event.X, event.Z, 8, mMaterials["soulTrail"].get(), 1.0f);
            break;

        case SurvivalGame::EventType::ZombieKilled:
        {
            if (event.EnemyIndex >= 0 && event.EnemyIndex < SurvivalGame::MaxZombies)
            {
                ZombieActor& actor = mZombieActors[(size_t)event.EnemyIndex];
                actor.DeathTimer = 1.0f;
                actor.DeathX = event.X;
                actor.DeathZ = event.Z;
                actor.DeathYaw = actor.SmoothYaw;
            }
            EmitBurst(event.X, event.Z, 12, mMaterials["soulTrail"].get(), 0.9f);
            mAudio.PlayZombieDeath(positionPan(event.X, event.Z));
            break;
        }

        case SurvivalGame::EventType::EnemyKilled:
            EmitBurst(event.X, event.Z, 10, mMaterials["enemyBone"].get(), 0.7f);
            mAudio.PlayEnemyDeath(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::PylonDamaged:
            mAudio.PlayPylonHit(positionPan(event.X, event.Z));
            AddCameraShake(0.10f, 0.04f);
            break;

        case SurvivalGame::EventType::PylonDestroyed:
            EmitBurst(event.X, event.Z, 24, mMaterials["eyeGlow"].get(), 1.2f);
            AddCameraShake(0.60f, 0.42f);
            mAudio.PlayPylonBreak(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::GuardTriggered:
            if (event.EnemyIndex >= 0 && event.EnemyIndex < SurvivalGame::MaxPylons)
                mPylonFlash[event.EnemyIndex] = 1.2f;
            mAudio.PlayPylonHit(positionPan(event.X, event.Z));
            AddCameraShake(0.20f, 0.10f);
            break;

        case SurvivalGame::EventType::VictoryReached:
            mAudio.StopAllCharges();
            mAudio.PlayVictory();
            SetMouseLookEnabled(false);
            mVictoryNewBest = CommitVictoryRecord();
            break;

        case SurvivalGame::EventType::ZombieSpawned:
            if (event.EnemyIndex >= 0 && event.EnemyIndex < SurvivalGame::MaxZombies)
            {
                ZombieActor& actor = mZombieActors[(size_t)event.EnemyIndex];
                actor.DeathTimer = 0.0f;
                actor.SmoothYaw = mGame.GetZombie(event.EnemyIndex).Yaw;
                mAudio.PlayZombieGroan(GetZombiePan(mGame.GetZombie(event.EnemyIndex)));
            }
            break;

        case SurvivalGame::EventType::FireballBurst:
        {
            EmitBurst(event.X, event.Z, 10);
            const SurvivalGame::Player& player = mGame.GetPlayer();
            const float dx = event.X - player.X;
            const float dz = event.Z - player.Z;
            if (dx * dx + dz * dz < 14.0f * 14.0f)
                AddCameraShake(0.18f, 0.08f);
            break;
        }

        case SurvivalGame::EventType::PlayerDied:
        {
            mAudio.StopAllCharges();
            mAudio.PlayPlayerDied();
            SetMouseLookEnabled(false);
            TriggerPlayerAction("Death");

            const int score = mGame.GetScore();
            const int presetIndex = (int)mGame.GetDifficultyPreset();
            if (score > mBestScores[presetIndex])
            {
                mBestScores[presetIndex] = score;
                SaveBestScore();
                mGame.SetNewBestScore(true);
            }
            break;
        }

        case SurvivalGame::EventType::ChargeCancelled:
            mAudio.StopAllCharges();
            break;

        case SurvivalGame::EventType::BlockStarted:
            // S2: the guard pose is a persistent layer polled via
            // mGame.IsBlocking() in UpdateSkinnedPlayerVisuals.
            break;

        case SurvivalGame::EventType::BlockSuccess:
            mScreenFlashColor = XMFLOAT3(55.0f, 185.0f, 235.0f);
            mScreenFlash = 0.16f;
            AddCameraShake(0.14f, 0.06f);
            EmitBurst(event.X, event.Z, 8, mMaterials["soulTrail"].get(), 1.1f);
            mAudio.PlayBlock(0.0f);
            break;

        case SurvivalGame::EventType::PerfectBlock:
            mScreenFlashColor = XMFLOAT3(90.0f, 220.0f, 255.0f);
            mScreenFlash = 0.30f;
            AddCameraShake(0.28f, 0.16f);
            EmitBurst(event.X, event.Z, 18, mMaterials["eyeGlow"].get(), 1.2f);
            mAudio.PlayPerfectBlock(0.0f);
            break;

        case SurvivalGame::EventType::FireballReflected:
            EmitBurst(event.X, event.Z, 6, mMaterials["soulTrail"].get(), 1.0f);
            mAudio.PlayReflect(0.0f);
            break;

        case SurvivalGame::EventType::UltimateCast:
            mNovaTimer = 0.70f;
            mScreenFlashColor = XMFLOAT3(40.0f, 160.0f, 220.0f);
            mScreenFlash = 0.40f;
            AddCameraShake(0.70f, 0.45f);
            mFovKick = 10.0f;
            mSwingTimer = 0.0f;
            EmitBurst(event.X, event.Z, 28, mMaterials["soulTrail"].get(), 1.3f);
            mAudio.PlayUltimate();
            break;

        case SurvivalGame::EventType::UltimateHit:
            AddCameraShake(0.30f, 0.16f);
            break;

        case SurvivalGame::EventType::WardenSpawned:
            if (event.EnemyIndex >= 0 && event.EnemyIndex < SurvivalGame::MaxWardens)
            {
                ModelActor& actor = mWardenActors[(size_t)event.EnemyIndex];
                actor.DeathTimer = 0.0f;
                actor.SmoothYaw = mGame.GetWarden(event.EnemyIndex).Yaw;
                mWardenAnim[(size_t)event.EnemyIndex] = WardenAnimState{};
            }
            EmitBurst(event.X, event.Z, 12, mMaterials["enemyBone"].get(), 0.8f);
            mAudio.PlayZombieGroan(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::WardenWindup:
            mAudio.PlayWardenCharge(positionPan(event.X, event.Z));
            AddCameraShake(0.15f, 0.06f);
            break;

        case SurvivalGame::EventType::WardenCharge:
            // M10-2: dedicated armour rush instead of the knight's dash whoosh.
            mAudio.PlayDash();
            AddCameraShake(0.20f, 0.10f);
            break;

        case SurvivalGame::EventType::WardenHit:
            EmitBurst(event.X, event.Z, 14, mMaterials["enemyBone"].get(), 0.9f);
            AddCameraShake(0.35f, 0.20f);
            mAudio.PlayMeleeHit();
            break;

        case SurvivalGame::EventType::WardenKilled:
            if (event.EnemyIndex >= 0 && event.EnemyIndex < SurvivalGame::MaxWardens)
            {
                ModelActor& actor = mWardenActors[(size_t)event.EnemyIndex];
                actor.DeathTimer = 1.0f;
                actor.DeathX = event.X;
                actor.DeathZ = event.Z;
                actor.DeathYaw = actor.SmoothYaw;
            }
            EmitBurst(event.X, event.Z, 20, mMaterials["enemyBone"].get(), 1.1f);
            mAudio.PlayWardenDeath(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::LichSpawned:
            if (event.EnemyIndex >= 0 && event.EnemyIndex < SurvivalGame::MaxLiches)
            {
                ModelActor& actor = mLichActors[(size_t)event.EnemyIndex];
                actor.DeathTimer = 0.0f;
                actor.SmoothYaw = mGame.GetLich(event.EnemyIndex).Yaw;
            }
            EmitBurst(event.X, event.Z, 12, mMaterials["soulTrail"].get(), 0.9f);
            mAudio.PlayLichCast(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::LichCast:
            EmitBurst(event.X, event.Z, 10, mMaterials["hexZone"].get(), 1.6f);
            mAudio.PlayLichCast(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::HexSpawned:
            EmitBurst(event.X, event.Z, 8, mMaterials["hexZone"].get(), 0.4f);
            break;

        case SurvivalGame::EventType::HexExpired:
            EmitBurst(event.X, event.Z, 4, mMaterials["hexZone"].get(), 0.3f);
            break;

        case SurvivalGame::EventType::LichBoltFired:
            mAudio.PlayLichBolt(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::LichKilled:
            if (event.EnemyIndex >= 0 && event.EnemyIndex < SurvivalGame::MaxLiches)
            {
                ModelActor& actor = mLichActors[(size_t)event.EnemyIndex];
                actor.DeathTimer = 1.0f;
                actor.DeathX = event.X;
                actor.DeathZ = event.Z;
                actor.DeathYaw = actor.SmoothYaw;
            }
            EmitBurst(event.X, event.Z, 18, mMaterials["eyeGlow"].get(), 1.0f);
            mAudio.PlayEnemyDeath(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::PickupCollected:
            EmitBurst(event.X, event.Z, 4, mMaterials["soulTrail"].get(), 0.7f);
            mAudio.PlayPickup(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::PickupExpired:
            break;

        case SurvivalGame::EventType::UpgradeOffered:
            mAudio.PlayPerfectBlock(0.0f);
            break;

        case SurvivalGame::EventType::UpgradePurchased:
            mAudio.PlayBlock(0.0f);
            break;

        case SurvivalGame::EventType::UpgradeSkipped:
            break;

        case SurvivalGame::EventType::BossIntro:
            mAudio.StopAllCharges();
            mScreenFlashColor = XMFLOAT3(110.0f, 30.0f, 150.0f);
            mScreenFlash = 0.42f;
            AddCameraShake(0.55f, 0.40f);
            mAudio.PlayBossRoar();
            break;

        case SurvivalGame::EventType::BossSpawned:
            // Keep the reveal readable under Bloom: fewer particles, a shorter
            // flash and a softer shake so the silhouette is not washed out.
            EmitBurst(event.X, event.Z, 24, mMaterials["eyeGlow"].get(), 1.2f);
            mScreenFlashColor = XMFLOAT3(180.0f, 30.0f, 40.0f);
            mScreenFlash = 0.32f;
            AddCameraShake(0.60f, 0.45f);
            mAudio.PlayBossRoar();
            break;

        case SurvivalGame::EventType::BossPhaseChanged:
            mScreenFlash = 0.30f;
            mScreenFlashColor = event.EnemyIndex >= 3
                ? XMFLOAT3(120.0f, 190.0f, 255.0f)
                : (event.EnemyIndex == 2 ? XMFLOAT3(170.0f, 60.0f, 255.0f)
                                         : XMFLOAT3(200.0f, 40.0f, 50.0f));
            AddCameraShake(0.50f, 0.30f);
            mAudio.PlayBossPhase();
            break;

        case SurvivalGame::EventType::BossAttack:
            switch (event.EnemyIndex)
            {
            case 0:
            case 1:
                mAudio.PlayFireball(0.0f);
                break;
            case 2:
                mAudio.PlayZombieGroan(0.0f);
                break;
            case 3:
                mAudio.PlayPylonHit(0.0f);
                break;
            case 4:
                mAudio.PlayZombieGroan(0.0f);
                AddCameraShake(0.40f, 0.20f);
                break;
            default:
                mAudio.PlayPylonHit(0.0f);
                AddCameraShake(0.30f, 0.15f);
                break;
            }
            break;

        case SurvivalGame::EventType::BossNova:
            mBossNovaTimer = 0.80f;
            mBossNovaX = event.X;
            mBossNovaZ = event.Z;
            EmitBurst(event.X, event.Z, 30, mMaterials["bossCore2"].get(), 1.2f);
            mScreenFlashColor = XMFLOAT3(160.0f, 70.0f, 255.0f);
            mScreenFlash = 0.45f;
            AddCameraShake(0.80f, 0.50f);
            mAudio.PlayUltimate();
            break;

        case SurvivalGame::EventType::BossDefeated:
            mBossActor.DeathTimer = 1.6f;
            mBossActor.DeathX = event.X;
            mBossActor.DeathZ = event.Z;
            mBossActor.DeathYaw = mBossActor.SmoothYaw;
            mBossNovaTimer = 0.80f;
            mBossNovaX = event.X;
            mBossNovaZ = event.Z;
            EmitBurst(event.X, event.Z, 50, mMaterials["eyeGlow"].get(), 1.5f);
            mScreenFlashColor = XMFLOAT3(200.0f, 200.0f, 255.0f);
            mScreenFlash = 0.70f;
            AddCameraShake(1.20f, 0.80f);
            mAudio.PlayBossRoar();
            break;

        case SurvivalGame::EventType::BossStaggered:
            EmitBurst(event.X, event.Z, 22, mMaterials["enemyBone"].get(), 1.4f);
            AddCameraShake(0.42f, 0.24f);
            mAudio.PlayPylonHit(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::PylonResonated:
            EmitBurst(event.X, event.Z, 16, mMaterials["eyeGlow"].get(), 3.1f);
            mAudio.PlayPylonHit(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::PylonResonanceBurst:
            EmitBurst(event.X, event.Z, 24, mMaterials["eyeGlow"].get(), 1.2f);
            AddCameraShake(0.38f, 0.22f);
            mAudio.PlayPerfectBlock(0.0f);
            mAudio.PlayPylonHit(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::GuardWaveCleared:
            EmitBurst(event.X, event.Z, 18, mMaterials["eyeGlow"].get(), 1.0f);
            mAudio.PlayPerfectBlock(0.0f);
            break;
        }
    }
}

void LitShapesApp::LoadSettings()
{
    std::ifstream fin("settings.txt");
    if (!fin)
        return;

    std::string line;
    std::getline(fin, line);
    if (line != "v1" && line != "v2")
        return;

    UINT requestedShadowSize = mShadowMapSize;

    while (std::getline(fin, line))
    {
        std::istringstream iss(line);
        std::string key;
        iss >> key;
        if (key == "sensitivity")
        {
            iss >> mMouseSensitivity;
        }
        else if (key == "invertY")
        {
            int value = 0;
            iss >> value;
            mInvertY = value != 0;
        }
        else if (key == "bloom")
        {
            int value = 1;
            iss >> value;
            mBloomEnabled = value != 0;
        }
        else if (key == "bloomIntensity")
        {
            iss >> mBloomIntensity;
        }
        else if (key == "bloomThreshold")
        {
            iss >> mBloomThreshold;
        }
        else if (key == "exposure")
        {
            iss >> mExposure;
        }
        else if (key == "shadows")
        {
            int value = 1;
            iss >> value;
            mShadowsEnabled = value != 0;
        }
        else if (key == "vsync")
        {
            int value = 1;
            iss >> value;
            mVSyncEnabled = value != 0;
        }
        else if (key == "materials")
        {
            int value = 1;
            iss >> value;
            mProceduralMaterials = value != 0;
        }
        else if (key == "quality")
        {
            int value = (int)QualityPreset::Medium;
            iss >> value;
            value = value < 0 ? 0 : (value > 2 ? 2 : value);
            mQuality = (QualityPreset)value;
        }
        else if (key == "shadowSize")
        {
            UINT size = DefaultShadowMapSize;
            iss >> size;
            requestedShadowSize = size >= 4096u ? 4096u : 2048u;
        }
    }

    mMouseSensitivity = Clampf(mMouseSensitivity, 0.2f, 2.5f);
    mBloomIntensity = Clampf(mBloomIntensity, 0.0f, 2.0f);
    mBloomThreshold = Clampf(mBloomThreshold, 0.0f, 3.0f);
    mExposure = Clampf(mExposure, 0.2f, 2.5f);

    // The shadow map was created at the default size during Initialize.
    if (requestedShadowSize != mShadowMapSize)
        ApplyShadowMapSize(requestedShadowSize);
}

void LitShapesApp::SaveSettings()
{
    std::ofstream fout("settings.txt", std::ios::trunc);
    if (!fout)
        return;

    fout << "v2\n";
    fout << "sensitivity " << mMouseSensitivity << "\n";
    fout << "invertY " << (mInvertY ? 1 : 0) << "\n";
    fout << "bloom " << (mBloomEnabled ? 1 : 0) << "\n";
    fout << "bloomIntensity " << mBloomIntensity << "\n";
    fout << "bloomThreshold " << mBloomThreshold << "\n";
    fout << "exposure " << mExposure << "\n";
    fout << "shadows " << (mShadowsEnabled ? 1 : 0) << "\n";
    fout << "vsync " << (mVSyncEnabled ? 1 : 0) << "\n";
    fout << "materials " << (mProceduralMaterials ? 1 : 0) << "\n";
    fout << "quality " << (int)mQuality << "\n";
    fout << "shadowSize " << mShadowMapSize << "\n";
}

void LitShapesApp::LoadBestScore()
{
    constexpr const char* RecordVersion = "v2";
    auto resetRecords = [this]()
    {
        for (int i = 0; i < 3; ++i)
        {
            mBestScores[i] = 0;
            mBestTimes[i] = 0;
        }
    };

    std::ifstream fin("best_score.txt");
    std::string header;
    if (!fin || !std::getline(fin, header) || header != RecordVersion)
    {
        // Old (unversioned) records are invalid under the new score rules.
        resetRecords();
        SaveBestScore();
        return;
    }

    int values[6] = {};
    if (!(fin >> values[0] >> values[1] >> values[2]
              >> values[3] >> values[4] >> values[5]))
    {
        resetRecords();
        SaveBestScore();
        return;
    }

    for (int i = 0; i < 3; ++i)
    {
        mBestScores[i] = std::max(0, values[i * 2]);
        mBestTimes[i] = std::max(0, values[i * 2 + 1]);
    }
}

void LitShapesApp::SaveBestScore()
{
    std::ofstream fout("best_score.txt", std::ios::trunc);
    if (fout)
    {
        fout << "v2\n"
             << mBestScores[0] << ' ' << mBestTimes[0] << ' '
             << mBestScores[1] << ' ' << mBestTimes[1] << ' '
             << mBestScores[2] << ' ' << mBestTimes[2] << '\n';
    }
}

int LitShapesApp::CurrentBestScore() const
{
    return mBestScores[(int)mGame.GetDifficultyPreset()];
}

float LitShapesApp::CurrentBestTime() const
{
    return (float)mBestTimes[(int)mGame.GetDifficultyPreset()] / 10.0f;
}

void LitShapesApp::CommitBestScore()
{
    const int score = mGame.GetScore();
    int& best = mBestScores[(int)mGame.GetDifficultyPreset()];
    if (score <= best)
        return;

    best = score;
    SaveBestScore();
}

bool LitShapesApp::CommitVictoryRecord()
{
    const int preset = (int)mGame.GetDifficultyPreset();
    bool newBest = false;

    const int score = mGame.GetScore();
    if (score > mBestScores[preset])
    {
        mBestScores[preset] = score;
        newBest = true;
    }

    const int timeTenths = (int)std::lround(mGame.GetSurvivalTime() * 10.0f);
    if (timeTenths > 0 &&
        (mBestTimes[preset] == 0 || timeTenths < mBestTimes[preset]))
    {
        mBestTimes[preset] = timeTenths;
        newBest = true;
    }

    if (newBest)
        SaveBestScore();
    return newBest;
}
