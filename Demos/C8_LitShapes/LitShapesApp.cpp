#include "LitShapesApp.h"
#include "AppInternal.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#define NOMINMAX
#include <windows.h>
#include <imm.h>

#pragma comment(lib, "imm32.lib")

using Microsoft::WRL::ComPtr;
using namespace DirectX;
using namespace DirectX::PackedVector;
using namespace appdetail;

// Frames in flight. Declared extern in Common/d3dUtil.h, so exactly one
// translation unit defines it.
extern const int gNumFrameResources = LitShapesApp::FrameResourceCount;

namespace
{
    std::string CmdValue(const std::string& cmdLine, const char* key,
                         const std::string& fallback)
    {
        const std::string token(key);
        size_t pos = cmdLine.find(token);
        if (pos == std::string::npos)
            return fallback;

        pos += token.size();
        while (pos < cmdLine.size() && (cmdLine[pos] == '=' || cmdLine[pos] == ' '))
            ++pos;

        size_t end = pos;
        while (end < cmdLine.size() && cmdLine[end] != ' ')
            ++end;
        return cmdLine.substr(pos, end - pos);
    }

    // Targeted parry assertion: a frontal shot must be reflected without
    // damage, while a flank shot must still connect.
    bool RunBlockParryTest()
    {
        SurvivalGame game;
        game.SetStaticColliders({});
        game.SetPylonSpots({});
        game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
        game.SetSeed(424242u);
        game.ResetRun();
        game.StartRun();

        constexpr float dt = SurvivalGame::FixedDt;

        game.SpawnTestFireball(0.0f, 3.0f, 0.0f, -12.0f, -1);
        bool reflected = false;
        for (int i = 0; i < 240; ++i)
        {
            game.Advance(dt, 0.0f, 0.0f, false, false, false, true, false, 0.0f, 1.0f);
            const SurvivalGame::Fireball& fireball = game.GetFireball(0);
            if (!fireball.Active)
                break;
            if (fireball.Reflected)
            {
                reflected = true;
                break;
            }
        }
        const bool tookNoDamage = game.GetHealth() == SurvivalGame::MaxHealth;

        // Wait out the guard cooldown before the flank test.
        for (int i = 0; i < 200; ++i)
            game.Advance(dt, 0.0f, 0.0f, false, false, false, true, false, 0.0f, 1.0f);

        const int healthBefore = game.GetHealth();
        game.SpawnTestFireball(3.0f, 0.0f, -12.0f, 0.0f, -1);
        for (int i = 0; i < 240; ++i)
            game.Advance(dt, 0.0f, 0.0f, false, false, false, true, false, 0.0f, 1.0f);
        const bool sideHit = game.GetHealth() < healthBefore;

        return reflected && tookNoDamage && sideHit;
    }

    // M5 regression: the warden must telegraph and connect a charge, and the
    // lich must drop a curse and lob ghost fire. Both are placed explicitly so
    // the check does not depend on how fast the bot finishes the run.
    bool RunEliteTest()
    {
        constexpr float dt = SurvivalGame::FixedDt;

        bool wardenOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({});
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(5150u);
            game.ResetRun();
            game.StartRun();
            game.SpawnTestWarden(0.0f, 5.0f);

            bool windup = false;
            bool charge = false;
            int playerHits = 0;
            for (int i = 0; i < 360; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                for (int e = 0; e < game.GetEventCount(); ++e)
                {
                    const SurvivalGame::Event& event = game.GetEvents()[e];
                    if (event.Type == SurvivalGame::EventType::WardenWindup)
                        windup = true;
                    else if (event.Type == SurvivalGame::EventType::WardenCharge)
                        charge = true;
                    else if (event.Type == SurvivalGame::EventType::PlayerHit)
                        ++playerHits;
                }
            }
            wardenOk = windup && charge && playerHits >= 1;
        }

        bool lichOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({});
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(6161u);
            game.ResetRun();
            game.StartRun();
            game.SpawnTestLich(0.0f, 15.0f);

            bool hex = false;
            bool bolt = false;
            for (int i = 0; i < 720; ++i) // 6 s
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                for (int e = 0; e < game.GetEventCount(); ++e)
                {
                    const SurvivalGame::Event& event = game.GetEvents()[e];
                    if (event.Type == SurvivalGame::EventType::HexSpawned)
                        hex = true;
                    else if (event.Type == SurvivalGame::EventType::LichBoltFired)
                        bolt = true;
                }
            }
            lichOk = hex && bolt;
        }

        return wardenOk && lichOk;
    }

    // Input regression: an edge-triggered melee request raised on a render
    // frame with no fixed step must survive until a step consumes it.
    bool RunInputLatchTest()
    {
        SurvivalGame game;
        game.SetStaticColliders({});
        game.SetPylonSpots({});
        game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
        game.SetSeed(31337u);
        game.ResetRun();
        game.StartRun();

        constexpr float dt = SurvivalGame::FixedDt;
        bool swung = false;
        for (int i = 0; i < 8; ++i)
        {
            // dt / 4 means most calls do not run a fixed step.
            game.Advance(dt * 0.25f, 0.0f, 0.0f, false, i == 0, false,
                         false, false, 0.0f, 1.0f);
            for (int e = 0; e < game.GetEventCount(); ++e)
            {
                if (game.GetEvents()[e].Type == SurvivalGame::EventType::MeleeSwung)
                    swung = true;
            }
        }
        return swung;
    }

    // M6/M7 regression: a broken pylon freezes the sim into the shop, and the
    // final pylon starts the boss whose health phases end in victory.
    int RunShopBossTest()
    {
        constexpr float dt = SurvivalGame::FixedDt;

        bool shopOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 3.0f }, { 40.0f, 40.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(7171u);
            game.ResetRun();
            game.StartRun();

            for (int i = 0; i < 600; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, true, false,
                             false, false, 0.0f, 1.0f);
                if (game.GetPhase() == SurvivalGame::GamePhase::Choosing)
                    break;
            }

            const bool opened =
                game.GetPhase() == SurvivalGame::GamePhase::Choosing;
            const float frozenTime = game.GetSurvivalTime();
            for (int i = 0; i < 120; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
            }
            const bool frozen = game.GetSurvivalTime() == frozenTime;
            game.ContinueShopping();
            const bool resumed =
                game.GetPhase() == SurvivalGame::GamePhase::Purify;
            shopOk = opened && frozen && resumed;
        }

        bool bossOk = false;
        bool interpOk = false;
        bool introClearOk = false;
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 3.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(8181u);
            game.ResetRun();
            game.StartRun();

            bool introBoltInjected = false;
            for (int i = 0; i < 900; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, true, false,
                             false, false, 0.0f, 1.0f);
                if (game.GetPhase() == SurvivalGame::GamePhase::BossIntro &&
                    !introBoltInjected)
                {
                    // Zero velocity keeps it alive through the whole intro.
                    game.SpawnTestBolt(0.0f, -20.0f, 0.0f, 0.0f);
                    introBoltInjected = true;
                }
                if (game.GetPhase() == SurvivalGame::GamePhase::Choosing)
                    game.ContinueShopping();
                if (game.GetPhase() == SurvivalGame::GamePhase::BossFight &&
                    game.IsBossActive())
                {
                    break;
                }
                if (game.GetState() != SurvivalGame::RunState::Playing)
                    break;
            }

            const bool fighting =
                game.GetPhase() == SurvivalGame::GamePhase::BossFight &&
                game.IsBossActive();
            if (fighting)
            {
                bool boltsCleared = introBoltInjected;
                for (int i = 0; i < SurvivalGame::MaxBolts; ++i)
                {
                    if (game.GetBolt(i).Active)
                        boltsCleared = false;
                }
                introClearOk = boltsCleared;

                // Let the boss finish its 0.9 s rise before testing phases.
                for (int i = 0; i < 130; ++i)
                {
                    game.Advance(dt, 0.0f, 0.0f, false, false, false,
                                 false, false, 0.0f, 1.0f);
                }

                // QA-01: every fixed step must snapshot the boss so render
                // interpolation uses [previous, current], not [origin, current].
                // Move the knight so the idle boss has to stalk.
                for (int i = 0; i < 30; ++i)
                {
                    game.Advance(dt, 1.0f, 0.0f, false, false, false,
                                 false, false, 1.0f, 0.0f);
                }

                const SurvivalGame::Boss beforeStep = game.GetBoss();
                game.Advance(dt, 1.0f, 0.0f, false, false, false,
                             false, false, 1.0f, 0.0f);
                const SurvivalGame::Boss afterStep = game.GetBoss();
                const bool snapshotOk =
                    std::fabs(afterStep.PrevX - beforeStep.X) <= 1e-4f &&
                    std::fabs(afterStep.PrevZ - beforeStep.Z) <= 1e-4f;
                const bool bossMoved =
                    std::fabs(afterStep.X - afterStep.PrevX) +
                    std::fabs(afterStep.Z - afterStep.PrevZ) > 1e-4f;

                const auto renderMatches = [&](float alpha)
                {
                    const SurvivalGame::Boss raw = game.GetBoss();
                    const SurvivalGame::Boss render = game.GetBossRender();
                    const float renderAlpha =
                        Clampf(game.GetRenderAlpha(), 0.0f, 1.0f);
                    const float expectedX =
                        raw.PrevX + (raw.X - raw.PrevX) * renderAlpha;
                    const float expectedZ =
                        raw.PrevZ + (raw.Z - raw.PrevZ) * renderAlpha;
                    return std::fabs(render.X - expectedX) <= 1e-4f &&
                           std::fabs(render.Z - expectedZ) <= 1e-4f &&
                           std::fabs(renderAlpha - alpha) <= 1e-3f;
                };

                // alpha ~0.25 (low refresh) and ~0.9 (high refresh).
                game.Advance(dt * 0.25f, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                const bool lowAlphaOk = renderMatches(0.25f);
                game.Advance(dt * 0.75f, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                game.Advance(dt * 0.90f, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                const bool highAlphaOk = renderMatches(0.90f);
                interpOk = snapshotOk && bossMoved && lowAlphaOk && highAlphaOk;

                game.DamageTestBoss(11);
                game.Advance(dt, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                const bool phase2 = game.GetBoss().Phase == 2;

                game.DamageTestBoss(11);
                game.Advance(dt, 0.0f, 0.0f, false, false, false,
                             false, false, 0.0f, 1.0f);
                const bool phase3 = game.GetBoss().Phase == 3;

                game.DamageTestBoss(20);
                const bool victory =
                    game.GetState() == SurvivalGame::RunState::Victory &&
                    game.GetPhase() == SurvivalGame::GamePhase::Done;
                bossOk = phase2 && phase3 && victory;
            }
        }

        return (shopOk ? 0 : 1) | (bossOk ? 0 : 2) | (interpOk ? 0 : 4) |
               (introClearOk ? 0 : 8);
    }

    int RunSelfTest(const std::string& cmdLine)
    {
        const uint32_t seed = (uint32_t)std::strtoul(
            CmdValue(cmdLine, "--seed", "20261209").c_str(), nullptr, 10);
        const float seconds = (float)std::atof(
            CmdValue(cmdLine, "--seconds", "180").c_str());
        const int preset = std::atoi(CmdValue(cmdLine, "--preset", "1").c_str());

        // M9-3: explicit score/time/event bounds per preset so "score in a sane
        // range" is falsifiable. Values are the 2026-12-10 M7 numbers measured
        // over seeds 20261209 / 424242 / 777; widen only when the design
        // changes, never to hide a failure.
        struct ScoreBound
        {
            int MinScore;
            int MaxScore;
            float MinTime;
            float MaxTime;
            int MinPylons;
            int MinBossKills;
        };
        static const ScoreBound bounds[3] = {
            // Relaxed: 3/3 victories, 64.5-66.5 s.
            { 4000, 12000, 40.0f, 200.0f, 3, 1 },
            // Standard: 2/3 victories, 74.3-74.5 s.
            { 3500, 12000, 30.0f, 200.0f, 3, 0 },
            // Nightmare: 2/3 victories, 20.0-83.5 s (seed 777 dies early).
            { 1000, 14000, 10.0f, 200.0f, 1, 0 },
        };
        const ScoreBound& bound =
            bounds[preset < 0 ? 1 : (preset > 2 ? 1 : preset)];

        std::vector<SurvivalGame::PylonSpot> spots;
        for (int i = 0; i < SurvivalGame::MaxPylons; ++i)
        {
            const float angle = TwoPi * (float)i / (float)SurvivalGame::MaxPylons + 0.37f;
            spots.push_back({ std::cos(angle) * 44.0f, std::sin(angle) * 44.0f });
        }

        auto runOnce = [&]()
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots(spots);
            return game.RunHeadless(seconds, SurvivalGame::FixedDt, seed, preset, true);
        };

        const SurvivalGame::SimStats a = runOnce();
        const SurvivalGame::SimStats b = runOnce();
        const bool deterministic = a.StateHash == b.StateHash;
        const bool blockParry = RunBlockParryTest();
        const bool inputLatch = RunInputLatchTest();
        const bool elite = RunEliteTest();
        const int shopBoss = RunShopBossTest();

        // M9-3: explicit, falsifiable score/time/event bounds (see bounds table).
        const bool thresholdsOk =
            a.Score >= bound.MinScore && a.Score <= bound.MaxScore &&
            a.SurvivalTime >= bound.MinTime && a.SurvivalTime <= bound.MaxTime &&
            a.PylonsDestroyed >= bound.MinPylons &&
            a.BossKills >= bound.MinBossKills;

        std::ostringstream out;
        out << "SELFTEST seed=" << seed
            << " preset=" << preset
            << " seconds=" << seconds << "\n";
        out << "  kills=" << a.Kills
            << " pylons=" << a.PylonsDestroyed
            << " hits=" << a.Hits
            << " bolts=" << a.BoltsFired
            << " melee=" << a.MeleeSwings
            << " guardReq=" << a.GuardRequests
            << " guards=" << a.Guards
            << " blocks=" << a.Blocks
            << " reflects=" << a.Reflects
            << " ultimates=" << a.Ultimates
            << " wardens=" << a.WardensKilled
            << " liches=" << a.LichesKilled
            << " shards=" << a.Shards
            << " upgrades=" << a.Upgrades
            << " boss=" << a.BossKills
            << " score=" << a.Score
            << " time=" << a.SurvivalTime
            << " victory=" << (a.Victory ? 1 : 0) << "\n";
        out << "  hashA=" << a.StateHash << " hashB=" << b.StateHash << "\n";
        out << "  DETERMINISM " << (deterministic ? "PASS" : "FAIL") << "\n";
        out << "  BLOCKTEST " << (blockParry ? "PASS" : "FAIL") << "\n";
        out << "  INPUTTEST " << (inputLatch ? "PASS" : "FAIL") << "\n";
        out << "  M5TEST " << (elite ? "PASS" : "FAIL") << "\n";
        out << "  M6M7TEST " << (shopBoss == 0 ? "PASS" : "FAIL")
            << " shop=" << ((shopBoss & 1) ? "FAIL" : "PASS")
            << " boss=" << ((shopBoss & 2) ? "FAIL" : "PASS")
            << " interp=" << ((shopBoss & 4) ? "FAIL" : "PASS")
            << " clear=" << ((shopBoss & 8) ? "FAIL" : "PASS") << "\n";
        out << "  THRESHOLDS " << (thresholdsOk ? "PASS" : "FAIL")
            << " score=" << a.Score << " in [" << bound.MinScore << ","
            << bound.MaxScore << "]"
            << " time=" << a.SurvivalTime << " in [" << bound.MinTime << ","
            << bound.MaxTime << "]"
            << " pylons=" << a.PylonsDestroyed << ">=" << bound.MinPylons
            << " boss=" << a.BossKills << ">=" << bound.MinBossKills << "\n";

        const std::string text = out.str();
        std::ofstream fout("selftest_result.txt", std::ios::trunc);
        if (fout)
            fout << text;

        OutputDebugStringA(text.c_str());
        if (AttachConsole(ATTACH_PARENT_PROCESS))
        {
            fputs(text.c_str(), stdout);
            fflush(stdout);
            FreeConsole();
        }

        return (deterministic && blockParry && inputLatch && elite &&
                shopBoss == 0 && thresholdsOk) ? 0 : 2;
    }
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE prevInstance,
    PSTR cmdLine, int showCmd)
{
#if defined(DEBUG) | defined(_DEBUG)
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif

    const std::string commandLine = cmdLine != nullptr ? cmdLine : "";
    if (commandLine.find("--selftest") != std::string::npos)
        return RunSelfTest(commandLine);

    try
    {
        LitShapesApp theApp(hInstance);
        if (!theApp.Initialize())
            return 0;

        return theApp.Run();
    }
    catch (DxException& e)
    {
        MessageBox(nullptr, e.ToString().c_str(), L"HR Failed", MB_OK);
        return 0;
    }
}

LitShapesApp::LitShapesApp(HINSTANCE hInstance)
    : D3DApp(hInstance)
{
    mMainWndCaption = L"The Hollow Ring";
    mSkullInstances.reserve(MaxSkullInstances);
    mDecorSkullInstances.reserve(16);
}

LitShapesApp::~LitShapesApp()
{
    SaveSettings();
    if (md3dDevice != nullptr)
        FlushCommandQueue();
}

bool LitShapesApp::Initialize()
{
    if (!D3DApp::Initialize())
        return false;

    // The game has no text entry; detach the IME so letter hotkeys are delivered
    // as normal WM_KEYDOWN messages instead of VK_PROCESSKEY.
    ImmAssociateContextEx(mhMainWnd, nullptr, 0);

    mUploadBatch->Begin(D3D12_COMMAND_LIST_TYPE_DIRECT);

    std::unique_ptr<MeshGeometry> shapeGeo =
        d3dUtil::BuildShapeGeometry(md3dDevice.Get(), *mUploadBatch.get());
    if (shapeGeo != nullptr)
        mGeometries[shapeGeo->Name] = std::move(shapeGeo);

    std::unique_ptr<MeshGeometry> skullGeo =
        d3dUtil::BuildSkullGeometry(md3dDevice.Get(), *mUploadBatch.get());
    if (skullGeo != nullptr)
        mGeometries[skullGeo->Name] = std::move(skullGeo);

    // Skinned knight first; fall back to the legacy static mesh and then ghost.
    mPlayerParts = d3dUtil::BuildSkinnedTxtModelGeometrySet(
        md3dDevice.Get(), *mUploadBatch.get(),
        "Models/player_skinned/manifest.txt",
        "Models/player_skinned/player_rig.txt",
        "playerSkinnedGeo", mPlayerSkin, mPlayerClips);
    mUseSkinnedPlayer = !mPlayerParts.empty() && mPlayerSkin.BoneCount() > 0;
    if (mUseSkinnedPlayer)
    {
        mPlayerBoneMats.assign(mPlayerSkin.BoneCount(), MathHelper::Identity4x4());
    }
    else
    {
        // Colour-grouped static knight: the fallback when the rig is missing.
        mPlayerParts = d3dUtil::BuildTxtModelGeometrySet(
            md3dDevice.Get(), *mUploadBatch.get(), "Models/player/manifest.txt", "playerGeo");
    }

    // Blender-authored props. A missing manifest just leaves the set empty and
    // the builders fall back to primitives.
    const char* propNames[] = {
        "headstone_a", "headstone_b", "cross", "tree", "crypt",
        "fence", "obelisk", "lantern", "pillar", "pillar_broken",
        "ritual_pylon"
    };
    for (const char* propName : propNames)
    {
        PropSet set;
        set.Parts = d3dUtil::BuildTxtModelGeometrySet(
            md3dDevice.Get(), *mUploadBatch.get(),
            std::string("Models/props/") + propName + "/manifest.txt",
            std::string("prop_") + propName);
        if (!set.Parts.empty())
            mPropTypes[propName] = std::move(set);
    }

    mZombieModel.Parts = d3dUtil::BuildTxtModelGeometrySet(
        md3dDevice.Get(), *mUploadBatch.get(), "Models/zombie/manifest.txt", "zombieGeo");

    mWardenModel.Parts = d3dUtil::BuildTxtModelGeometrySet(
        md3dDevice.Get(), *mUploadBatch.get(), "Models/warden/manifest.txt", "wardenGeo");
    mLichModel.Parts = d3dUtil::BuildTxtModelGeometrySet(
        md3dDevice.Get(), *mUploadBatch.get(), "Models/lich/manifest.txt", "lichGeo");
    mBossModel.Parts = d3dUtil::BuildTxtModelGeometrySet(
        md3dDevice.Get(), *mUploadBatch.get(), "Models/boss/manifest.txt", "bossGeo");

    std::future<void> result = mUploadBatch->End(mCommandQueue.Get());

    BuildRootSignature();
    BuildCbvSrvUavDescriptorHeap();
    CreateOffscreenTargets();
    CreateShadowMap();
    BuildShadersAndInputLayout();
    BuildMaterials();
    BuildArena();
    BuildGraveyard();
    BuildSkyDome();
    BuildPlayerAvatar();
    BuildZombies();
    BuildWardens();
    BuildLiches();
    BuildBoss();
    BuildPylons();
    BuildEffectRenderPool();
    BuildFrameResources();
    BuildPSOs();
    CreateGpuTimers();

    LoadBestScore();
    LoadSettings();
    mAudio.Initialize();

    result.wait();

    mGame.SetStaticColliders(mStaticColliders);
    mGame.SetPylonSpots(mPylonSpots);
    mGame.SetDifficultyPreset(mSelectedPreset);
    mCurrentSeed = GenerateRunSeed();
    mGame.SetSeed(mCurrentSeed);
    mGame.ResetRun();
    SyncGameToRenderItems(0.0f);
    UpdateFollowCamera(0.0f);

    return true;
}

void LitShapesApp::OnResize()
{
    D3DApp::OnResize();

    XMMATRIX P = XMMatrixPerspectiveFovLH(
        XMConvertToRadians(55.0f), AspectRatio(), 0.1f, 300.0f);
    XMStoreFloat4x4(&mProj, P);
    mCameraSnap = true;

    if (CbvSrvUavHeap::Get().IsInitialized())
        CreateOffscreenTargets();
}

void LitShapesApp::Update(const GameTimer& gt)
{
    const float dt = std::min(gt.DeltaTime(), 0.05f);

    PollHotkeys();

    float inputX = 0.0f;
    float inputZ = 0.0f;
    OnKeyboardInput(inputX, inputZ);

    const bool shiftDown = d3dUtil::IsKeyDown(VK_SHIFT);
    const bool dashRequested = shiftDown && !mShiftWasDown;
    mShiftWasDown = shiftDown;

    const bool meleeDown = d3dUtil::IsKeyDown('J') ||
                           d3dUtil::IsKeyDown(VK_LBUTTON);
    const bool boltDown = d3dUtil::IsKeyDown('K') ||
                          d3dUtil::IsKeyDown(VK_RBUTTON);
    const bool meleeRequested = meleeDown && !mMeleeWasDown;
    const bool boltRequested = boltDown && !mBoltWasDown;
    mMeleeWasDown = meleeDown;
    mBoltWasDown = boltDown;

    const bool blockHeld = d3dUtil::IsKeyDown('Q') ||
                           d3dUtil::IsKeyDown(VK_MBUTTON);
    const bool ultimateDown = d3dUtil::IsKeyDown('E');
    const bool ultimateRequested = ultimateDown && !mUltimateWasDown;
    mUltimateWasDown = ultimateDown;

    const float aimX = std::sin(mCameraYaw);
    const float aimZ = std::cos(mCameraYaw);

    if (mGame.GetState() == SurvivalGame::RunState::Playing)
    {
        mGame.Advance(dt, inputX, inputZ, dashRequested,
                      meleeRequested, boltRequested, blockHeld,
                      ultimateRequested, aimX, aimZ);
        ProcessGameEvents();
    }

    // The pylon shop needs the cursor; gameplay recaptures it on continue.
    if (mGame.GetState() == SurvivalGame::RunState::Playing)
    {
        const bool shopping =
            mGame.GetPhase() == SurvivalGame::GamePhase::Choosing;
        if (shopping == mLookEnabled)
            SetMouseLookEnabled(!shopping);
    }

    if (mGame.GetState() != SurvivalGame::RunState::Paused)
    {
        mVisualTime += dt;
        mScreenFlash = std::max(0.0f, mScreenFlash - dt);
        mShakeTime = std::max(0.0f, mShakeTime - dt);
        mFovKick *= std::exp(-8.0f * dt);
        mSwingTimer = std::max(0.0f, mSwingTimer - dt);
        mNovaTimer = std::max(0.0f, mNovaTimer - dt);
        for (float& flash : mPylonFlash)
            flash = std::max(0.0f, flash - dt);
    }

    SyncGameToRenderItems(dt);
    UpdateFollowCamera(dt);

    mCurrFrameResourceIndex = (mCurrFrameResourceIndex + 1) % gNumFrameResources;
    mCurrFrameResource = mFrameResources[mCurrFrameResourceIndex].get();

    if (mCurrFrameResource->Fence != 0 && mFence->GetCompletedValue() < mCurrFrameResource->Fence)
    {
        HANDLE eventHandle = CreateEventEx(nullptr, false, false, EVENT_ALL_ACCESS);
        ThrowIfFailed(mFence->SetEventOnCompletion(mCurrFrameResource->Fence, eventHandle));
        WaitForSingleObject(eventHandle, INFINITE);
        CloseHandle(eventHandle);
    }

    // M0-1: this slot's GPU work finished, so its timestamp pair is readable.
    ReadGpuTimings();

    UpdatePerObjectCB(gt);
    UpdateSkullInstanceBuffer();
    UpdateMaterialBuffer();
    UpdateMainPassCB(gt);
}

void LitShapesApp::Draw(const GameTimer& gt)
{
    CbvSrvUavHeap& cbvSrvUavHeap = CbvSrvUavHeap::Get();
    SamplerHeap& samplerHeap = SamplerHeap::Get();

    UpdateImgui(gt);

    auto cmdListAlloc = mCurrFrameResource->CmdListAlloc;

    ThrowIfFailed(cmdListAlloc->Reset());
    ThrowIfFailed(mCommandList->Reset(cmdListAlloc.Get(), mPSOs["opaque"].Get()));

    // GPU timing bracket for this frame slot (M0-1).
    const UINT gpuStampSlot =
        (UINT)mCurrFrameResourceIndex * (UINT)GpuTimestampsPerFrame;
    if (mGpuTimingActive && mGpuQueryHeap != nullptr)
    {
        mCommandList->EndQuery(mGpuQueryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
                               gpuStampSlot);
    }

    // Shadow sampling and post-processing read bindless textures through the
    // sampler heap, so both descriptor heaps must be bound.
    ID3D12DescriptorHeap* descriptorHeaps[] = {
        cbvSrvUavHeap.GetD3dHeap(), samplerHeap.GetD3dHeap() };
    mCommandList->SetDescriptorHeaps(_countof(descriptorHeaps), descriptorHeaps);
    mCommandList->SetGraphicsRootSignature(mRootSignature.Get());

    auto matBuffer = mCurrFrameResource->MaterialBuffer->Resource();
    mCommandList->SetGraphicsRootShaderResourceView(
        GFX_ROOT_ARG_MATERIAL_SRV, matBuffer->GetGPUVirtualAddress());

    auto instanceBuffer = mCurrFrameResource->InstanceBuffer->Resource();
    mCommandList->SetGraphicsRootShaderResourceView(
        GFX_ROOT_ARG_INSTANCEDATA_SRV, instanceBuffer->GetGPUVirtualAddress());

    // Depth-only scene pass first; it leaves the shadow map as an SRV.
    DrawShadowPass();

    mCommandList->RSSetViewports(1, &mScreenViewport);
    mCommandList->RSSetScissorRects(1, &mScissorRect);

    const float clearColor[] = { mClearColor.x, mClearColor.y, mClearColor.z, 1.0f };
    const bool useOffscreen = mOffscreenReady && mSceneColor != nullptr;

    if (useOffscreen)
    {
        TransitionResource(mSceneColor.Get(),
                           D3D12_RESOURCE_STATE_COMMON,
                           D3D12_RESOURCE_STATE_RENDER_TARGET);
        mCommandList->ClearRenderTargetView(
            mRtvHeap.CpuHandle(SwapChainBufferCount), clearColor, 0, nullptr);
        mCommandList->ClearDepthStencilView(DepthStencilView(),
            D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, nullptr);
        mCommandList->OMSetRenderTargets(
            1, &mRtvHeap.CpuHandle(SwapChainBufferCount), true, &DepthStencilView());
    }
    else
    {
        TransitionResource(CurrentBackBuffer(),
                           D3D12_RESOURCE_STATE_PRESENT,
                           D3D12_RESOURCE_STATE_RENDER_TARGET);
        mCommandList->ClearRenderTargetView(CurrentBackBufferView(), clearColor, 0, nullptr);
        mCommandList->ClearDepthStencilView(DepthStencilView(),
            D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, nullptr);
        mCommandList->OMSetRenderTargets(1, &CurrentBackBufferView(), true, &DepthStencilView());
    }

    auto passCB = mCurrFrameResource->PassCB->Resource();
    mCommandList->SetGraphicsRootConstantBufferView(
        GFX_ROOT_ARG_PASS_CBV, passCB->GetGPUVirtualAddress());

    mCommandList->SetPipelineState(mPSOs["fx_sky"].Get());
    DrawRenderItems(mCommandList.Get(), mRitemLayer[(int)RenderLayer::Sky]);

    mCommandList->SetPipelineState(mPSOs["opaque"].Get());
    DrawRenderItems(mCommandList.Get(), mRitemLayer[(int)RenderLayer::Opaque]);

    if (mUseSkinnedPlayer)
    {
        mCommandList->SetPipelineState(mPSOs["skinned"].Get());
        mCommandList->SetGraphicsRootConstantBufferView(
            GFX_ROOT_ARG_BONES_CBV, mPlayerBonesCB.GpuAddress());
        DrawRenderItems(mCommandList.Get(), mRitemLayer[(int)RenderLayer::Skinned]);
    }

    mCommandList->SetPipelineState(mPSOs["opaque_instanced"].Get());
    DrawSkullInstances(mCommandList.Get());

    mCommandList->SetPipelineState(mPSOs["fx_opaque"].Get());
    DrawRenderItems(mCommandList.Get(), mRitemLayer[(int)RenderLayer::FxOpaque]);

    mCommandList->SetPipelineState(mPSOs["fx_additive"].Get());
    DrawRenderItems(mCommandList.Get(), mRitemLayer[(int)RenderLayer::FxAdditive]);

    if (useOffscreen)
    {
        TransitionResource(mSceneColor.Get(),
                           D3D12_RESOURCE_STATE_RENDER_TARGET,
                           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        DrawPostProcessing();

        ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), mCommandList.Get());

        mCommandList->ResourceBarrier(1, &CD3DX12_RESOURCE_BARRIER::Transition(
            CurrentBackBuffer(),
            D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT));

        TransitionResource(mSceneColor.Get(),
                           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                           D3D12_RESOURCE_STATE_COMMON);
        if (mBloomEnabled)
        {
            for (int i = 0; i < BloomLevels; ++i)
            {
                TransitionResource(mBloomTargets[i].Resource.Get(),
                                   D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                   D3D12_RESOURCE_STATE_COMMON);
            }
        }
    }
    else
    {
        ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), mCommandList.Get());

        mCommandList->ResourceBarrier(1, &CD3DX12_RESOURCE_BARRIER::Transition(
            CurrentBackBuffer(),
            D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT));
    }

    if (mShadowsEnabled && mShadowMap != nullptr && mShadowMapSrv != 0)
    {
        TransitionResource(mShadowMap.Get(),
                           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                           D3D12_RESOURCE_STATE_COMMON);
    }

    if (mGpuTimingActive && mGpuQueryHeap != nullptr &&
        mGpuTimingReadback != nullptr)
    {
        mCommandList->EndQuery(mGpuQueryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
                               gpuStampSlot + 1);
        mCommandList->ResolveQueryData(
            mGpuQueryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, gpuStampSlot,
            (UINT)GpuTimestampsPerFrame, mGpuTimingReadback.Get(),
            (UINT64)gpuStampSlot * sizeof(UINT64));
    }

    ThrowIfFailed(mCommandList->Close());

    mLinearAllocator->Commit(mCommandQueue.Get());

    ID3D12CommandList* cmdsLists[] = { mCommandList.Get() };
    mCommandQueue->ExecuteCommandLists(_countof(cmdsLists), cmdsLists);

    DXGI_PRESENT_PARAMETERS presentParams = { 0 };
    ThrowIfFailed(mSwapChain->Present1(0, 0, &presentParams));
    mCurrBackBuffer = (mCurrBackBuffer + 1) % SwapChainBufferCount;

    mCurrFrameResource->Fence = ++mCurrentFence;
    mCommandQueue->Signal(mFence.Get(), mCurrentFence);
}
