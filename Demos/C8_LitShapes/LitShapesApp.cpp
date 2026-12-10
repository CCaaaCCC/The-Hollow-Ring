#include "LitShapesApp.h"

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

const int gNumFrameResources = 3;

constexpr UINT CBV_SRV_UAV_HEAP_CAPACITY = 16384;

namespace
{
    constexpr float Pi = 3.14159265358979323846f;
    constexpr float TwoPi = 6.28318530717958647692f;
    constexpr float PlayerSwingDuration = 0.4f;

    // The only non-deterministic seed source: a fresh run gets a fresh seed.
    uint32_t GenerateRunSeed()
    {
        std::random_device rd;
        return ((uint32_t)rd() << 16) ^ (uint32_t)rd() ^ (uint32_t)GetTickCount();
    }

    float Clampf(float value, float low, float high)
    {
        return value < low ? low : (value > high ? high : value);
    }

    float SmoothStep01(float value)
    {
        value = Clampf(value, 0.0f, 1.0f);
        return value * value * (3.0f - 2.0f * value);
    }

    // The Blender converter merges colour groups in an unspecified order, so
    // glowing parts are detected by look (bright, low roughness), not index.
    bool IsGlowPart(const TxtModelPart& part)
    {
        // Saturated, very low roughness groups are the authored glow bits
        // (warden runes, lich eye/orb runes, boss core). Luminance alone would
        // miss the crimson boss core and wrongly light up the brass crown.
        const float maxChannel = std::max({ part.DiffuseAlbedo.x,
                                            part.DiffuseAlbedo.y,
                                            part.DiffuseAlbedo.z });
        const float minChannel = std::min({ part.DiffuseAlbedo.x,
                                            part.DiffuseAlbedo.y,
                                            part.DiffuseAlbedo.z });
        const float saturation = maxChannel > 0.0f
            ? (maxChannel - minChannel) / maxChannel
            : 0.0f;
        return part.Roughness <= 0.32f && maxChannel >= 0.55f &&
               saturation >= 0.50f;
    }

    int DetailSurfaceForPart(const TxtModelPart& part, const std::string& setName)
    {
        const float lum = 0.2126f * part.DiffuseAlbedo.x +
                          0.7152f * part.DiffuseAlbedo.y +
                          0.0722f * part.DiffuseAlbedo.z;

        if (setName == "warden")
            return part.Roughness >= 0.85f ? 16 : 14; // cloth / metal

        if (setName == "lich")
        {
            if (part.Roughness >= 0.85f)
                return lum >= 0.12f ? 13 : 16; // staff wood / robe cloth
            return lum >= 0.45f ? 15 : 13;     // bone face / staff
        }

        // Boss: bone body, cloth rags, brass crown.
        if (part.Roughness >= 0.90f && lum < 0.12f)
            return 16; // cloth
        if (part.Roughness < 0.45f && lum >= 0.45f)
            return 14; // crown
        return 15;     // bone / boneDark
    }

    // ImGui's Win32 backend reports a DPI-virtualized client rect while the
    // swap chain is presented at the physical resolution. Use the display mode
    // vs. logical screen size ratio so HUD layout can compensate for the scale.
    float UiLayoutScale()
    {
        DEVMODEW displayMode = {};
        displayMode.dmSize = sizeof(DEVMODEW);
        const int logicalWidth = GetSystemMetrics(SM_CXSCREEN);
        if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &displayMode) &&
            displayMode.dmPelsWidth > 0 && logicalWidth > 0)
        {
            return (float)logicalWidth / (float)displayMode.dmPelsWidth;
        }
        return 1.0f;
    }

    void StoreWorld(RenderItem* item, FXMMATRIX world)
    {
        // RenderItem stores row-major world matrices; UpdatePerObjectCB does the
        // single transpose when writing the GPU cbuffer.
        XMStoreFloat4x4(&item->World, world);
    }

    const char* RunStateName(SurvivalGame::RunState state)
    {
        switch (state)
        {
        case SurvivalGame::RunState::Ready: return "Ready";
        case SurvivalGame::RunState::Playing: return "Playing";
        case SurvivalGame::RunState::Paused: return "Paused";
        case SurvivalGame::RunState::GameOver: return "GameOver";
        case SurvivalGame::RunState::Victory: return "Victory";
        }
        return "Unknown";
    }

    const char* EnemyPhaseName(SurvivalGame::EnemyPhase phase)
    {
        switch (phase)
        {
        case SurvivalGame::EnemyPhase::Spawning: return "Spawning";
        case SurvivalGame::EnemyPhase::Reposition: return "Reposition";
        case SurvivalGame::EnemyPhase::Windup: return "Windup";
        case SurvivalGame::EnemyPhase::Recover: return "Recover";
        }
        return "Unknown";
    }

    const char* ZombiePhaseName(SurvivalGame::ZombiePhase phase)
    {
        switch (phase)
        {
        case SurvivalGame::ZombiePhase::Spawning: return "Rising";
        case SurvivalGame::ZombiePhase::Chase: return "Chase";
        case SurvivalGame::ZombiePhase::Recover: return "Stagger";
        }
        return "Unknown";
    }

    const char* WardenPhaseName(SurvivalGame::WardenPhase phase)
    {
        switch (phase)
        {
        case SurvivalGame::WardenPhase::Spawning: return "Spawning";
        case SurvivalGame::WardenPhase::Stalk: return "Stalk";
        case SurvivalGame::WardenPhase::Windup: return "Windup";
        case SurvivalGame::WardenPhase::Charge: return "Charge";
        case SurvivalGame::WardenPhase::Recover: return "Recover";
        }
        return "Unknown";
    }

    const char* PresetBlurb(SurvivalGame::DifficultyPreset preset)
    {
        switch (preset)
        {
        case SurvivalGame::DifficultyPreset::Relaxed:
            return "Fewer skulls, slower fire, the risen are few and late.";
        case SurvivalGame::DifficultyPreset::Nightmare:
            return "Tiers arrive sooner, aim is sharper, more risen hunger.";
        default:
            return "The intended ritual. Survive as long as you can.";
        }
    }
}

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
        {
            SurvivalGame game;
            game.SetStaticColliders({});
            game.SetPylonSpots({ { 0.0f, 3.0f } });
            game.SetDifficultyPreset(SurvivalGame::DifficultyPreset::Relaxed);
            game.SetSeed(8181u);
            game.ResetRun();
            game.StartRun();

            for (int i = 0; i < 900; ++i)
            {
                game.Advance(dt, 0.0f, 0.0f, false, true, false,
                             false, false, 0.0f, 1.0f);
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
                // Let the boss finish its 0.9 s rise before testing phases.
                for (int i = 0; i < 130; ++i)
                {
                    game.Advance(dt, 0.0f, 0.0f, false, false, false,
                                 false, false, 0.0f, 1.0f);
                }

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

        return (shopOk ? 0 : 1) | (bossOk ? 0 : 2);
    }

    int RunSelfTest(const std::string& cmdLine)
    {
        const uint32_t seed = (uint32_t)std::strtoul(
            CmdValue(cmdLine, "--seed", "20261209").c_str(), nullptr, 10);
        const float seconds = (float)std::atof(
            CmdValue(cmdLine, "--seconds", "180").c_str());
        const int preset = std::atoi(CmdValue(cmdLine, "--preset", "1").c_str());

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
        const bool elite = RunEliteTest();
        const int shopBoss = RunShopBossTest();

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
        out << "  M5TEST " << (elite ? "PASS" : "FAIL") << "\n";
        out << "  M6M7TEST " << (shopBoss == 0 ? "PASS" : "FAIL")
            << " shop=" << ((shopBoss & 1) ? "FAIL" : "PASS")
            << " boss=" << ((shopBoss & 2) ? "FAIL" : "PASS") << "\n";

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

        return (deterministic && blockParry && elite && shopBoss == 0) ? 0 : 2;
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

void LitShapesApp::CreateRtvAndDsvDescriptorHeaps()
{
    // Swap-chain buffers, the HDR scene target and the bloom mip chain.
    mRtvHeap.Init(md3dDevice.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
                  SwapChainBufferCount + 1 + BloomLevels);
    // Depth buffer plus the shadow map (M3).
    mDsvHeap.Init(md3dDevice.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 2);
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

void LitShapesApp::CreateOffscreenTargets()
{
    CbvSrvUavHeap& heap = CbvSrvUavHeap::Get();

    for (int i = 0; i < BloomLevels; ++i)
    {
        if (mBloomSrvs[i] != 0)
        {
            heap.ReleaseIndex(mBloomSrvs[i]);
            mBloomSrvs[i] = 0;
        }
        mBloomTargets[i].Resource.Reset();
    }

    if (mSceneColorSrv != 0)
    {
        heap.ReleaseIndex(mSceneColorSrv);
        mSceneColorSrv = 0;
    }
    mSceneColor.Reset();
    mOffscreenReady = false;

    D3D12_CLEAR_VALUE clearValue = {};
    clearValue.Format = SceneColorFormat;
    clearValue.Color[0] = 0.05f;
    clearValue.Color[1] = 0.06f;
    clearValue.Color[2] = 0.08f;
    clearValue.Color[3] = 1.0f;

    auto createTarget = [&](UINT width, UINT height, DXGI_FORMAT format,
                            UINT rtvIndex, uint32_t& srvIndex,
                            ComPtr<ID3D12Resource>& resource)
    {
        D3D12_RESOURCE_DESC desc = CD3DX12_RESOURCE_DESC::Tex2D(
            format, width, height, 1, 1, 1, 0,
            D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        ThrowIfFailed(md3dDevice->CreateCommittedResource(
            &CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT),
            D3D12_HEAP_FLAG_NONE,
            &desc,
            D3D12_RESOURCE_STATE_COMMON,
            &clearValue,
            IID_PPV_ARGS(&resource)));

        srvIndex = heap.NextFreeIndex();
        CreateSrv2d(md3dDevice.Get(), resource.Get(), format, 1, heap.CpuHandle(srvIndex));
        CreateRtv2d(md3dDevice.Get(), resource.Get(), format, 0, mRtvHeap.CpuHandle(rtvIndex));
    };

    createTarget((UINT)mClientWidth, (UINT)mClientHeight, SceneColorFormat,
                 SwapChainBufferCount, mSceneColorSrv, mSceneColor);

    UINT bloomWidth = (UINT)std::max(1, mClientWidth / 2);
    UINT bloomHeight = (UINT)std::max(1, mClientHeight / 2);
    for (int i = 0; i < BloomLevels; ++i)
    {
        BloomTarget& target = mBloomTargets[i];
        target.Width = bloomWidth;
        target.Height = bloomHeight;
        createTarget(bloomWidth, bloomHeight, SceneColorFormat,
                     SwapChainBufferCount + 1 + (UINT)i, mBloomSrvs[i], target.Resource);
        bloomWidth = (UINT)std::max(1, (int)bloomWidth / 2);
        bloomHeight = (UINT)std::max(1, (int)bloomHeight / 2);
    }

    mOffscreenReady = true;
}

void LitShapesApp::TransitionResource(ID3D12Resource* resource,
                                      D3D12_RESOURCE_STATES before,
                                      D3D12_RESOURCE_STATES after)
{
    if (resource == nullptr || before == after)
        return;
    mCommandList->ResourceBarrier(1, &CD3DX12_RESOURCE_BARRIER::Transition(
        resource, before, after));
}

void LitShapesApp::CreateShadowMap()
{
    CbvSrvUavHeap& heap = CbvSrvUavHeap::Get();

    if (mShadowMapSrv != 0)
    {
        heap.ReleaseIndex(mShadowMapSrv);
        mShadowMapSrv = 0;
    }
    mShadowMap.Reset();

    D3D12_RESOURCE_DESC desc = CD3DX12_RESOURCE_DESC::Tex2D(
        DXGI_FORMAT_R32_TYPELESS, ShadowMapSize, ShadowMapSize, 1, 1, 1, 0,
        D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);

    D3D12_CLEAR_VALUE clearValue = {};
    clearValue.Format = DXGI_FORMAT_D32_FLOAT;
    clearValue.DepthStencil.Depth = 1.0f;
    clearValue.DepthStencil.Stencil = 0;

    ThrowIfFailed(md3dDevice->CreateCommittedResource(
        &CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT),
        D3D12_HEAP_FLAG_NONE,
        &desc,
        D3D12_RESOURCE_STATE_COMMON,
        &clearValue,
        IID_PPV_ARGS(&mShadowMap)));

    D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
    dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
    dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    dsvDesc.Texture2D.MipSlice = 0;
    md3dDevice->CreateDepthStencilView(
        mShadowMap.Get(), &dsvDesc, mDsvHeap.CpuHandle(1));

    mShadowMapSrv = heap.NextFreeIndex();
    CreateSrv2d(md3dDevice.Get(), mShadowMap.Get(), DXGI_FORMAT_R32_FLOAT, 1,
                heap.CpuHandle(mShadowMapSrv));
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

void LitShapesApp::DrawShadowPass()
{
    if (!mShadowsEnabled || mShadowMap == nullptr || mShadowMapSrv == 0)
        return;

    TransitionResource(mShadowMap.Get(),
                       D3D12_RESOURCE_STATE_COMMON,
                       D3D12_RESOURCE_STATE_DEPTH_WRITE);

    D3D12_VIEWPORT viewport = {
        0.0f, 0.0f, (float)ShadowMapSize, (float)ShadowMapSize, 0.0f, 1.0f };
    D3D12_RECT scissor = { 0, 0, (LONG)ShadowMapSize, (LONG)ShadowMapSize };
    mCommandList->RSSetViewports(1, &viewport);
    mCommandList->RSSetScissorRects(1, &scissor);

    CD3DX12_CPU_DESCRIPTOR_HANDLE shadowDsv = mDsvHeap.CpuHandle(1);
    mCommandList->ClearDepthStencilView(
        shadowDsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    mCommandList->OMSetRenderTargets(0, nullptr, false, &shadowDsv);

    auto passCB = mCurrFrameResource->PassCB->Resource();
    const UINT passStride = d3dUtil::CalcConstantBufferByteSize(sizeof(PerPassCB));
    mCommandList->SetGraphicsRootConstantBufferView(
        GFX_ROOT_ARG_PASS_CBV, passCB->GetGPUVirtualAddress() + passStride);

    mCommandList->SetPipelineState(mPSOs["shadow_opaque"].Get());
    DrawRenderItems(mCommandList.Get(), mRitemLayer[(int)RenderLayer::Opaque]);

    if (mUseSkinnedPlayer)
    {
        mCommandList->SetPipelineState(mPSOs["shadow_skinned"].Get());
        mCommandList->SetGraphicsRootConstantBufferView(
            GFX_ROOT_ARG_BONES_CBV, mPlayerBonesCB.GpuAddress());
        DrawRenderItems(mCommandList.Get(), mRitemLayer[(int)RenderLayer::Skinned]);
    }

    // Semi-transparent skulls still cast (they are opaque in the depth pass).
    mCommandList->SetPipelineState(mPSOs["shadow_instanced"].Get());
    DrawSkullInstances(mCommandList.Get());

    TransitionResource(mShadowMap.Get(),
                       D3D12_RESOURCE_STATE_DEPTH_WRITE,
                       D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

void LitShapesApp::DrawPostProcessing()
{
    auto bindPostCB = [&](uint32_t index0, uint32_t index1, const XMFLOAT4& params)
    {
        PerObjectCB constants = {};
        constants.gWorld = MathHelper::Identity4x4();
        constants.gTexTransform = MathHelper::Identity4x4();
        constants.gMaterialIndex = 0;
        constants.gMiscUint4 = XMUINT4(index0, index1, 0, 0);
        constants.gMiscFloat4 = params;
        auto handle = mLinearAllocator->AllocateConstant(constants);
        mCommandList->SetGraphicsRootConstantBufferView(
            GFX_ROOT_ARG_OBJECT_CBV, handle.GpuAddress());
    };

    auto drawFullscreen = [&]()
    {
        mCommandList->IASetVertexBuffers(0, 0, nullptr);
        mCommandList->IASetIndexBuffer(nullptr);
        mCommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        mCommandList->DrawInstanced(3, 1, 0, 0);
    };

    if (mBloomEnabled)
    {
        for (int i = 0; i < BloomLevels; ++i)
        {
            BloomTarget& target = mBloomTargets[i];
            TransitionResource(target.Resource.Get(),
                               D3D12_RESOURCE_STATE_COMMON,
                               D3D12_RESOURCE_STATE_RENDER_TARGET);

            D3D12_VIEWPORT viewport = {
                0.0f, 0.0f, (float)target.Width, (float)target.Height, 0.0f, 1.0f };
            D3D12_RECT scissor = { 0, 0, (LONG)target.Width, (LONG)target.Height };
            mCommandList->RSSetViewports(1, &viewport);
            mCommandList->RSSetScissorRects(1, &scissor);
            mCommandList->OMSetRenderTargets(
                1, &mRtvHeap.CpuHandle(SwapChainBufferCount + 1 + (UINT)i),
                false, nullptr);

            if (i == 0)
            {
                mCommandList->SetPipelineState(mPSOs["pp_prefilter"].Get());
                bindPostCB(mSceneColorSrv, 0,
                           XMFLOAT4(mBloomThreshold, 0.0f,
                                    (float)mClientWidth > 0.0f ? 1.0f / (float)mClientWidth : 0.0f,
                                    (float)mClientHeight > 0.0f ? 1.0f / (float)mClientHeight : 0.0f));
            }
            else
            {
                const BloomTarget& source = mBloomTargets[i - 1];
                mCommandList->SetPipelineState(mPSOs["pp_downsample"].Get());
                bindPostCB(mBloomSrvs[i - 1], 0,
                           XMFLOAT4(1.0f / (float)source.Width, 1.0f / (float)source.Height,
                                    0.0f, 0.0f));
            }

            drawFullscreen();

            TransitionResource(target.Resource.Get(),
                               D3D12_RESOURCE_STATE_RENDER_TARGET,
                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }

        // Additively upsample the coarse mips back into the finer ones.
        for (int i = BloomLevels - 1; i >= 1; --i)
        {
            BloomTarget& destination = mBloomTargets[i - 1];
            const BloomTarget& source = mBloomTargets[i];

            TransitionResource(destination.Resource.Get(),
                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                               D3D12_RESOURCE_STATE_RENDER_TARGET);

            D3D12_VIEWPORT viewport = {
                0.0f, 0.0f, (float)destination.Width, (float)destination.Height, 0.0f, 1.0f };
            D3D12_RECT scissor = { 0, 0, (LONG)destination.Width, (LONG)destination.Height };
            mCommandList->RSSetViewports(1, &viewport);
            mCommandList->RSSetScissorRects(1, &scissor);
            mCommandList->OMSetRenderTargets(
                1, &mRtvHeap.CpuHandle(SwapChainBufferCount + (UINT)i),
                false, nullptr);

            mCommandList->SetPipelineState(mPSOs["pp_upsample"].Get());
            bindPostCB(mBloomSrvs[i], 0,
                       XMFLOAT4(1.0f / (float)source.Width, 1.0f / (float)source.Height,
                                1.0f, 0.0f));
            drawFullscreen();

            TransitionResource(destination.Resource.Get(),
                               D3D12_RESOURCE_STATE_RENDER_TARGET,
                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
    }

    // Composite to the swap-chain back buffer (tonemap + gamma).
    mCommandList->RSSetViewports(1, &mScreenViewport);
    mCommandList->RSSetScissorRects(1, &mScissorRect);
    TransitionResource(CurrentBackBuffer(),
                       D3D12_RESOURCE_STATE_PRESENT,
                       D3D12_RESOURCE_STATE_RENDER_TARGET);
    mCommandList->OMSetRenderTargets(1, &CurrentBackBufferView(), false, nullptr);

    const float nightLift = 1.0f + 0.25f * (1.0f - mDaylight);
    const uint32_t bloomIndex = mBloomEnabled ? mBloomSrvs[0] : mSceneColorSrv;
    mCommandList->SetPipelineState(mPSOs["pp_composite"].Get());
    bindPostCB(mSceneColorSrv, bloomIndex,
               XMFLOAT4(mBloomEnabled ? mBloomIntensity : 0.0f,
                        mExposure * nightLift,
                        (mDebugShadowMap && mShadowsEnabled) ? 1.0f : 0.0f, 0.0f));
    drawFullscreen();
}

void LitShapesApp::OnKeyboardInput(float& inputX, float& inputZ)
{
    inputX = 0.0f;
    inputZ = 0.0f;

    if (mGame.GetState() != SurvivalGame::RunState::Playing)
        return;
    if (ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureKeyboard)
        return;

    float forward = 0.0f;
    float right = 0.0f;
    if (d3dUtil::IsKeyDown('W') || d3dUtil::IsKeyDown(VK_UP))
        forward += 1.0f;
    if (d3dUtil::IsKeyDown('S') || d3dUtil::IsKeyDown(VK_DOWN))
        forward -= 1.0f;
    if (d3dUtil::IsKeyDown('D') || d3dUtil::IsKeyDown(VK_RIGHT))
        right += 1.0f;
    if (d3dUtil::IsKeyDown('A') || d3dUtil::IsKeyDown(VK_LEFT))
        right -= 1.0f;

    const float camForwardX = std::sin(mCameraYaw);
    const float camForwardZ = std::cos(mCameraYaw);
    const float camRightX = std::cos(mCameraYaw);
    const float camRightZ = -std::sin(mCameraYaw);

    inputX = camForwardX * forward + camRightX * right;
    inputZ = camForwardZ * forward + camRightZ * right;

    const float length = std::sqrt(inputX * inputX + inputZ * inputZ);
    if (length > 1.0f)
    {
        inputX /= length;
        inputZ /= length;
    }
}

void LitShapesApp::UpdateFollowCamera(float dt)
{
    const SurvivalGame::Player player = mGame.GetPlayerRender();

    XMVECTOR target = XMVectorSet(player.X, 1.2f, player.Z, 1.0f);
    const float cosPitch = std::cos(mCameraPitch);
    const float sinPitch = std::sin(mCameraPitch);

    XMVECTOR forward = XMVectorSet(std::sin(mCameraYaw), 0.0f, std::cos(mCameraYaw), 0.0f);
    XMVECTOR desired = XMVectorAdd(
        target,
        XMVectorAdd(
            XMVectorScale(forward, -mCameraDistance * cosPitch),
            XMVectorSet(0.0f, mCameraDistance * sinPitch, 0.0f, 0.0f)));

    XMFLOAT3 desiredPos = {};
    XMStoreFloat3(&desiredPos, desired);
    desiredPos.y = std::max(desiredPos.y, 0.55f);

    XMVECTOR eye = XMLoadFloat3(&desiredPos);
    if (mCameraSnap)
    {
        XMStoreFloat3(&mEyePos, eye);
        mCameraSnap = false;
    }
    else
    {
        const float blend = 1.0f - std::exp(-9.0f * dt);
        XMVECTOR currentEye = XMLoadFloat3(&mEyePos);
        XMStoreFloat3(&mEyePos, XMVectorLerp(currentEye, eye, blend));
    }

    eye = XMLoadFloat3(&mEyePos);

    // Impact shake: a short decaying jolt on the eye and the look target. The
    // smoothed camera position itself is untouched.
    if (mShakeTime > 0.0f && mShakeDuration > 0.0f)
    {
        const float falloff = mShakeTime / mShakeDuration;
        const float k = mShakeStrength * falloff * falloff;
        const XMVECTOR offset = XMVectorSet(
            std::sin(mVisualTime * 61.7f) * k,
            std::sin(mVisualTime * 53.3f + 1.3f) * k * 0.8f,
            std::sin(mVisualTime * 47.9f + 2.1f) * k,
            0.0f);
        eye = XMVectorAdd(eye, offset);
        target = XMVectorAdd(target, XMVectorScale(offset, 0.65f));
    }

    XMMATRIX view = XMMatrixLookAtLH(
        eye, target, XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
    XMStoreFloat4x4(&mView, view);

    // Dash kick widens the lens briefly; the projection is cheap to rebuild.
    const float fov = mBaseFovDegrees + mFovKick;
    XMMATRIX proj = XMMatrixPerspectiveFovLH(
        XMConvertToRadians(fov), AspectRatio(), 0.1f, 300.0f);
    XMStoreFloat4x4(&mProj, proj);
}

void LitShapesApp::AddCameraShake(float duration, float strength)
{
    // Overlapping shakes keep whichever hit harder.
    if (mShakeTime <= 0.0f || strength >= mShakeStrength)
    {
        mShakeDuration = std::max(duration, 0.001f);
        mShakeStrength = strength;
    }
    mShakeTime = std::max(mShakeTime, duration);
}

void LitShapesApp::UpdatePerObjectCB(const GameTimer& gt)
{
    (void)gt;

    for (auto& ri : mAllRitems)
    {
        if (!ri->Visible)
            continue;

        PerObjectCB constants = {};
        XMStoreFloat4x4(&constants.gWorld, XMMatrixTranspose(XMLoadFloat4x4(&ri->World)));
        XMStoreFloat4x4(&constants.gTexTransform, XMMatrixTranspose(XMLoadFloat4x4(&ri->TexTransform)));
        constants.gMaterialIndex = (uint32_t)ri->Mat->MatIndex;
        constants.gCubeMapIndex = 0;
        constants.gMiscUint4 = XMUINT4(ri->FxType, mProceduralMaterials ? 1u : 0u, 0, 0);
        constants.gMiscFloat4 = ri->FxParams;

        ri->MemHandleToObjectCB = mLinearAllocator->AllocateConstant(constants);
    }
}

void LitShapesApp::UpdateSkullInstanceBuffer()
{
    if (mSkullInstances.empty())
        return;

    const UINT count = (UINT)std::min<size_t>(mSkullInstances.size(), MaxSkullInstances);
    mCurrFrameResource->InstanceBuffer->CopyData(mSkullInstances.data(), count);
}

void LitShapesApp::UpdateMaterialBuffer()
{
    auto currMaterialBuffer = mCurrFrameResource->MaterialBuffer.get();
    for (auto& entry : mMaterials)
    {
        Material* mat = entry.second.get();
        if (mat->NumFramesDirty <= 0)
            continue;

        MaterialData matData = {};
        matData.DiffuseAlbedo = mat->DiffuseAlbedo;
        matData.FresnelR0 = mat->FresnelR0;
        matData.Roughness = mat->Roughness;
        matData.DisplacementScale = mat->DisplacementScale;
        matData.DiffuseMapIndex = 0;
        matData.NormalMapIndex = 0;
        matData.GlossHeightAoMapIndex = 0;
        XMStoreFloat4x4(&matData.MatTransform, XMMatrixTranspose(XMLoadFloat4x4(&mat->MatTransform)));
        matData.TransparencyWeight = mat->TransparencyWeight;
        matData.IndexOfRefraction = mat->IndexOfRefraction;

        currMaterialBuffer->CopyData(mat->MatIndex, matData);
        mat->NumFramesDirty--;
    }
}

void LitShapesApp::UpdateMainPassCB(const GameTimer& gt)
{
    ZeroMemory(&mMainPassCB, sizeof(mMainPassCB));

    XMMATRIX view = XMLoadFloat4x4(&mView);
    XMMATRIX proj = XMLoadFloat4x4(&mProj);
    XMMATRIX viewProj = XMMatrixMultiply(view, proj);
    XMMATRIX invView = XMMatrixInverse(&XMMatrixDeterminant(view), view);
    XMMATRIX invProj = XMMatrixInverse(&XMMatrixDeterminant(proj), proj);
    XMMATRIX invViewProj = XMMatrixInverse(&XMMatrixDeterminant(viewProj), viewProj);

    XMStoreFloat4x4(&mMainPassCB.gView, XMMatrixTranspose(view));
    XMStoreFloat4x4(&mMainPassCB.gInvView, XMMatrixTranspose(invView));
    XMStoreFloat4x4(&mMainPassCB.gProj, XMMatrixTranspose(proj));
    XMStoreFloat4x4(&mMainPassCB.gInvProj, XMMatrixTranspose(invProj));
    XMStoreFloat4x4(&mMainPassCB.gViewProj, XMMatrixTranspose(viewProj));
    XMStoreFloat4x4(&mMainPassCB.gInvViewProj, XMMatrixTranspose(invViewProj));

    mMainPassCB.gEyePosW = mEyePos;
    mMainPassCB.gRenderTargetSize = XMFLOAT2((float)mClientWidth, (float)mClientHeight);
    mMainPassCB.gInvRenderTargetSize = XMFLOAT2(1.0f / mClientWidth, 1.0f / mClientHeight);
    mMainPassCB.gNearZ = 0.1f;
    mMainPassCB.gFarZ = 300.0f;
    mMainPassCB.gTotalTime = mVisualTime;
    mMainPassCB.gDeltaTime = gt.DeltaTime();

    const float daylight = mDaylight;
    const float dusk = std::exp(-std::pow((daylight - 0.5f) / 0.22f, 2.0f));

    XMVECTOR ambient = XMVectorLerp(XMVectorSet(0.100f, 0.115f, 0.160f, 1.0f),
                                    XMVectorSet(0.660f, 0.700f, 0.780f, 1.0f), daylight);
    XMStoreFloat4(&mMainPassCB.gAmbientLight, ambient);

    // Daylight comes from the sun; at night the mirrored moon takes over so the
    // directional light keeps coming from above the horizon.
    XMVECTOR toSun = XMVector3Normalize(XMLoadFloat3(&mToSun));
    XMVECTOR toMoon = XMVectorSetY(toSun, -XMVectorGetY(toSun));
    XMVECTOR toLight = XMVector3Normalize(XMVectorLerp(toMoon, toSun, daylight));
    XMStoreFloat3(&mMainPassCB.gLights[0].Direction, XMVectorNegate(toLight));

    XMVECTOR lightStrength = XMVectorLerp(XMVectorSet(0.55f, 0.60f, 0.78f, 0.0f),
                                          XMVectorSet(1.65f, 1.55f, 1.35f, 0.0f), daylight);
    lightStrength = XMVectorLerp(lightStrength, XMVectorSet(1.40f, 0.72f, 0.40f, 0.0f), dusk * 0.5f);
    XMStoreFloat3(&mMainPassCB.gLights[0].Strength, lightStrength);
    mMainPassCB.gNumDirLights = 1;

    int pointLightIndex = 1;
    auto addPointLight = [&](const XMFLOAT3& position, const XMFLOAT3& strength,
                             float falloffStart, float falloffEnd)
    {
        if (pointLightIndex >= MaxLights)
            return;

        Light& light = mMainPassCB.gLights[pointLightIndex++];
        light.Position = position;
        light.Strength = strength;
        light.FalloffStart = falloffStart;
        light.FalloffEnd = falloffEnd;
    };

    const SurvivalGame::Player& player = mGame.GetPlayer();
    addPointLight(mGhostLanternPos,
                  XMFLOAT3(0.55f, 0.95f, 1.15f), 0.5f, 8.0f);

    int chargeLights = 0;
    for (int i = 0; i < mGame.GetActiveEnemyCount() && chargeLights < 2; ++i)
    {
        const SurvivalGame::Enemy& enemy = mGame.GetEnemy(i);
        if (!enemy.Active || enemy.Phase != SurvivalGame::EnemyPhase::Windup)
            continue;

        const float strength = 0.35f + 1.0f * enemy.ChargeProgress;
        addPointLight(XMFLOAT3(enemy.X, 1.3f, enemy.Z),
                      XMFLOAT3(1.1f * strength, 0.38f * strength, 0.08f * strength),
                      1.0f, 9.0f);
        ++chargeLights;
    }

    struct NearbyLight
    {
        float DistanceSq;
        int Slot;
    };
    NearbyLight nearby[SurvivalGame::MaxFireballs];
    int nearbyCount = 0;
    for (int i = 0; i < SurvivalGame::MaxFireballs; ++i)
    {
        const SurvivalGame::Fireball& fireball = mGame.GetFireball(i);
        if (!fireball.Active)
            continue;

        const float dx = fireball.X - player.X;
        const float dz = fireball.Z - player.Z;
        nearby[nearbyCount++] = { dx * dx + dz * dz, i };
    }

    std::sort(nearby, nearby + nearbyCount, [](const NearbyLight& a, const NearbyLight& b)
    {
        return a.DistanceSq < b.DistanceSq;
    });

    const int fireballLightCount = std::min(nearbyCount, 4);
    for (int i = 0; i < fireballLightCount; ++i)
    {
        const SurvivalGame::Fireball& fireball = mGame.GetFireball(nearby[i].Slot);
        addPointLight(XMFLOAT3(fireball.X, 1.1f, fireball.Z),
                      XMFLOAT3(0.9f, 0.32f, 0.07f), 0.75f, 5.0f);
    }

    mMainPassCB.gNumPointLights = pointLightIndex - 1;
    mMainPassCB.gNumSpotLights = 0;

    XMVECTOR fog = XMVectorLerp(XMVectorSet(0.012f, 0.016f, 0.030f, 1.0f),
                                XMVectorSet(0.520f, 0.580f, 0.680f, 1.0f), daylight);
    fog = XMVectorLerp(fog, XMVectorSet(0.550f, 0.300f, 0.180f, 1.0f), dusk * 0.6f);

    // Every destroyed ritual pylon drags the fog one step toward a pale dawn.
    const int pylonTotal = mGame.GetPylonCount();
    const float purify = pylonTotal > 0
        ? Clampf((float)mGame.GetDestroyedPylonCount() / (float)pylonTotal, 0.0f, 1.0f)
        : 0.0f;
    fog = XMVectorLerp(fog, XMVectorSet(0.66f, 0.68f, 0.74f, 1.0f), 0.32f * purify);

    XMStoreFloat4(&mMainPassCB.gFogColor, fog);
    mMainPassCB.gFogStart = 18.0f + 12.0f * daylight + 5.0f * purify;
    mMainPassCB.gFogRange = 50.0f + 60.0f * daylight + 18.0f * purify;
    mMainPassCB.gFogEnabled = 1;

    // The clear colour doubles as the far fog colour so the sky dome and the
    // horizon never show a seam.
    mClearColor = mMainPassCB.gFogColor;

    mMainPassCB.gNormalMapsEnabled = 0;
    mMainPassCB.gReflectionsEnabled = 0;
    mMainPassCB.gSsaoEnabled = 0;

    // The shadow map follows the player: an orthographic light frustum covers
    // the nearby graveyard with ~4 cm per texel at 2048.
    XMVECTOR shadowToLight = XMVector3Normalize(XMLoadFloat3(&mMainPassCB.gLights[0].Direction));
    shadowToLight = XMVectorNegate(shadowToLight);
    const SurvivalGame::Player shadowPlayer = mGame.GetPlayerRender();
    XMVECTOR shadowCenter = XMVectorSet(shadowPlayer.X, 0.0f, shadowPlayer.Z, 1.0f);
    XMVECTOR shadowUp = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    if (std::fabs(XMVectorGetY(shadowToLight)) > 0.98f)
        shadowUp = XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f);

    constexpr float shadowExtent = 40.0f;
    XMVECTOR shadowEye = XMVectorAdd(shadowCenter, XMVectorScale(shadowToLight, 70.0f));
    XMMATRIX lightView = XMMatrixLookAtLH(shadowEye, shadowCenter, shadowUp);

    // Snap the frustum centre to the texel grid to suppress edge shimmering.
    const float texelWorld = (2.0f * shadowExtent) / (float)ShadowMapSize;
    XMVECTOR centerLS = XMVector3TransformCoord(shadowCenter, lightView);
    centerLS = XMVectorSet(
        std::round(XMVectorGetX(centerLS) / texelWorld) * texelWorld,
        std::round(XMVectorGetY(centerLS) / texelWorld) * texelWorld,
        XMVectorGetZ(centerLS), 1.0f);
    shadowCenter = XMVector3TransformCoord(
        centerLS, XMMatrixInverse(nullptr, lightView));
    shadowEye = XMVectorAdd(shadowCenter, XMVectorScale(shadowToLight, 70.0f));
    lightView = XMMatrixLookAtLH(shadowEye, shadowCenter, shadowUp);

    XMMATRIX lightProj = XMMatrixOrthographicLH(
        2.0f * shadowExtent, 2.0f * shadowExtent, 1.0f, 160.0f);
    XMMATRIX lightViewProj = XMMatrixMultiply(lightView, lightProj);

    // NDC [-1,1] -> texture UV [0,1] with the usual Y flip. The shadow depth
    // pass keeps the raw clip transform; only the receiver matrix gets this.
    const XMMATRIX shadowScaleBias = XMMatrixSet(
        0.5f, 0.0f, 0.0f, 0.0f,
        0.0f, -0.5f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.5f, 0.5f, 0.0f, 1.0f);
    XMMATRIX shadowTransform = XMMatrixMultiply(lightViewProj, shadowScaleBias);

    XMStoreFloat4x4(&mMainPassCB.gShadowTransform, XMMatrixTranspose(shadowTransform));
    mMainPassCB.gSunShadowMapIndex = mShadowMapSrv;
    mMainPassCB.gShadowsEnabled = (mShadowsEnabled && mShadowMapSrv != 0) ? 1u : 0u;

    mCurrFrameResource->PassCB->CopyData(0, mMainPassCB);

    PerPassCB shadowPass = mMainPassCB;
    XMStoreFloat4x4(&shadowPass.gViewProj, XMMatrixTranspose(lightViewProj));
    mCurrFrameResource->PassCB->CopyData(1, shadowPass);
}

void LitShapesApp::BuildCbvSrvUavDescriptorHeap()
{
    CbvSrvUavHeap& cbvSrvUavHeap = CbvSrvUavHeap::Get();
    cbvSrvUavHeap.Init(md3dDevice.Get(), CBV_SRV_UAV_HEAP_CAPACITY);

    InitImgui(cbvSrvUavHeap);
}

void LitShapesApp::BuildRootSignature()
{
    CD3DX12_ROOT_PARAMETER gfxRootParameters[GFX_ROOT_ARG_COUNT];
    gfxRootParameters[GFX_ROOT_ARG_OBJECT_CBV].InitAsConstantBufferView(0);
    gfxRootParameters[GFX_ROOT_ARG_PASS_CBV].InitAsConstantBufferView(1);
    gfxRootParameters[GFX_ROOT_ARG_MATERIAL_SRV].InitAsShaderResourceView(0);
    gfxRootParameters[GFX_ROOT_ARG_INSTANCEDATA_SRV].InitAsShaderResourceView(1);
    gfxRootParameters[GFX_ROOT_ARG_BONES_CBV].InitAsConstantBufferView(2);

    // Bindless heaps (ResourceDescriptorHeap / SamplerDescriptorHeap) must be
    // declared on the root signature or PSO creation rejects the shaders.
    CD3DX12_ROOT_SIGNATURE_DESC rootSigDesc(
        GFX_ROOT_ARG_COUNT,
        gfxRootParameters,
        0, nullptr,
        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
        D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED |
        D3D12_ROOT_SIGNATURE_FLAG_SAMPLER_HEAP_DIRECTLY_INDEXED);

    ComPtr<ID3DBlob> serializedRootSig = nullptr;
    ComPtr<ID3DBlob> errorBlob = nullptr;
    HRESULT hr = D3D12SerializeRootSignature(
        &rootSigDesc,
        D3D_ROOT_SIGNATURE_VERSION_1,
        serializedRootSig.GetAddressOf(),
        errorBlob.GetAddressOf());

    if (errorBlob != nullptr)
        ::OutputDebugStringA((char*)errorBlob->GetBufferPointer());

    ThrowIfFailed(hr);

    ThrowIfFailed(md3dDevice->CreateRootSignature(
        0,
        serializedRootSig->GetBufferPointer(),
        serializedRootSig->GetBufferSize(),
        IID_PPV_ARGS(&mRootSignature)));
}

void LitShapesApp::BuildShadersAndInputLayout()
{
#if defined(DEBUG) || defined(_DEBUG)
#define COMMA_DEBUG_ARGS ,DXC_ARG_DEBUG, DXC_ARG_SKIP_OPTIMIZATIONS
#else
#define COMMA_DEBUG_ARGS
#endif

    std::vector<LPCWSTR> vsArgs = { L"-E", L"VS", L"-T", L"vs_6_6" COMMA_DEBUG_ARGS };
    std::vector<LPCWSTR> psArgs = { L"-E", L"PS", L"-T", L"ps_6_6" COMMA_DEBUG_ARGS };

    mShaders["standardVS"] = d3dUtil::CompileShader(L"Shaders\\BasicLit.hlsl", vsArgs);
    mShaders["opaquePS"] = d3dUtil::CompileShader(L"Shaders\\BasicLit.hlsl", psArgs);

    std::vector<LPCWSTR> instancedVsArgs = vsArgs;
    instancedVsArgs.push_back(L"-D DRAW_INSTANCED=1");
    std::vector<LPCWSTR> instancedPsArgs = psArgs;
    instancedPsArgs.push_back(L"-D DRAW_INSTANCED=1");

    mShaders["instancedVS"] = d3dUtil::CompileShader(L"Shaders\\BasicLit.hlsl", instancedVsArgs);
    mShaders["instancedPS"] = d3dUtil::CompileShader(L"Shaders\\BasicLit.hlsl", instancedPsArgs);

    std::vector<LPCWSTR> skinnedVsArgs = vsArgs;
    skinnedVsArgs.push_back(L"-D SKINNED=1");
    std::vector<LPCWSTR> skinnedPsArgs = psArgs;
    skinnedPsArgs.push_back(L"-D SKINNED=1");

    mShaders["skinnedVS"] = d3dUtil::CompileShader(L"Shaders\\BasicLit.hlsl", skinnedVsArgs);
    mShaders["skinnedPS"] = d3dUtil::CompileShader(L"Shaders\\BasicLit.hlsl", skinnedPsArgs);

    mShaders["gameFxVS"] = d3dUtil::CompileShader(L"Shaders\\GameFX.hlsl", vsArgs);
    mShaders["gameFxPS"] = d3dUtil::CompileShader(L"Shaders\\GameFX.hlsl", psArgs);

    mShaders["postVS"] = d3dUtil::CompileShader(L"Shaders\\PostProcess.hlsl", vsArgs);
    auto compilePost = [&](const wchar_t* entry)
    {
        std::vector<LPCWSTR> args = psArgs;
        args.push_back(L"-E");
        args.push_back(entry);
        return d3dUtil::CompileShader(L"Shaders\\PostProcess.hlsl", args);
    };
    mShaders["postPrefilterPS"] = compilePost(L"PSPrefilter");
    mShaders["postDownsamplePS"] = compilePost(L"PSDownsample");
    mShaders["postUpsamplePS"] = compilePost(L"PSUpsample");
    mShaders["postCompositePS"] = compilePost(L"PSComposite");

    auto compileShadow = [&](const wchar_t* define)
    {
        std::vector<LPCWSTR> args = vsArgs;
        if (define != nullptr)
        {
            args.push_back(L"-D");
            args.push_back(define);
        }
        return d3dUtil::CompileShader(L"Shaders\\ShadowDepth.hlsl", args);
    };
    mShaders["shadowVS"] = compileShadow(nullptr);
    mShaders["shadowSkinnedVS"] = compileShadow(L"SKINNED=1");
    mShaders["shadowInstancedVS"] = compileShadow(L"DRAW_INSTANCED=1");

    mInputLayout =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TANGENT", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };

    mSkinnedInputLayout =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "WEIGHTS", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "BONEINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, 36, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };
}

void LitShapesApp::BuildPSOs()
{
    // The scene renders into the HDR offscreen target; only the composite and
    // ImGui write the swap-chain back buffer.
    D3D12_GRAPHICS_PIPELINE_STATE_DESC basePsoDesc = d3dUtil::InitDefaultPso(
        SceneColorFormat,
        mDepthStencilFormat,
        mInputLayout,
        mRootSignature.Get(),
        mShaders["standardVS"].Get(),
        mShaders["opaquePS"].Get());

    ThrowIfFailed(md3dDevice->CreateGraphicsPipelineState(
        &basePsoDesc, IID_PPV_ARGS(&mPSOs["opaque"])));

    // GPU-skinned player parts share the opaque state but consume WEIGHTS and
    // BONEINDICES and read the bone palette from b2.
    D3D12_GRAPHICS_PIPELINE_STATE_DESC skinnedPsoDesc = basePsoDesc;
    skinnedPsoDesc.VS = d3dUtil::ByteCodeFromBlob(mShaders["skinnedVS"].Get());
    skinnedPsoDesc.PS = d3dUtil::ByteCodeFromBlob(mShaders["skinnedPS"].Get());
    skinnedPsoDesc.InputLayout.pInputElementDescs = mSkinnedInputLayout.data();
    skinnedPsoDesc.InputLayout.NumElements = (UINT)mSkinnedInputLayout.size();

    ThrowIfFailed(md3dDevice->CreateGraphicsPipelineState(
        &skinnedPsoDesc, IID_PPV_ARGS(&mPSOs["skinned"])));

    D3D12_GRAPHICS_PIPELINE_STATE_DESC instancedPsoDesc = basePsoDesc;
    instancedPsoDesc.VS = d3dUtil::ByteCodeFromBlob(mShaders["instancedVS"].Get());
    instancedPsoDesc.PS = d3dUtil::ByteCodeFromBlob(mShaders["instancedPS"].Get());

    // Skull instances carry a per-instance alpha so they can fade out in daylight.
    D3D12_RENDER_TARGET_BLEND_DESC alphaBlend = {};
    alphaBlend.BlendEnable = true;
    alphaBlend.LogicOpEnable = false;
    alphaBlend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    alphaBlend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    alphaBlend.BlendOp = D3D12_BLEND_OP_ADD;
    alphaBlend.SrcBlendAlpha = D3D12_BLEND_ONE;
    alphaBlend.DestBlendAlpha = D3D12_BLEND_ZERO;
    alphaBlend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    alphaBlend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    instancedPsoDesc.BlendState.RenderTarget[0] = alphaBlend;

    ThrowIfFailed(md3dDevice->CreateGraphicsPipelineState(
        &instancedPsoDesc, IID_PPV_ARGS(&mPSOs["opaque_instanced"])));

    D3D12_GRAPHICS_PIPELINE_STATE_DESC fxOpaquePsoDesc = basePsoDesc;
    fxOpaquePsoDesc.VS = d3dUtil::ByteCodeFromBlob(mShaders["gameFxVS"].Get());
    fxOpaquePsoDesc.PS = d3dUtil::ByteCodeFromBlob(mShaders["gameFxPS"].Get());
    ThrowIfFailed(md3dDevice->CreateGraphicsPipelineState(
        &fxOpaquePsoDesc, IID_PPV_ARGS(&mPSOs["fx_opaque"])));

    D3D12_GRAPHICS_PIPELINE_STATE_DESC fxAdditivePsoDesc = fxOpaquePsoDesc;
    fxAdditivePsoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    fxAdditivePsoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;

    D3D12_RENDER_TARGET_BLEND_DESC additiveBlend = {};
    additiveBlend.BlendEnable = true;
    additiveBlend.LogicOpEnable = false;
    additiveBlend.SrcBlend = D3D12_BLEND_ONE;
    additiveBlend.DestBlend = D3D12_BLEND_ONE;
    additiveBlend.BlendOp = D3D12_BLEND_OP_ADD;
    additiveBlend.SrcBlendAlpha = D3D12_BLEND_ONE;
    additiveBlend.DestBlendAlpha = D3D12_BLEND_ZERO;
    additiveBlend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    additiveBlend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    fxAdditivePsoDesc.BlendState.RenderTarget[0] = additiveBlend;

    ThrowIfFailed(md3dDevice->CreateGraphicsPipelineState(
        &fxAdditivePsoDesc, IID_PPV_ARGS(&mPSOs["fx_additive"])));

    // The sky dome draws first: no depth writes, no culling, no blending.
    D3D12_GRAPHICS_PIPELINE_STATE_DESC skyPsoDesc = fxOpaquePsoDesc;
    skyPsoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    skyPsoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    ThrowIfFailed(md3dDevice->CreateGraphicsPipelineState(
        &skyPsoDesc, IID_PPV_ARGS(&mPSOs["fx_sky"])));

    auto makePostPso = [&](const char* name, IDxcBlob* pixelShader,
                           DXGI_FORMAT rtvFormat, bool additive)
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
        desc.pRootSignature = mRootSignature.Get();
        desc.VS = d3dUtil::ByteCodeFromBlob(mShaders["postVS"].Get());
        desc.PS = d3dUtil::ByteCodeFromBlob(pixelShader);
        desc.InputLayout = { nullptr, 0 };
        desc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
        if (additive)
        {
            desc.BlendState.RenderTarget[0].BlendEnable = true;
            desc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
        }
        desc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.SampleMask = UINT_MAX;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = rtvFormat;
        desc.SampleDesc.Count = 1;

        ThrowIfFailed(md3dDevice->CreateGraphicsPipelineState(
            &desc, IID_PPV_ARGS(&mPSOs[name])));
    };

    makePostPso("pp_prefilter", mShaders["postPrefilterPS"].Get(), SceneColorFormat, false);
    makePostPso("pp_downsample", mShaders["postDownsamplePS"].Get(), SceneColorFormat, false);
    makePostPso("pp_upsample", mShaders["postUpsamplePS"].Get(), SceneColorFormat, true);
    makePostPso("pp_composite", mShaders["postCompositePS"].Get(), mBackBufferFormat, false);

    // Depth-only shadow pass. No render targets, no pixel shader.
    const std::vector<D3D12_INPUT_ELEMENT_DESC> shadowLayout =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };
    const std::vector<D3D12_INPUT_ELEMENT_DESC> shadowSkinnedLayout =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "WEIGHTS", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24,
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "BONEINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, 36,
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };

    auto makeShadowPso = [&](const char* name, IDxcBlob* vertexShader,
                             const std::vector<D3D12_INPUT_ELEMENT_DESC>& layout)
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
        desc.pRootSignature = mRootSignature.Get();
        desc.VS = d3dUtil::ByteCodeFromBlob(vertexShader);
        desc.PS = { nullptr, 0 };
        desc.InputLayout = { layout.data(), (UINT)layout.size() };
        desc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        // Thin cloth and fences still need to cast; avoid back-face acne.
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthBias = 1000;
        desc.RasterizerState.DepthBiasClamp = 0.0f;
        desc.RasterizerState.SlopeScaledDepthBias = 1.5f;
        desc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
        desc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.SampleMask = UINT_MAX;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 0;
        desc.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;

        ThrowIfFailed(md3dDevice->CreateGraphicsPipelineState(
            &desc, IID_PPV_ARGS(&mPSOs[name])));
    };

    makeShadowPso("shadow_opaque", mShaders["shadowVS"].Get(), shadowLayout);
    makeShadowPso("shadow_skinned", mShaders["shadowSkinnedVS"].Get(), shadowSkinnedLayout);
    makeShadowPso("shadow_instanced", mShaders["shadowInstancedVS"].Get(), shadowLayout);
}

void LitShapesApp::BuildFrameResources()
{
    // Pass 0 = main camera, pass 1 = sun/moon shadow pass.
    constexpr UINT passCount = 2;
    for (int i = 0; i < gNumFrameResources; ++i)
    {
        mFrameResources.push_back(std::make_unique<FrameResource>(
            md3dDevice.Get(), passCount, MaxSkullInstances, (UINT)mMaterials.size()));
    }
}

void LitShapesApp::BuildMaterials()
{
    int materialIndex = 0;

    auto addMaterial = [&](const std::string& name,
                           const XMFLOAT4& diffuse,
                           const XMFLOAT3& fresnel,
                           float roughness,
                           int surfaceType = 0)
    {
        auto material = std::make_unique<Material>();
        material->Name = name;
        material->MatIndex = materialIndex++;
        material->DiffuseAlbedo = diffuse;
        material->FresnelR0 = fresnel;
        material->Roughness = roughness;
        material->SurfaceType = surfaceType;
        material->NumFramesDirty = gNumFrameResources;
        mMaterials[name] = std::move(material);
    };

    addMaterial("ground", XMFLOAT4(0.260f, 0.270f, 0.300f, 1.0f),
                XMFLOAT3(0.030f, 0.034f, 0.048f), 0.92f);
    addMaterial("earth", XMFLOAT4(0.190f, 0.172f, 0.128f, 1.0f),
                XMFLOAT3(0.022f, 0.020f, 0.016f), 0.95f);
    addMaterial("wood", XMFLOAT4(0.180f, 0.138f, 0.108f, 1.0f),
                XMFLOAT3(0.020f, 0.015f, 0.012f), 0.94f, 13);
    addMaterial("hill", XMFLOAT4(0.100f, 0.118f, 0.150f, 1.0f),
                XMFLOAT3(0.010f, 0.012f, 0.018f), 1.0f);
    addMaterial("stone", XMFLOAT4(0.300f, 0.305f, 0.340f, 1.0f),
                XMFLOAT3(0.045f, 0.048f, 0.062f), 0.88f, 12);
    addMaterial("enemyBone", XMFLOAT4(0.55f, 0.52f, 0.45f, 1.0f),
                XMFLOAT3(0.06f, 0.06f, 0.055f), 0.75f, 15);
    addMaterial("enemyCharge", XMFLOAT4(0.95f, 0.43f, 0.13f, 1.0f),
                XMFLOAT3(0.18f, 0.07f, 0.02f), 0.35f);
    addMaterial("decorBone", XMFLOAT4(0.34f, 0.32f, 0.28f, 1.0f),
                XMFLOAT3(0.035f, 0.035f, 0.035f), 0.9f, 15);
    addMaterial("ghostBody", XMFLOAT4(0.190f, 0.330f, 0.410f, 1.0f),
                XMFLOAT3(0.14f, 0.24f, 0.30f), 0.62f);
    addMaterial("ghostHood", XMFLOAT4(0.150f, 0.270f, 0.340f, 1.0f),
                XMFLOAT3(0.12f, 0.21f, 0.27f), 0.7f);
    addMaterial("ghostFace", XMFLOAT4(0.002f, 0.003f, 0.005f, 1.0f),
                XMFLOAT3(0.0f, 0.0f, 0.0f), 1.0f);
    addMaterial("ghostHit", XMFLOAT4(0.55f, 0.035f, 0.025f, 1.0f),
                XMFLOAT3(0.2f, 0.02f, 0.01f), 0.35f);
    addMaterial("ghostAura", XMFLOAT4(0.10f, 0.45f, 0.60f, 1.0f),
                XMFLOAT3(0.05f, 0.2f, 0.3f), 0.4f);
    addMaterial("eyeGlow", XMFLOAT4(0.60f, 0.95f, 1.0f, 1.0f),
                XMFLOAT3(1.0f, 1.0f, 1.0f), 0.2f);
    addMaterial("fireCore", XMFLOAT4(1.0f, 0.52f, 0.12f, 1.0f),
                XMFLOAT3(1.0f, 0.4f, 0.05f), 0.2f);
    addMaterial("fireHalo", XMFLOAT4(1.0f, 0.30f, 0.055f, 1.0f),
                XMFLOAT3(1.0f, 0.2f, 0.03f), 0.3f);
    addMaterial("fireTrail", XMFLOAT4(1.0f, 0.38f, 0.07f, 1.0f),
                XMFLOAT3(1.0f, 0.25f, 0.04f), 0.3f);
    // Lich ghost fire is green so it reads apart from skull fire.
    addMaterial("lichFire", XMFLOAT4(0.45f, 0.95f, 0.55f, 1.0f),
                XMFLOAT3(0.25f, 1.0f, 0.35f), 0.25f);
    addMaterial("lichHalo", XMFLOAT4(0.20f, 0.80f, 0.38f, 1.0f),
                XMFLOAT3(0.15f, 0.8f, 0.3f), 0.3f);
    addMaterial("hexZone", XMFLOAT4(0.48f, 0.16f, 0.68f, 1.0f),
                XMFLOAT3(0.35f, 0.10f, 0.55f), 0.45f);
    addMaterial("chargeGlow", XMFLOAT4(1.0f, 0.72f, 0.24f, 1.0f),
                XMFLOAT3(1.0f, 0.6f, 0.2f), 0.2f);
    addMaterial("telegraph", XMFLOAT4(0.95f, 0.16f, 0.06f, 1.0f),
                XMFLOAT3(1.0f, 0.1f, 0.03f), 0.4f);
    addMaterial("sigil", XMFLOAT4(0.24f, 0.08f, 0.38f, 1.0f),
                XMFLOAT3(0.2f, 0.05f, 0.3f), 0.5f);
    addMaterial("sky", XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f),
                XMFLOAT3(0.0f, 0.0f, 0.0f), 1.0f);
    addMaterial("playerHit", XMFLOAT4(0.60f, 0.05f, 0.03f, 1.0f),
                XMFLOAT3(0.20f, 0.02f, 0.01f), 0.35f);
    addMaterial("zombieSkin", XMFLOAT4(0.20f, 0.28f, 0.16f, 1.0f),
                XMFLOAT3(0.030f, 0.040f, 0.020f), 0.90f);
    addMaterial("zombieRag", XMFLOAT4(0.14f, 0.12f, 0.10f, 1.0f),
                XMFLOAT3(0.020f, 0.020f, 0.020f), 0.95f);
    addMaterial("zombieEye", XMFLOAT4(0.55f, 0.95f, 0.45f, 1.0f),
                XMFLOAT3(1.0f, 1.0f, 1.0f), 0.20f);
    addMaterial("soulTrail", XMFLOAT4(0.25f, 0.85f, 1.0f, 1.0f),
                XMFLOAT3(0.10f, 0.40f, 0.60f), 0.30f);
    addMaterial("soulCore", XMFLOAT4(0.55f, 0.96f, 1.0f, 1.0f),
                XMFLOAT3(0.60f, 1.0f, 1.0f), 0.20f);
    addMaterial("soulHalo", XMFLOAT4(0.16f, 0.52f, 0.95f, 1.0f),
                XMFLOAT3(0.20f, 0.55f, 1.0f), 0.30f);
    addMaterial("pylonRing", XMFLOAT4(0.25f, 0.85f, 0.95f, 1.0f),
                XMFLOAT3(0.20f, 0.80f, 1.0f), 0.40f);
    addMaterial("pylonScorch", XMFLOAT4(0.055f, 0.050f, 0.045f, 1.0f),
                XMFLOAT3(0.0f, 0.0f, 0.0f), 1.0f);

    // One material per colour group of the loaded player model.
    for (size_t i = 0; i < mPlayerParts.size(); ++i)
    {
        const std::string name = "playerPart" + std::to_string(i);
        addMaterial(name, mPlayerParts[i].DiffuseAlbedo,
                    XMFLOAT3(0.05f, 0.05f, 0.05f), mPlayerParts[i].Roughness, 14);
        mPlayerPartMats.push_back(mMaterials[name].get());
    }

    // Same treatment for every Blender-authored prop and the risen.
    auto surfaceTypeFor = [](const std::string& setName) -> int
    {
        if (setName == "tree")
            return 13;
        if (setName == "fence" || setName == "lantern")
            return 14;
        if (setName == "zombie")
            return 0;
        return 12;
    };

    auto addModelMaterials = [&](const std::string& setName, PropSet& set)
    {
        const int surface = surfaceTypeFor(setName);
        for (size_t i = 0; i < set.Parts.size(); ++i)
        {
            const std::string name = setName + "_part" + std::to_string(i);
            addMaterial(name, set.Parts[i].DiffuseAlbedo,
                        XMFLOAT3(0.05f, 0.05f, 0.05f), set.Parts[i].Roughness,
                        surface);
            set.Mats.push_back(mMaterials[name].get());
        }
    };

    for (auto& entry : mPropTypes)
        addModelMaterials(entry.first, entry.second);
    addModelMaterials("zombie", mZombieModel);

    // Warden/lich groups use material details chosen per colour group (metal
    // armour, cloth robes, bone): glow groups are drawn as emissive FX parts.
    auto addNewEnemyMaterials = [&](const std::string& setName, PropSet& set)
    {
        for (size_t i = 0; i < set.Parts.size(); ++i)
        {
            const TxtModelPart& part = set.Parts[i];
            const std::string name = setName + "_part" + std::to_string(i);
            const bool glow = IsGlowPart(part);
            addMaterial(name, part.DiffuseAlbedo,
                        glow ? XMFLOAT3(1.0f, 1.0f, 1.0f)
                             : XMFLOAT3(0.05f, 0.05f, 0.05f),
                        part.Roughness,
                        glow ? 0 : DetailSurfaceForPart(part, setName));
            set.Mats.push_back(mMaterials[name].get());
        }
    };
    addNewEnemyMaterials("warden", mWardenModel);
    addNewEnemyMaterials("lich", mLichModel);
    addNewEnemyMaterials("boss", mBossModel);

    // Boss phase cores and its crimson fire.
    addMaterial("bossCore1", XMFLOAT4(0.95f, 0.16f, 0.30f, 1.0f),
                XMFLOAT3(1.0f, 0.2f, 0.35f), 0.25f);
    addMaterial("bossCore2", XMFLOAT4(0.80f, 0.20f, 0.95f, 1.0f),
                XMFLOAT3(0.9f, 0.25f, 1.0f), 0.25f);
    addMaterial("bossCore3", XMFLOAT4(0.65f, 0.85f, 1.00f, 1.0f),
                XMFLOAT3(0.7f, 0.9f, 1.0f), 0.25f);
    addMaterial("bossFire", XMFLOAT4(0.95f, 0.20f, 0.45f, 1.0f),
                XMFLOAT3(1.0f, 0.25f, 0.45f), 0.25f);
    addMaterial("bossHalo", XMFLOAT4(0.70f, 0.10f, 0.85f, 1.0f),
                XMFLOAT3(0.7f, 0.1f, 1.0f), 0.3f);
}

void LitShapesApp::BuildArena()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();

    RenderItem* ground = AddRenderItem(
        RenderLayer::Opaque, mMaterials["ground"].get(), shapeGeo, shapeGeo->DrawArgs["grid"]);
    XMMATRIX groundWorld = XMMatrixScaling(2.4f, 1.0f, 1.6f);
    StoreWorld(ground, groundWorld);
    ground->FxType = 10;

    constexpr int pillarCount = 16;
    const bool usePillarModel = mPropTypes.count("pillar") > 0;
    for (int i = 0; i < pillarCount; ++i)
    {
        const float angle = TwoPi * (float)i / (float)pillarCount;
        const float radius = SurvivalGame::ArenaRadius + 1.3f;

        if (usePillarModel)
        {
            const bool broken = (i % 3 == 2) && mPropTypes.count("pillar_broken") > 0;
            const float scale = 1.0f + 0.05f * (float)(i % 2);
            AddModelInstance(broken ? "pillar_broken" : "pillar",
                             XMMatrixScaling(scale, scale, scale) *
                             XMMatrixRotationY(angle) *
                             XMMatrixTranslation(std::cos(angle) * radius, 0.0f,
                                                 std::sin(angle) * radius));
            AddStaticCollider(std::cos(angle) * radius, std::sin(angle) * radius, 0.95f);
            continue;
        }

        const float sx = 0.52f + 0.14f * (float)(i % 3);
        const float sy = 1.05f + 0.22f * (float)(i % 4);
        const float sz = 0.52f + 0.10f * (float)((i + 1) % 3);

        RenderItem* pillar = AddRenderItem(
            RenderLayer::Opaque, mMaterials["stone"].get(), shapeGeo, shapeGeo->DrawArgs["cylinder"]);
        XMMATRIX world =
            XMMatrixScaling(sx, sy, sz) *
            XMMatrixRotationY(angle) *
            XMMatrixTranslation(std::cos(angle) * radius, 1.5f * sy, std::sin(angle) * radius);
        StoreWorld(pillar, world);
        AddStaticCollider(std::cos(angle) * radius, std::sin(angle) * radius, 0.95f);
    }

    RenderItem* sigil = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["sigil"].get(), shapeGeo, shapeGeo->DrawArgs["quad"]);
    XMMATRIX sigilWorld =
        XMMatrixScaling(7.0f, 7.0f, 1.0f) *
        XMMatrixRotationX(XM_PIDIV2) *
        XMMatrixTranslation(0.0f, 0.012f, 0.0f);
    StoreWorld(sigil, sigilWorld);
    sigil->FxType = 3;
    sigil->FxParams = XMFLOAT4(0.13f, 0.63f, 0.0f, 0.0f);

    RenderItem* boundary = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["sigil"].get(), shapeGeo, shapeGeo->DrawArgs["quad"]);
    XMMATRIX boundaryWorld =
        XMMatrixScaling(43.0f, 43.0f, 1.0f) *
        XMMatrixRotationX(XM_PIDIV2) *
        XMMatrixTranslation(0.0f, 0.010f, 0.0f);
    StoreWorld(boundary, boundaryWorld);
    boundary->FxType = 3;
    boundary->FxParams = XMFLOAT4(0.10f, 0.91f, 0.0f, 0.0f);
}

void LitShapesApp::BuildGraveyard()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();
    SubmeshGeometry& box = shapeGeo->DrawArgs["box"];
    SubmeshGeometry& sphere = shapeGeo->DrawArgs["sphere"];
    SubmeshGeometry& cylinder = shapeGeo->DrawArgs["cylinder"];
    SubmeshGeometry& grid = shapeGeo->DrawArgs["grid"];

    Material* stone = mMaterials["stone"].get();
    Material* earth = mMaterials["earth"].get();
    Material* wood = mMaterials["wood"].get();
    Material* hill = mMaterials["hill"].get();

    // Outside the ritual ring the arena becomes open graveyard soil.
    RenderItem* soil = AddRenderItem(RenderLayer::Opaque, earth, shapeGeo, grid);
    StoreWorld(soil, XMMatrixScaling(16.0f, 1.0f, 16.0f) * XMMatrixTranslation(0.0f, -0.03f, 0.0f));
    soil->FxType = 11;

    std::mt19937 rng(20261120u);
    auto randomRange = [&rng](float a, float b)
    {
        std::uniform_real_distribution<float> dist(a, b);
        return dist(rng);
    };

    std::vector<XMFLOAT2> used;
    auto pickSpot = [&](float minRadius, float maxRadius, float minSpacing = 2.5f) -> XMFLOAT2
    {
        // Fixed seed plus rejection sampling keeps the layout stable between runs
        // while avoiding overlapping props.
        for (int attempt = 0; attempt < 24; ++attempt)
        {
            const float angle = randomRange(0.0f, TwoPi);
            const float radius = randomRange(minRadius, maxRadius);
            const XMFLOAT2 spot(std::cos(angle) * radius, std::sin(angle) * radius);

            bool blocked = false;
            for (const XMFLOAT2& other : used)
            {
                const float dx = spot.x - other.x;
                const float dz = spot.y - other.y;
                if (dx * dx + dz * dz < minSpacing * minSpacing)
                {
                    blocked = true;
                    break;
                }
            }

            if (!blocked)
            {
                used.push_back(spot);
                return spot;
            }
        }

        const float angle = randomRange(0.0f, TwoPi);
        const float radius = randomRange(minRadius, maxRadius);
        const XMFLOAT2 spot(std::cos(angle) * radius, std::sin(angle) * radius);
        used.push_back(spot);
        return spot;
    };

    auto placeProp = [&](const char* type, const XMFLOAT2& spot, float yaw,
                         float scale, float lean) -> bool
    {
        const XMMATRIX world =
            XMMatrixScaling(scale, scale, scale) *
            XMMatrixRotationZ(lean) *
            XMMatrixRotationY(yaw) *
            XMMatrixTranslation(spot.x, 0.0f, spot.y);
        return AddModelInstance(type, world);
    };

    // Crypts go in first: they are the widest pieces and need clear ground.
    for (int i = 0; i < 3; ++i)
    {
        const XMFLOAT2 spot = pickSpot(30.0f, 55.0f, 7.0f);
        if (placeProp("crypt", spot, randomRange(0.0f, TwoPi), randomRange(0.9f, 1.1f), 0.0f))
            AddStaticCollider(spot.x, spot.y, 3.4f);
    }

    // Dead trees, falling back to the old trunk-and-branch build if the model
    // is missing.
    constexpr int treeCount = 10;
    for (int i = 0; i < treeCount; ++i)
    {
        const XMFLOAT2 spot = pickSpot(26.0f, 62.0f, 4.0f);
        if (placeProp("tree", spot, randomRange(0.0f, TwoPi),
                      randomRange(0.8f, 1.3f), randomRange(-0.04f, 0.04f)))
        {
            AddStaticCollider(spot.x, spot.y, 0.55f);
            continue;
        }

        const float height = randomRange(3.0f, 5.0f);
        const float trunkRadius = randomRange(0.16f, 0.22f);

        RenderItem* trunk = AddRenderItem(RenderLayer::Opaque, wood, shapeGeo, cylinder);
        StoreWorld(trunk, XMMatrixScaling(trunkRadius, height / 3.0f, trunkRadius) *
                          XMMatrixTranslation(spot.x, height * 0.5f, spot.y));

        constexpr int branchCount = 3;
        for (int b = 0; b < branchCount; ++b)
        {
            const float branchYaw = randomRange(0.0f, TwoPi);
            const float branchPitch = randomRange(0.55f, 1.05f);
            const float branchLength = randomRange(0.9f, 1.6f);
            const float attachHeight = height * randomRange(0.55f, 0.9f);

            RenderItem* branch = AddRenderItem(RenderLayer::Opaque, wood, shapeGeo, cylinder);
            XMMATRIX world =
                XMMatrixScaling(0.05f, branchLength / 3.0f, 0.05f) *
                XMMatrixTranslation(0.0f, branchLength * 0.5f, 0.0f) *
                XMMatrixRotationX(branchPitch) *
                XMMatrixRotationY(branchYaw) *
                XMMatrixTranslation(spot.x, attachHeight, spot.y);
            StoreWorld(branch, world);
        }
        AddStaticCollider(spot.x, spot.y, 0.55f);
    }

    // Headstones: two silhouettes, some leaning with age.
    constexpr int headstoneCount = 36;
    for (int i = 0; i < headstoneCount; ++i)
    {
        const XMFLOAT2 spot = pickSpot(24.0f, 68.0f);
        const char* type = (i % 2 == 0) ? "headstone_a" : "headstone_b";
        if (placeProp(type, spot, randomRange(0.0f, TwoPi),
                      randomRange(0.85f, 1.20f), randomRange(-0.08f, 0.08f)))
        {
            AddStaticCollider(spot.x, spot.y, 0.45f);
            continue;
        }

        const float w = randomRange(0.50f, 0.80f);
        const float h = randomRange(0.80f, 1.40f);
        RenderItem* stoneItem = AddRenderItem(RenderLayer::Opaque, stone, shapeGeo, box);
        StoreWorld(stoneItem, XMMatrixScaling(w, h, 0.15f) *
                              XMMatrixRotationZ(randomRange(-0.10f, 0.10f)) *
                              XMMatrixRotationY(randomRange(0.0f, TwoPi)) *
                              XMMatrixTranslation(spot.x, h * 0.5f, spot.y));
        AddStaticCollider(spot.x, spot.y, 0.45f);
    }

    // Celtic crosses.
    constexpr int crossCount = 8;
    for (int i = 0; i < crossCount; ++i)
    {
        const XMFLOAT2 spot = pickSpot(25.0f, 60.0f);
        if (placeProp("cross", spot, randomRange(0.0f, TwoPi),
                      randomRange(0.9f, 1.15f), randomRange(-0.03f, 0.03f)))
        {
            AddStaticCollider(spot.x, spot.y, 0.5f);
            continue;
        }

        const float yaw = randomRange(0.0f, TwoPi);
        const float height = randomRange(1.5f, 2.1f);
        RenderItem* post = AddRenderItem(RenderLayer::Opaque, wood, shapeGeo, box);
        StoreWorld(post, XMMatrixScaling(0.12f, height, 0.12f) *
                         XMMatrixRotationY(yaw) *
                         XMMatrixTranslation(spot.x, height * 0.5f, spot.y));
        RenderItem* bar = AddRenderItem(RenderLayer::Opaque, wood, shapeGeo, box);
        StoreWorld(bar, XMMatrixScaling(0.80f, 0.12f, 0.10f) *
                         XMMatrixRotationY(yaw) *
                         XMMatrixTranslation(spot.x, height * 0.72f, spot.y));
        AddStaticCollider(spot.x, spot.y, 0.5f);
    }

    // Iron fences, obelisks and stone lanterns fill the close ring.
    for (int i = 0; i < 8; ++i)
    {
        const XMFLOAT2 spot = pickSpot(24.0f, 46.0f, 3.5f);
        if (placeProp("fence", spot, randomRange(0.0f, TwoPi),
                      randomRange(0.9f, 1.1f), randomRange(-0.03f, 0.03f)))
            AddStaticCollider(spot.x, spot.y, 1.5f);
    }

    for (int i = 0; i < 5; ++i)
    {
        const XMFLOAT2 spot = pickSpot(25.0f, 50.0f, 4.0f);
        if (placeProp("obelisk", spot, randomRange(0.0f, TwoPi),
                      randomRange(0.85f, 1.15f), randomRange(-0.06f, 0.06f)))
            AddStaticCollider(spot.x, spot.y, 0.85f);
    }

    for (int i = 0; i < 6; ++i)
    {
        const XMFLOAT2 spot = pickSpot(24.0f, 40.0f, 3.0f);
        if (placeProp("lantern", spot, randomRange(0.0f, TwoPi),
                      randomRange(0.9f, 1.1f), 0.0f))
            AddStaticCollider(spot.x, spot.y, 0.45f);
    }

    // Grave mounds.
    constexpr int moundCount = 10;
    for (int i = 0; i < moundCount; ++i)
    {
        const XMFLOAT2 spot = pickSpot(24.0f, 58.0f);
        RenderItem* mound = AddRenderItem(RenderLayer::Opaque, earth, shapeGeo, sphere);
        const float sx = randomRange(0.9f, 1.5f);
        const float sz = randomRange(0.7f, 1.1f);
        StoreWorld(mound, XMMatrixScaling(sx, randomRange(0.22f, 0.34f), sz) *
                          XMMatrixRotationY(randomRange(0.0f, TwoPi)) *
                          XMMatrixTranslation(spot.x, 0.02f, spot.y));
    }

    // Distant hills close the horizon; the fog eats most of them anyway.
    constexpr int hillCount = 6;
    for (int i = 0; i < hillCount; ++i)
    {
        const float angle = TwoPi * (float)i / (float)hillCount + 0.4f;
        const float radius = randomRange(130.0f, 170.0f);
        RenderItem* hillItem = AddRenderItem(RenderLayer::Opaque, hill, shapeGeo, sphere);
        StoreWorld(hillItem, XMMatrixScaling(randomRange(26.0f, 38.0f), randomRange(6.0f, 10.0f),
                                            randomRange(26.0f, 38.0f)) *
                             XMMatrixTranslation(std::cos(angle) * radius, -1.0f, std::sin(angle) * radius));
    }

    // Decorative skulls now litter the graves instead of ringing the arena.
    const uint32_t decorMaterial = (uint32_t)mMaterials["decorBone"]->MatIndex;
    constexpr int decorCount = 12;
    for (int i = 0; i < decorCount; ++i)
    {
        const XMFLOAT2 spot = pickSpot(24.0f, 44.0f);
        const float scale = randomRange(0.10f, 0.16f);

        XMMATRIX world =
            XMMatrixScaling(scale, scale, scale) *
            XMMatrixRotationY(randomRange(0.0f, TwoPi)) *
            XMMatrixTranslation(spot.x, 0.0f, spot.y);

        InstanceData data = {};
        XMStoreFloat4x4(&data.World, XMMatrixTranspose(world));
        XMStoreFloat4x4(&data.TexTransform, XMMatrixTranspose(XMMatrixIdentity()));
        data.MaterialIndex = decorMaterial;
        data.CubeMapIndex = 0;
        data.Alpha = 1.0f;
        mDecorSkullInstances.push_back(data);
    }
}

void LitShapesApp::AddStaticCollider(float x, float z, float radius)
{
    mStaticColliders.push_back({ x, z, radius });
}

void LitShapesApp::GeneratePylonSpots(uint32_t seed)
{
    mPylonSpots.clear();

    std::mt19937 rng(seed);
    auto randomRange = [&rng](float a, float b)
    {
        std::uniform_real_distribution<float> dist(a, b);
        return dist(rng);
    };

    auto clearOfColliders = [&](float x, float z, float clearance)
    {
        for (const SurvivalGame::CircleCollider& collider : mStaticColliders)
        {
            const float dx = x - collider.X;
            const float dz = z - collider.Z;
            const float minDist = collider.R + clearance;
            if (dx * dx + dz * dz < minDist * minDist)
                return false;
        }
        return true;
    };

    auto farFromOtherPylons = [&](float x, float z)
    {
        for (const SurvivalGame::PylonSpot& spot : mPylonSpots)
        {
            const float dx = x - spot.X;
            const float dz = z - spot.Z;
            if (dx * dx + dz * dz < 20.0f * 20.0f)
                return false;
        }
        return true;
    };

    for (int i = 0; i < SurvivalGame::MaxPylons; ++i)
    {
        float bestX = 0.0f;
        float bestZ = 0.0f;
        bool found = false;

        for (int attempt = 0; attempt < 96; ++attempt)
        {
            const float angle = randomRange(0.0f, TwoPi);
            const float radius = randomRange(32.0f, 58.0f);
            const float x = std::cos(angle) * radius;
            const float z = std::sin(angle) * radius;

            if (!farFromOtherPylons(x, z) || !clearOfColliders(x, z, 4.0f))
                continue;

            bestX = x;
            bestZ = z;
            found = true;
            break;
        }

        if (!found)
        {
            // Deterministic fallback: a wide golden-angle ring guarantees six
            // valid, well-spaced spots even if rejection sampling gets unlucky.
            const float angle = TwoPi * (float)i / (float)SurvivalGame::MaxPylons + 0.37f;
            const float radius = 44.0f + 2.0f * (float)(i % 3);
            bestX = std::cos(angle) * radius;
            bestZ = std::sin(angle) * radius;

            for (int pass = 0; pass < 8; ++pass)
            {
                for (const SurvivalGame::CircleCollider& collider : mStaticColliders)
                {
                    float dx = bestX - collider.X;
                    float dz = bestZ - collider.Z;
                    float dist = std::sqrt(dx * dx + dz * dz);
                    const float minDist = collider.R + 4.0f;
                    if (dist >= minDist)
                        continue;
                    if (dist < 1e-4f)
                    {
                        dx = 1.0f;
                        dz = 0.0f;
                        dist = 1.0f;
                    }
                    bestX = collider.X + dx / dist * minDist;
                    bestZ = collider.Z + dz / dist * minDist;
                }
            }
        }

        mPylonSpots.push_back({ bestX, bestZ });
    }
}

void LitShapesApp::BuildPylons()
{
    GeneratePylonSpots(20261202u);

    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();
    Material* stone = mMaterials["stone"].get();
    Material* crystalMat = mMaterials["eyeGlow"].get();
    Material* ringMat = mMaterials["pylonRing"].get();
    Material* scorchMat = mMaterials["pylonScorch"].get();

    bool useModel = false;
    auto modelIt = mPropTypes.find("ritual_pylon");
    if (modelIt != mPropTypes.end())
    {
        PropSet& set = modelIt->second;
        useModel = !set.Parts.empty() && set.Parts.size() == set.Mats.size();
    }

    for (int i = 0; i < SurvivalGame::MaxPylons; ++i)
    {
        PylonActor& actor = mPylonActors[(size_t)i];
        const float px = mPylonSpots[(size_t)i].X;
        const float pz = mPylonSpots[(size_t)i].Z;

        actor.Parts.clear();
        actor.PartLocals.clear();

        if (useModel)
        {
            PropSet& set = modelIt->second;
            for (size_t p = 0; p < set.Parts.size(); ++p)
            {
                MeshGeometry* geo = set.Parts[p].Geometry.get();
                RenderItem* item = AddRenderItem(
                    RenderLayer::Opaque, set.Mats[p], geo, geo->DrawArgs["model"], false);
                actor.Parts.push_back(item);
                actor.PartLocals.push_back(XMMatrixIdentity());
            }
        }
        else
        {
            // Primitive fallback keeps the objectives readable if the Blender
            // model is missing from bin/Models/props.
            RenderItem* base = AddRenderItem(RenderLayer::Opaque, stone, shapeGeo,
                                             shapeGeo->DrawArgs["box"], false);
            actor.Parts.push_back(base);
            actor.PartLocals.push_back(XMMatrixScaling(1.45f, 0.30f, 1.45f) *
                                       XMMatrixTranslation(0.0f, 0.15f, 0.0f));

            RenderItem* shaft = AddRenderItem(RenderLayer::Opaque, stone, shapeGeo,
                                              shapeGeo->DrawArgs["cylinder"], false);
            actor.Parts.push_back(shaft);
            actor.PartLocals.push_back(XMMatrixScaling(0.34f, 0.85f, 0.34f) *
                                       XMMatrixTranslation(0.0f, 1.55f, 0.0f));

            RenderItem* spire = AddRenderItem(RenderLayer::Opaque, crystalMat, shapeGeo,
                                              shapeGeo->DrawArgs["box"], false);
            actor.Parts.push_back(spire);
            actor.PartLocals.push_back(XMMatrixScaling(0.36f, 0.95f, 0.36f) *
                                       XMMatrixTranslation(0.0f, 2.95f, 0.0f));
        }

        for (size_t p = 0; p < actor.Parts.size(); ++p)
            StoreWorld(actor.Parts[p], actor.PartLocals[p] * XMMatrixTranslation(px, 0.0f, pz));

        actor.Crystal = AddRenderItem(RenderLayer::FxOpaque, crystalMat, shapeGeo,
                                      shapeGeo->DrawArgs["sphere"], false);
        actor.Crystal->FxType = 5;
        actor.Crystal->FxParams = XMFLOAT4(2.2f, 0.13f * (float)i, 0.0f, 0.0f);

        actor.Ring = AddRenderItem(RenderLayer::FxAdditive, ringMat, shapeGeo,
                                   shapeGeo->DrawArgs["quad"], false);
        actor.Ring->FxType = 3;
        actor.Ring->FxParams = XMFLOAT4(0.55f, 0.21f * (float)i, 1.0f, 0.0f);

        actor.Scorch = AddRenderItem(RenderLayer::Opaque, scorchMat, shapeGeo,
                                     shapeGeo->DrawArgs["quad"], false);
        actor.ScorchLocal = XMMatrixScaling(2.6f, 2.6f, 1.0f) *
                            XMMatrixRotationX(XM_PIDIV2) *
                            XMMatrixTranslation(0.0f, 0.016f, 0.0f);
        StoreWorld(actor.Scorch, actor.ScorchLocal * XMMatrixTranslation(px, 0.0f, pz));
    }
}

void LitShapesApp::RepositionPylons(uint32_t seed)
{
    // The graveyard itself keeps its fixed layout (and colliders); only the
    // ritual pylons move per run.
    GeneratePylonSpots(seed);
    mGame.SetPylonSpots(mPylonSpots);

    for (int i = 0; i < SurvivalGame::MaxPylons; ++i)
    {
        PylonActor& actor = mPylonActors[(size_t)i];
        const float px = mPylonSpots[(size_t)i].X;
        const float pz = mPylonSpots[(size_t)i].Z;
        const XMMATRIX origin = XMMatrixTranslation(px, 0.0f, pz);

        for (size_t p = 0; p < actor.Parts.size() && p < actor.PartLocals.size(); ++p)
            StoreWorld(actor.Parts[p], actor.PartLocals[p] * origin);

        if (actor.Scorch != nullptr)
            StoreWorld(actor.Scorch, actor.ScorchLocal * origin);
    }
}

void LitShapesApp::BuildSkyDome()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();

    mSkyDome = AddRenderItem(
        RenderLayer::Sky, mMaterials["sky"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
    mSkyDome->FxType = 7;
}

void LitShapesApp::BuildPlayerAvatar()
{
    if (!mPlayerParts.empty())
    {
        // Skinned parts go to their own layer/PSO; the legacy static knight
        // stays on the opaque layer as a fallback.
        mUseKnightModel = !mUseSkinnedPlayer;
        const RenderLayer layer = mUseSkinnedPlayer ? RenderLayer::Skinned : RenderLayer::Opaque;
        for (size_t i = 0; i < mPlayerParts.size(); ++i)
        {
            MeshGeometry* geo = mPlayerParts[i].Geometry.get();
            RenderItem* item = AddRenderItem(
                layer, mPlayerPartMats[i], geo, geo->DrawArgs["model"]);
            mPlayerPartItems.push_back(item);
        }
    }

    BuildPlayerGhost();

    if (mUseKnightModel || mUseSkinnedPlayer)
    {
        // The knight replaces the assembled ghost; only its soul flame remains.
        RenderItem* ghostParts[] = {
            mGhostBody, mGhostHood, mGhostFace, mGhostShoulders,
            mGhostEyes[0], mGhostEyes[1],
            mGhostRags[0], mGhostRags[1], mGhostRags[2], mGhostAura
        };
        for (RenderItem* item : ghostParts)
        {
            if (item != nullptr)
                item->Visible = false;
        }
    }
}

void LitShapesApp::BuildZombies()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();
    mZombieActors.clear();
    mZombieActors.resize(SurvivalGame::MaxZombies);

    mUseZombieModel = !mZombieModel.Parts.empty() &&
        mZombieModel.Mats.size() == mZombieModel.Parts.size();

    for (int i = 0; i < SurvivalGame::MaxZombies; ++i)
    {
        ZombieActor& actor = mZombieActors[(size_t)i];

        if (mUseZombieModel)
        {
            for (size_t p = 0; p < mZombieModel.Parts.size(); ++p)
            {
                MeshGeometry* geo = mZombieModel.Parts[p].Geometry.get();
                RenderItem* item = AddRenderItem(RenderLayer::Opaque, mZombieModel.Mats[p],
                                                 geo, geo->DrawArgs["model"], false);
                actor.Parts.push_back(item);
            }
        }
        else
        {
            // Primitive stand-in keeps the risen visible if the model is missing.
            Material* skin = mMaterials["zombieSkin"].get();
            Material* rag = mMaterials["zombieRag"].get();
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, skin, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, skin, shapeGeo,
                                                shapeGeo->DrawArgs["sphere"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, rag, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, rag, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
        }

        for (int e = 0; e < 2; ++e)
        {
            actor.Eyes[e] = AddRenderItem(RenderLayer::FxOpaque, mMaterials["zombieEye"].get(),
                                          shapeGeo, shapeGeo->DrawArgs["sphere"], false);
            actor.Eyes[e]->FxType = 5;
            actor.Eyes[e]->FxParams = XMFLOAT4(2.2f, 0.27f + 0.43f * (float)e, 0.0f, 0.0f);
        }
    }
}

void LitShapesApp::BuildWardens()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();
    mWardenActors.clear();
    mWardenActors.resize(SurvivalGame::MaxWardens);

    mUseWardenModel = !mWardenModel.Parts.empty() &&
        mWardenModel.Mats.size() == mWardenModel.Parts.size();

    for (int i = 0; i < SurvivalGame::MaxWardens; ++i)
    {
        ModelActor& actor = mWardenActors[(size_t)i];

        if (mUseWardenModel)
        {
            for (size_t p = 0; p < mWardenModel.Parts.size(); ++p)
            {
                MeshGeometry* geo = mWardenModel.Parts[p].Geometry.get();
                const bool glow = IsGlowPart(mWardenModel.Parts[p]);
                RenderItem* item = AddRenderItem(
                    glow ? RenderLayer::FxOpaque : RenderLayer::Opaque,
                    mWardenModel.Mats[p], geo, geo->DrawArgs["model"], false);
                if (glow)
                {
                    item->FxType = 5;
                    item->FxParams = XMFLOAT4(1.8f, 0.33f * (float)p, 0.0f, 0.0f);
                }
                actor.Parts.push_back(item);
            }
        }
        else
        {
            // Primitive stand-in keeps the elite visible if the model is missing.
            Material* bone = mMaterials["enemyBone"].get();
            Material* metal = mMaterials["stone"].get();
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, bone, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, metal, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, metal, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, bone, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
        }

        for (int e = 0; e < 2; ++e)
        {
            actor.Eyes[e] = AddRenderItem(RenderLayer::FxOpaque, mMaterials["chargeGlow"].get(),
                                          shapeGeo, shapeGeo->DrawArgs["sphere"], false);
            actor.Eyes[e]->FxType = 5;
            actor.Eyes[e]->FxParams = XMFLOAT4(2.5f, 0.61f + 0.07f * (float)e, 0.0f, 0.0f);
        }
    }
}

void LitShapesApp::BuildLiches()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();
    mLichActors.clear();
    mLichActors.resize(SurvivalGame::MaxLiches);

    mUseLichModel = !mLichModel.Parts.empty() &&
        mLichModel.Mats.size() == mLichModel.Parts.size();

    for (int i = 0; i < SurvivalGame::MaxLiches; ++i)
    {
        ModelActor& actor = mLichActors[(size_t)i];

        if (mUseLichModel)
        {
            for (size_t p = 0; p < mLichModel.Parts.size(); ++p)
            {
                MeshGeometry* geo = mLichModel.Parts[p].Geometry.get();
                const bool glow = IsGlowPart(mLichModel.Parts[p]);
                RenderItem* item = AddRenderItem(
                    glow ? RenderLayer::FxOpaque : RenderLayer::Opaque,
                    mLichModel.Mats[p], geo, geo->DrawArgs["model"], false);
                if (glow)
                {
                    item->FxType = 5;
                    item->FxParams = XMFLOAT4(1.6f, 0.47f * (float)p, 0.0f, 0.0f);
                }
                actor.Parts.push_back(item);
            }
        }
        else
        {
            Material* robe = mMaterials["ghostBody"].get();
            Material* dark = mMaterials["ghostHood"].get();
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, robe, shapeGeo,
                                                shapeGeo->DrawArgs["cylinder"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, dark, shapeGeo,
                                                shapeGeo->DrawArgs["sphere"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, dark, shapeGeo,
                                                shapeGeo->DrawArgs["box"], false));
            actor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, robe, shapeGeo,
                                                shapeGeo->DrawArgs["sphere"], false));
        }

        for (int e = 0; e < 2; ++e)
        {
            actor.Eyes[e] = AddRenderItem(RenderLayer::FxOpaque, mMaterials["zombieEye"].get(),
                                          shapeGeo, shapeGeo->DrawArgs["sphere"], false);
            actor.Eyes[e]->FxType = 5;
            actor.Eyes[e]->FxParams = XMFLOAT4(2.0f, 0.71f + 0.09f * (float)e, 0.0f, 0.0f);
        }
    }
}

void LitShapesApp::BuildBoss()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();
    mBossActor = {};
    mBossCoreParts.clear();

    mUseBossModel = !mBossModel.Parts.empty() &&
        mBossModel.Mats.size() == mBossModel.Parts.size();

    if (mUseBossModel)
    {
        for (size_t p = 0; p < mBossModel.Parts.size(); ++p)
        {
            MeshGeometry* geo = mBossModel.Parts[p].Geometry.get();
            const bool glow = IsGlowPart(mBossModel.Parts[p]);
            RenderItem* item = AddRenderItem(
                glow ? RenderLayer::FxOpaque : RenderLayer::Opaque,
                glow ? mMaterials["bossCore1"].get() : mBossModel.Mats[p],
                geo, geo->DrawArgs["model"], false);
            if (glow)
            {
                item->FxType = 5;
                item->FxParams = XMFLOAT4(1.9f, 0.43f * (float)p, 0.0f, 0.0f);
                mBossCoreParts.push_back(item);
            }
            mBossActor.Parts.push_back(item);
        }
    }
    else
    {
        Material* bone = mMaterials["enemyBone"].get();
        Material* metal = mMaterials["stone"].get();
        mBossActor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, bone, shapeGeo,
                                                 shapeGeo->DrawArgs["box"], false));
        mBossActor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, bone, shapeGeo,
                                                 shapeGeo->DrawArgs["box"], false));
        mBossActor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, metal, shapeGeo,
                                                 shapeGeo->DrawArgs["box"], false));
        mBossActor.Parts.push_back(AddRenderItem(RenderLayer::Opaque, bone, shapeGeo,
                                                 shapeGeo->DrawArgs["box"], false));
        RenderItem* core = AddRenderItem(RenderLayer::FxOpaque,
                                         mMaterials["bossCore1"].get(), shapeGeo,
                                         shapeGeo->DrawArgs["sphere"], false);
        core->FxType = 5;
        core->FxParams = XMFLOAT4(2.0f, 0.37f, 0.0f, 0.0f);
        mBossCoreParts.push_back(core);
        mBossActor.Parts.push_back(core);
    }

    for (int e = 0; e < 2; ++e)
    {
        mBossActor.Eyes[e] = AddRenderItem(RenderLayer::FxOpaque,
                                           mMaterials["bossCore1"].get(), shapeGeo,
                                           shapeGeo->DrawArgs["sphere"], false);
        mBossActor.Eyes[e]->FxType = 5;
        mBossActor.Eyes[e]->FxParams = XMFLOAT4(2.6f, 0.57f + 0.07f * (float)e, 0.0f, 0.0f);
    }
}

void LitShapesApp::BuildPlayerGhost()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();

    mGhostBody = AddRenderItem(
        RenderLayer::Opaque, mMaterials["ghostBody"].get(), shapeGeo, shapeGeo->DrawArgs["cylinder"]);
    mGhostHood = AddRenderItem(
        RenderLayer::Opaque, mMaterials["ghostHood"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
    mGhostFace = AddRenderItem(
        RenderLayer::Opaque, mMaterials["ghostFace"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
    mGhostShoulders = AddRenderItem(
        RenderLayer::Opaque, mMaterials["ghostHood"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);

    mGhostLanternCore = AddRenderItem(
        RenderLayer::FxOpaque, mMaterials["eyeGlow"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
    mGhostLanternCore->FxType = 5;
    mGhostLanternCore->FxParams = XMFLOAT4(2.9f, 0.71f, 0.0f, 0.0f);

    mGhostLanternHalo = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["ghostAura"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
    mGhostLanternHalo->FxType = 1;
    mGhostLanternHalo->FxParams = XMFLOAT4(0.55f, 0.33f, 0.0f, 0.0f);

    for (int i = 0; i < 2; ++i)
    {
        mGhostEyes[i] = AddRenderItem(
            RenderLayer::FxOpaque, mMaterials["eyeGlow"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
        mGhostEyes[i]->FxType = 5;
        mGhostEyes[i]->FxParams = XMFLOAT4(2.6f, 0.17f + 0.31f * (float)i, 0.0f, 0.0f);
    }

    for (int i = 0; i < 3; ++i)
    {
        mGhostRags[i] = AddRenderItem(
            RenderLayer::Opaque, mMaterials["ghostBody"].get(), shapeGeo, shapeGeo->DrawArgs["box"]);
    }

    mGhostAura = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["ghostAura"].get(), shapeGeo, shapeGeo->DrawArgs["sphere"]);
    mGhostAura->FxType = 6;
    mGhostAura->FxParams = XMFLOAT4(0.34f, 0.41f, 0.0f, 0.0f);
}

void LitShapesApp::BuildEffectRenderPool()
{
    MeshGeometry* shapeGeo = mGeometries["shapeGeo"].get();

    for (int i = 0; i < SurvivalGame::MaxFireballs; ++i)
    {
        mFireballCores[i] = AddRenderItem(
            RenderLayer::FxOpaque, mMaterials["fireCore"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mFireballCores[i]->FxType = 0;
        mFireballCores[i]->FxParams = XMFLOAT4(1.15f, 0.37f * (float)i, 0.0f, 0.0f);

        mFireballHalos[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["fireHalo"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mFireballHalos[i]->FxType = 1;
        mFireballHalos[i]->FxParams = XMFLOAT4(1.0f, 0.29f * (float)i, 0.0f, 0.0f);
    }

    for (int i = 0; i < SurvivalGame::MaxBolts; ++i)
    {
        mBoltCores[i] = AddRenderItem(
            RenderLayer::FxOpaque, mMaterials["soulCore"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mBoltCores[i]->FxType = 0;
        mBoltCores[i]->FxParams = XMFLOAT4(1.15f, 0.11f * (float)i, 0.0f, 0.0f);

        mBoltHalos[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["soulHalo"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mBoltHalos[i]->FxType = 1;
        mBoltHalos[i]->FxParams = XMFLOAT4(0.95f, 0.17f * (float)i, 0.0f, 0.0f);
    }

    mSlashArc = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["soulTrail"].get(), shapeGeo,
        shapeGeo->DrawArgs["quad"], false);
    mSlashArc->FxType = 8;
    mSlashArc->FxParams = XMFLOAT4(1.5f, 0.41f, 0.0f, 0.0f);

    mShieldArc = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["soulHalo"].get(), shapeGeo,
        shapeGeo->DrawArgs["quad"], false);
    mShieldArc->FxType = 9;
    mShieldArc->FxParams = XMFLOAT4(1.0f, 0.0f, 0.0f, 0.0f);

    mNovaRing = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["eyeGlow"].get(), shapeGeo,
        shapeGeo->DrawArgs["quad"], false);
    mNovaRing->FxType = 10;
    mNovaRing->FxParams = XMFLOAT4(1.0f, 0.0f, 0.0f, 0.0f);

    for (int i = 0; i < MaxTrailParticles; ++i)
    {
        mTrailItems[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["fireTrail"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mTrailItems[i]->FxType = 4;
        mTrailItems[i]->FxParams = XMFLOAT4(1.0f, (float)i * 0.071f, 0.0f, 0.0f);
        mTrailParticles[(size_t)i].Age = 1.0f;
        mTrailParticles[(size_t)i].Lifetime = 1.0f;
    }

    for (int i = 0; i < SurvivalGame::MaxEnemies; ++i)
    {
        mChargeItems[i] = AddRenderItem(
            RenderLayer::FxOpaque, mMaterials["chargeGlow"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mChargeItems[i]->FxType = 2;
        mChargeItems[i]->FxParams = XMFLOAT4(1.0f, 0.19f * (float)i, 0.0f, 0.0f);

        mTelegraphItems[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["telegraph"].get(), shapeGeo,
            shapeGeo->DrawArgs["quad"], false);
        mTelegraphItems[i]->FxType = 3;
        mTelegraphItems[i]->FxParams = XMFLOAT4(0.9f, 0.23f * (float)i, 0.0f, 0.0f);
    }

    for (int i = 0; i < SurvivalGame::MaxWardens; ++i)
    {
        mWardenTelegraphs[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["telegraph"].get(), shapeGeo,
            shapeGeo->DrawArgs["quad"], false);
        mWardenTelegraphs[i]->FxType = 11; // FX_LINE
        mWardenTelegraphs[i]->FxParams = XMFLOAT4(1.0f, 0.31f + 0.17f * (float)i, 0.0f, 0.0f);
    }

    for (int i = 0; i < SurvivalGame::MaxHexes; ++i)
    {
        mHexItems[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["hexZone"].get(), shapeGeo,
            shapeGeo->DrawArgs["quad"], false);
        mHexItems[i]->FxType = 12; // FX_HEX
        mHexItems[i]->FxParams = XMFLOAT4(1.0f, 0.19f * (float)i, 0.0f, 0.0f);
    }

    for (int i = 0; i < SurvivalGame::MaxPickups; ++i)
    {
        mPickupCores[i] = AddRenderItem(
            RenderLayer::FxOpaque, mMaterials["soulCore"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mPickupCores[i]->FxType = 5; // FX_EYE glow
        mPickupCores[i]->FxParams = XMFLOAT4(1.7f, 0.13f * (float)i, 0.0f, 0.0f);

        mPickupHalos[i] = AddRenderItem(
            RenderLayer::FxAdditive, mMaterials["soulHalo"].get(), shapeGeo,
            shapeGeo->DrawArgs["sphere"], false);
        mPickupHalos[i]->FxType = 1; // FX_FIRE_HALO rim
        mPickupHalos[i]->FxParams = XMFLOAT4(0.85f, 0.17f * (float)i, 0.0f, 0.0f);
    }

    mBossTelegraph = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["telegraph"].get(), shapeGeo,
        shapeGeo->DrawArgs["quad"], false);
    mBossTelegraph->FxType = 11; // FX_LINE
    mBossTelegraph->FxParams = XMFLOAT4(1.3f, 0.77f, 0.0f, 0.0f);

    mBossNovaRing = AddRenderItem(
        RenderLayer::FxAdditive, mMaterials["bossCore2"].get(), shapeGeo,
        shapeGeo->DrawArgs["quad"], false);
    mBossNovaRing->FxType = 10; // FX_NOVA
    mBossNovaRing->FxParams = XMFLOAT4(2.2f, 0.83f, 0.0f, 0.0f);
}

bool LitShapesApp::AddModelInstance(const std::string& type, const XMMATRIX& world)
{
    auto it = mPropTypes.find(type);
    if (it == mPropTypes.end() || it->second.Mats.size() != it->second.Parts.size())
        return false;

    for (size_t i = 0; i < it->second.Parts.size(); ++i)
    {
        MeshGeometry* geo = it->second.Parts[i].Geometry.get();
        RenderItem* item = AddRenderItem(RenderLayer::Opaque, it->second.Mats[i], geo,
                                         geo->DrawArgs["model"]);
        StoreWorld(item, world);
    }
    return true;
}

RenderItem* LitShapesApp::AddRenderItem(RenderLayer layer, Material* mat, MeshGeometry* geo,
                                       SubmeshGeometry& drawArgs, bool visible)
{
    auto ritem = std::make_unique<RenderItem>();
    ritem->Mat = mat;
    ritem->Geo = geo;
    ritem->PrimitiveType = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    ritem->IndexCount = drawArgs.IndexCount;
    ritem->StartIndexLocation = drawArgs.StartIndexLocation;
    ritem->BaseVertexLocation = drawArgs.BaseVertexLocation;
    ritem->Visible = visible;
    ritem->FxType = mat != nullptr ? (uint32_t)mat->SurfaceType : 0;

    RenderItem* result = ritem.get();
    mAllRitems.push_back(std::move(ritem));
    mRitemLayer[(int)layer].push_back(result);
    return result;
}

void LitShapesApp::SyncGameToRenderItems(float dt)
{
    // Day/night is resolved once per frame; the sky, lights and fog all read it.
    mDaylight = mGame.GetDaylightFactor();
    const float azimuth = 0.25f * Pi +
        (mGame.GetDayTime() / SurvivalGame::DayCycleLength) * Pi;
    // Sun elevation: below the horizon at night (the moon then shows opposite),
    // high enough at noon to be seen when the camera looks toward the horizon.
    const float elevation = XMConvertToRadians(-12.0f + 34.0f * mDaylight);
    mToSun = XMFLOAT3(std::cos(elevation) * std::sin(azimuth),
                      std::sin(elevation),
                      std::cos(elevation) * std::cos(azimuth));

    UpdateSkyVisuals();
    UpdatePlayerVisuals(dt);
    UpdateEnemyVisuals();
    UpdateZombieVisuals(dt);
    UpdateWardenVisuals(dt);
    UpdateLichVisuals(dt);
    UpdateBossVisuals(dt);
    UpdateHexVisuals();
    UpdatePickupVisuals();
    UpdateFireballVisuals();
    UpdateBoltVisuals();
    UpdatePylonVisuals();
    UpdateSlashVisual();
    UpdateDefenseVisuals();
    // Let existing sparks finish dissipating after death/victory instead of
    // freezing mid-air with the simulation (P9).
    UpdateTrailParticles(mGame.GetState() == SurvivalGame::RunState::Paused ? 0.0f : dt);
    BuildSkullInstances();
}

void LitShapesApp::UpdateSkyVisuals()
{
    if (mSkyDome == nullptr)
        return;

    const SurvivalGame::Player player = mGame.GetPlayerRender();
    StoreWorld(mSkyDome, XMMatrixScaling(220.0f, 220.0f, 220.0f) *
                          XMMatrixTranslation(player.X, 0.0f, player.Z));
    mSkyDome->FxParams = XMFLOAT4(mToSun.x, mToSun.y, mToSun.z, mDaylight);
}

void LitShapesApp::UpdatePlayerVisuals(float dt)
{
    const SurvivalGame::Player player = mGame.GetPlayerRender();
    const float bob = 0.055f * std::sin(mVisualTime * 2.2f);
    const float yaw = player.Yaw;
    const float px = player.X;
    const float pz = player.Z;

    // The floating soul flame follows both the knight and the fallback ghost.
    {
        const float sway = 0.03f * std::sin(mVisualTime * 1.8f);
        const float localX = 0.50f + sway;
        const float localZ = -0.10f;
        const float cosYaw = std::cos(yaw);
        const float sinYaw = std::sin(yaw);
        mGhostLanternPos = XMFLOAT3(
            px + localX * cosYaw + localZ * sinYaw,
            1.28f + bob * 0.7f,
            pz - localX * sinYaw + localZ * cosYaw);

        XMMATRIX lanternWorld =
            XMMatrixScaling(0.09f, 0.12f, 0.09f) *
            XMMatrixTranslation(mGhostLanternPos.x, mGhostLanternPos.y, mGhostLanternPos.z);
        StoreWorld(mGhostLanternCore, lanternWorld);

        XMMATRIX lanternHaloWorld =
            XMMatrixScaling(0.22f, 0.22f, 0.22f) *
            XMMatrixTranslation(mGhostLanternPos.x, mGhostLanternPos.y, mGhostLanternPos.z);
        StoreWorld(mGhostLanternHalo, lanternHaloWorld);
        mGhostLanternHalo->FxParams.x = 0.34f + 0.06f * std::sin(mVisualTime * 4.0f);
    }

    if (mUseSkinnedPlayer)
    {
        UpdateSkinnedPlayerVisuals(player, dt);
        return;
    }

    if (mUseKnightModel)
    {
        UpdateKnightVisuals(player, dt);
        return;
    }

    // Softer ~3.5 Hz invulnerability pulse instead of a hard 10 Hz square wave.
    const float invulnPulse = 0.5f + 0.5f * std::sin(mVisualTime * 22.0f);
    const bool blink = mGame.GetInvulnerableRemaining() > 0.0f &&
                       !mGame.IsDashing() && invulnPulse > 0.55f;
    Material* bodyMaterial = blink ? mMaterials["ghostHit"].get() : mMaterials["ghostBody"].get();
    Material* hoodMaterial = blink ? mMaterials["ghostHit"].get() : mMaterials["ghostHood"].get();

    auto setPart = [&](RenderItem* item, const XMFLOAT3& localPos, const XMFLOAT3& scale,
                       float tiltZ, float localYaw)
    {
        XMMATRIX world =
            XMMatrixScaling(scale.x, scale.y, scale.z) *
            XMMatrixRotationZ(tiltZ) *
            XMMatrixRotationY(localYaw) *
            XMMatrixTranslation(localPos.x, localPos.y + bob, localPos.z) *
            XMMatrixRotationY(yaw) *
            XMMatrixTranslation(px, 0.0f, pz);
        StoreWorld(item, world);
    };

    mGhostBody->Mat = bodyMaterial;
    mGhostHood->Mat = hoodMaterial;
    mGhostShoulders->Mat = hoodMaterial;
    mGhostFace->Mat = mMaterials["ghostFace"].get();

    setPart(mGhostBody, XMFLOAT3(0.0f, 1.02f, 0.0f), XMFLOAT3(0.58f, 0.68f, 0.46f), 0.0f, 0.0f);
    setPart(mGhostShoulders, XMFLOAT3(0.0f, 1.57f, 0.0f), XMFLOAT3(0.76f, 0.24f, 0.56f), 0.0f, 0.0f);
    setPart(mGhostHood, XMFLOAT3(0.0f, 1.90f, 0.0f), XMFLOAT3(0.54f, 0.55f, 0.52f), 0.0f, 0.0f);
    setPart(mGhostFace, XMFLOAT3(0.0f, 1.85f, 0.29f), XMFLOAT3(0.31f, 0.36f, 0.15f), 0.0f, 0.0f);

    setPart(mGhostEyes[0], XMFLOAT3(-0.068f, 1.88f, 0.375f),
            XMFLOAT3(0.065f, 0.085f, 0.040f), 0.0f, 0.0f);
    setPart(mGhostEyes[1], XMFLOAT3(0.068f, 1.88f, 0.375f),
            XMFLOAT3(0.065f, 0.085f, 0.040f), 0.0f, 0.0f);

    for (int i = 0; i < 3; ++i)
    {
        const float side = (i == 0) ? -1.0f : (i == 1 ? 1.0f : 0.0f);
        const float offsetX = side * 0.22f;
        const float offsetZ = (i == 2) ? -0.22f : 0.10f;
        const float sway = 0.10f * std::sin(mVisualTime * 2.8f + (float)i * 1.7f);
        mGhostRags[i]->Mat = bodyMaterial;
        setPart(mGhostRags[i],
                XMFLOAT3(offsetX, 0.36f, offsetZ),
                XMFLOAT3(0.13f, 0.60f, 0.08f),
                side * 0.12f + sway, side * 0.14f);
    }

    XMMATRIX auraWorld =
        XMMatrixScaling(1.30f, 1.80f, 1.30f) *
        XMMatrixTranslation(px, 1.12f + bob, pz);
    StoreWorld(mGhostAura, auraWorld);
    mGhostAura->FxParams.x = 0.20f + 0.035f * std::sin(mVisualTime * 2.4f);
}

void LitShapesApp::UpdateKnightVisuals(const SurvivalGame::Player& player, float dt)
{
    const float speed = std::sqrt(player.VelX * player.VelX + player.VelZ * player.VelZ);
    const float moveT = Clampf(speed / SurvivalGame::PlayerSpeed, 0.0f, 1.0f);

    // Turn smoothing keeps the knight from snapping when the input direction flips.
    float deltaYaw = player.Yaw - mSmoothPlayerYaw;
    while (deltaYaw > Pi)
        deltaYaw -= TwoPi;
    while (deltaYaw < -Pi)
        deltaYaw += TwoPi;
    const float blend = 1.0f - std::exp(-12.0f * std::max(dt, 0.0f));
    mSmoothPlayerYaw += deltaYaw * blend;

    const float bobY = moveT * 0.045f * std::fabs(std::sin(mVisualTime * 9.0f)) +
                       (1.0f - moveT) * 0.020f * std::sin(mVisualTime * 2.2f);
    const float forwardLean = 0.06f * moveT;
    const float sideLean = Clampf(-deltaYaw * 0.6f, -0.06f, 0.06f);

    // A short procedural sword swing: the torso whips around and leans in while
    // the ground arc (FX_SLASH) sweeps across the same fan.
    const float swingT = mSwingTimer > 0.0f
        ? Clampf(1.0f - mSwingTimer / PlayerSwingDuration, 0.0f, 1.0f)
        : 0.0f;
    const float swingSweep = std::sin(swingT * Pi) * 0.95f;
    const float swingLean = std::sin(swingT * Pi) * 0.16f;

    const XMMATRIX world =
        XMMatrixRotationZ(sideLean) *
        XMMatrixRotationX(forwardLean + swingLean) *
        XMMatrixRotationY(mSmoothPlayerYaw + swingSweep) *
        XMMatrixTranslation(player.X, bobY, player.Z);

    const float invulnPulse = 0.5f + 0.5f * std::sin(mVisualTime * 22.0f);
    // Dash i-frames should read as a soul dash, not as taking damage.
    const bool blink = mGame.GetInvulnerableRemaining() > 0.0f &&
                       !mGame.IsDashing() && invulnPulse > 0.55f;
    Material* hitMaterial = mMaterials["playerHit"].get();

    for (size_t i = 0; i < mPlayerPartItems.size(); ++i)
    {
        mPlayerPartItems[i]->Mat = blink ? hitMaterial : mPlayerPartMats[i];
        StoreWorld(mPlayerPartItems[i], world);
    }
}

void LitShapesApp::UpdateSkinnedPlayerVisuals(const SurvivalGame::Player& player, float dt)
{
    const float animDt = (mGame.GetState() == SurvivalGame::RunState::Paused) ? 0.0f : dt;

    // Turn smoothing keeps the knight from snapping when the input direction flips.
    float deltaYaw = player.Yaw - mSmoothPlayerYaw;
    while (deltaYaw > Pi)
        deltaYaw -= TwoPi;
    while (deltaYaw < -Pi)
        deltaYaw += TwoPi;
    const float blend = 1.0f - std::exp(-12.0f * std::max(dt, 0.0f));
    mSmoothPlayerYaw += deltaYaw * blend;

    const float speed = std::sqrt(player.VelX * player.VelX + player.VelZ * player.VelZ);
    const float move01 = Clampf(speed / SurvivalGame::PlayerSpeed, 0.0f, 1.0f);

    // Advance every looping clip so blending stays continuous across states.
    auto advance = [&](float& time, const char* clip, float rate)
    {
        const float duration = mPlayerSkin.GetClipDuration(clip);
        if (duration <= 0.0f)
            return;
        time += animDt * rate;
        time = std::fmod(time, duration);
        if (time < 0.0f)
            time += duration;
    };

    advance(mPlayerAnim.IdleTime, "Idle", 1.0f);
    advance(mPlayerAnim.WalkTime, "Walk", Clampf(speed / 2.5f, 0.6f, 1.6f));
    advance(mPlayerAnim.RunTime, "Run", Clampf(speed / 8.0f, 0.7f, 1.4f));

    if (!mPlayerAnim.ActionClip.empty())
    {
        mPlayerAnim.ActionTime += animDt;
        if (mPlayerAnim.ActionTime >= mPlayerAnim.ActionDuration)
            mPlayerAnim.ActionClip.clear();
    }

    float walkWeight = 0.0f;
    float runWeight = 0.0f;
    if (move01 <= 0.5f)
    {
        walkWeight = move01 * 2.0f;
    }
    else
    {
        walkWeight = 2.0f - move01 * 2.0f;
        runWeight = move01 * 2.0f - 1.0f;
    }
    const float idleWeight = 1.0f - walkWeight - runWeight;

    float actionWeight = 0.0f;
    if (!mPlayerAnim.ActionClip.empty() && mPlayerAnim.ActionDuration > 0.0f)
    {
        const float fadeIn = Clampf(mPlayerAnim.ActionTime / 0.06f, 0.0f, 1.0f);
        const float fadeOut = Clampf(
            (mPlayerAnim.ActionDuration - mPlayerAnim.ActionTime) / 0.12f, 0.0f, 1.0f);
        actionWeight = std::min(fadeIn, fadeOut);
    }

    const float baseScale = 1.0f - actionWeight;
    std::vector<AnimationSample> samples;
    samples.reserve(4);
    if (idleWeight > 0.0f)
        samples.push_back({ "Idle", mPlayerAnim.IdleTime, idleWeight * baseScale });
    if (walkWeight > 0.0f)
        samples.push_back({ "Walk", mPlayerAnim.WalkTime, walkWeight * baseScale });
    if (runWeight > 0.0f)
        samples.push_back({ "Run", mPlayerAnim.RunTime, runWeight * baseScale });
    if (actionWeight > 0.0f)
        samples.push_back({ mPlayerAnim.ActionClip, mPlayerAnim.ActionTime, actionWeight });

    mPlayerSkin.GetFinalTransforms(samples, mPlayerBoneMats);

    SkinnedCB boneCB = {};
    const size_t boneCount = std::min<size_t>(mPlayerBoneMats.size(), 96);
    for (size_t i = 0; i < boneCount; ++i)
        boneCB.gBoneTransforms[i] = mPlayerBoneMats[i];
    mPlayerBonesCB = mLinearAllocator->AllocateConstant(boneCB);

    const float invulnPulse = 0.5f + 0.5f * std::sin(mVisualTime * 22.0f);
    // Dash i-frames should read as a soul dash, not as taking damage.
    const bool blink = mGame.GetInvulnerableRemaining() > 0.0f &&
                       !mGame.IsDashing() && invulnPulse > 0.55f;
    Material* hitMaterial = mMaterials["playerHit"].get();

    // The clips animate in place; the simulation owns ground position and yaw.
    const XMMATRIX world =
        XMMatrixRotationY(mSmoothPlayerYaw) *
        XMMatrixTranslation(player.X, 0.0f, player.Z);

    for (size_t i = 0; i < mPlayerPartItems.size(); ++i)
    {
        mPlayerPartItems[i]->Mat = blink ? hitMaterial : mPlayerPartMats[i];
        StoreWorld(mPlayerPartItems[i], world);
    }
}

void LitShapesApp::TriggerPlayerAction(const std::string& clipName)
{
    if (!mUseSkinnedPlayer || !mPlayerSkin.HasClip(clipName))
        return;

    auto priority = [](const std::string& name) -> int
    {
        if (name == "Hit")
            return 3;
        if (name == "Attack")
            return 2;
        if (name == "Cast")
            return 1;
        return 0;
    };

    if (!mPlayerAnim.ActionClip.empty())
    {
        // Hit reactions always interrupt; other actions never downgrade.
        if (clipName != "Hit" && priority(clipName) <= priority(mPlayerAnim.ActionClip))
            return;
    }

    mPlayerAnim.ActionClip = clipName;
    mPlayerAnim.ActionTime = 0.0f;
    mPlayerAnim.ActionDuration = mPlayerSkin.GetClipDuration(clipName);
    if (mPlayerAnim.ActionDuration <= 0.0f)
        mPlayerAnim.ActionClip.clear();
}

void LitShapesApp::ResetPlayerAnimation()
{
    mPlayerAnim = PlayerAnimState{};
}

void LitShapesApp::UpdateEnemyVisuals()
{
    for (int i = 0; i < SurvivalGame::MaxEnemies; ++i)
    {
        const SurvivalGame::Enemy enemy = mGame.GetEnemyRender(i);
        const bool charging = enemy.Active &&
            enemy.Phase == SurvivalGame::EnemyPhase::Windup;

        mChargeItems[i]->Visible = charging;
        mTelegraphItems[i]->Visible = charging;
        if (!charging)
            continue;

        const float forwardX = -std::sin(enemy.Yaw);
        const float forwardZ = -std::cos(enemy.Yaw);
        const float chargeScale = 0.32f + 0.30f * enemy.ChargeProgress;

        XMMATRIX chargeWorld =
            XMMatrixScaling(chargeScale, chargeScale, chargeScale) *
            XMMatrixTranslation(enemy.X + forwardX * 0.95f, 1.23f, enemy.Z + forwardZ * 0.95f);
        StoreWorld(mChargeItems[i], chargeWorld);

        // A finished charge can wait for the global fire interval. Pulse it so the
        // player reads "about to fire" instead of "stuck at full charge".
        const float readyPulse = (enemy.ChargeProgress >= 1.0f)
            ? 0.85f + 0.55f * (0.5f + 0.5f * std::sin(mVisualTime * 26.0f))
            : 1.0f;
        mChargeItems[i]->FxParams.x = readyPulse;
        mChargeItems[i]->FxParams.z = enemy.ChargeProgress;

        XMMATRIX telegraphWorld =
            XMMatrixScaling(4.6f, 4.6f, 1.0f) *
            XMMatrixRotationX(XM_PIDIV2) *
            XMMatrixTranslation(enemy.AimX, 0.018f, enemy.AimZ);
        StoreWorld(mTelegraphItems[i], telegraphWorld);
        mTelegraphItems[i]->FxParams.x = 0.9f * readyPulse;
        mTelegraphItems[i]->FxParams.z = enemy.ChargeProgress;
    }
}

void LitShapesApp::UpdateZombieVisuals(float dt)
{
    const int activeCount = mGame.GetActiveZombieCount();

    for (int i = 0; i < SurvivalGame::MaxZombies; ++i)
    {
        ZombieActor& actor = mZombieActors[(size_t)i];
        const SurvivalGame::Zombie zombie = mGame.GetZombieRender(i);
        const bool active = i < activeCount && zombie.Active;

        auto hideActor = [&]()
        {
            for (RenderItem* item : actor.Parts)
                item->Visible = false;
            for (int e = 0; e < 2; ++e)
                actor.Eyes[e]->Visible = false;
        };

        auto placeBody = [&](const XMMATRIX& root)
        {
            if (mUseZombieModel)
            {
                for (RenderItem* item : actor.Parts)
                {
                    item->Visible = true;
                    StoreWorld(item, root);
                }
            }
            else
            {
                // Torso, head, left leg, right leg (primitive fallback layout).
                for (size_t p = 0; p < actor.Parts.size(); ++p)
                {
                    XMMATRIX local;
                    switch (p)
                    {
                    case 0:
                        local = XMMatrixScaling(0.42f, 0.55f, 0.30f) *
                                XMMatrixTranslation(0.0f, 1.10f, 0.0f);
                        break;
                    case 1:
                        local = XMMatrixScaling(0.22f, 0.24f, 0.22f) *
                                XMMatrixTranslation(0.0f, 1.55f, 0.10f);
                        break;
                    case 2:
                        local = XMMatrixScaling(0.14f, 0.62f, 0.16f) *
                                XMMatrixTranslation(-0.12f, 0.32f, 0.0f);
                        break;
                    default:
                        local = XMMatrixScaling(0.14f, 0.62f, 0.16f) *
                                XMMatrixTranslation(0.12f, 0.32f, 0.0f);
                        break;
                    }
                    actor.Parts[p]->Visible = true;
                    StoreWorld(actor.Parts[p], local * root);
                }
            }
        };

        if (!active)
        {
            if (actor.DeathTimer <= 0.0f)
            {
                hideActor();
                continue;
            }

            // Reverse of the rise-out-of-the-ground spawn animation: the body
            // sinks back under the soil while its eyes go dark.
            actor.DeathTimer = std::max(0.0f, actor.DeathTimer - dt);
            const float progress = 1.0f - actor.DeathTimer;
            const float sink = -1.7f * SmoothStep01(progress);

            const XMMATRIX root =
                XMMatrixRotationZ(0.20f * progress) *
                XMMatrixRotationX(0.12f + 0.45f * progress) *
                XMMatrixRotationY(actor.DeathYaw) *
                XMMatrixTranslation(actor.DeathX, sink, actor.DeathZ);
            placeBody(root);

            const float eyeLocalX[2] = { -0.052f, 0.052f };
            for (int e = 0; e < 2; ++e)
            {
                RenderItem* eye = actor.Eyes[e];
                if (progress >= 0.8f)
                {
                    eye->Visible = false;
                    continue;
                }

                XMMATRIX eyeWorld =
                    XMMatrixScaling(0.070f, 0.048f, 0.048f) *
                    XMMatrixTranslation(eyeLocalX[e], 1.462f, 0.372f) *
                    root;
                eye->Visible = true;
                StoreWorld(eye, eyeWorld);
                eye->FxParams.x = 2.2f * (1.0f - progress);
            }
            continue;
        }

        actor.DeathTimer = 0.0f;

        // The risen claw their way up out of the soil during the spawn phase.
        float rise = 0.0f;
        if (zombie.Phase == SurvivalGame::ZombiePhase::Spawning)
        {
            const float t = Clampf(zombie.SpawnTimer / SurvivalGame::ZombieSpawnTime,
                                   0.0f, 1.0f);
            rise = -1.7f * (1.0f - SmoothStep01(t));
        }

        float deltaYaw = zombie.Yaw - actor.SmoothYaw;
        while (deltaYaw > Pi)
            deltaYaw -= TwoPi;
        while (deltaYaw < -Pi)
            deltaYaw += TwoPi;
        actor.SmoothYaw += deltaYaw * (1.0f - std::exp(-10.0f * std::max(dt, 0.0f)));

        const float speed = std::sqrt(zombie.VelX * zombie.VelX + zombie.VelZ * zombie.VelZ);
        const float walkT = Clampf(speed / 4.0f, 0.0f, 1.0f);
        const float bob = walkT * 0.05f * std::fabs(std::sin(mVisualTime * 6.0f + (float)i * 2.0f)) +
                          (1.0f - walkT) * 0.012f * std::sin(mVisualTime * 2.0f + (float)i);
        const float tilt = 0.06f * std::sin(mVisualTime * 7.0f + (float)i * 1.7f) * walkT;

        const XMMATRIX root =
            XMMatrixRotationZ(tilt) *
            XMMatrixRotationX(0.12f) *
            XMMatrixRotationY(actor.SmoothYaw) *
            XMMatrixTranslation(zombie.X, rise + bob, zombie.Z);

        placeBody(root);

        // Glowing eyes sit on the (hunched) face, slightly proud of the skull.
        const float eyeLocalX[2] = { -0.052f, 0.052f };
        const float flash = zombie.HitFlash > 0.0f
            ? zombie.HitFlash / 0.15f
            : 0.0f;
        for (int e = 0; e < 2; ++e)
        {
            XMMATRIX eyeWorld =
                XMMatrixScaling(0.070f, 0.048f, 0.048f) *
                XMMatrixTranslation(eyeLocalX[e], 1.462f, 0.372f) *
                root;
            RenderItem* eye = actor.Eyes[e];
            eye->Visible = true;
            StoreWorld(eye, eyeWorld);
            eye->FxParams.x = 2.2f + 7.0f * flash;
        }
    }
}

void LitShapesApp::UpdateWardenVisuals(float dt)
{
    const int activeCount = mGame.GetActiveWardenCount();

    for (int i = 0; i < SurvivalGame::MaxWardens; ++i)
    {
        ModelActor& actor = mWardenActors[(size_t)i];
        const SurvivalGame::Warden warden = mGame.GetWardenRender(i);
        const bool active = i < activeCount && warden.Active;

        auto hideActor = [&]()
        {
            for (RenderItem* item : actor.Parts)
                item->Visible = false;
            for (int e = 0; e < 2; ++e)
                actor.Eyes[e]->Visible = false;
        };

        auto placeBody = [&](const XMMATRIX& root)
        {
            if (mUseWardenModel)
            {
                for (RenderItem* item : actor.Parts)
                {
                    item->Visible = true;
                    StoreWorld(item, root);
                }
            }
            else
            {
                for (size_t p = 0; p < actor.Parts.size(); ++p)
                {
                    XMMATRIX local;
                    switch (p)
                    {
                    case 0:
                        local = XMMatrixScaling(0.95f, 1.50f, 0.60f) *
                                XMMatrixTranslation(0.0f, 1.75f, 0.0f);
                        break;
                    case 1:
                        local = XMMatrixScaling(0.50f, 0.55f, 0.50f) *
                                XMMatrixTranslation(0.0f, 3.05f, 0.0f);
                        break;
                    case 2:
                        local = XMMatrixScaling(0.10f, 2.40f, 0.10f) *
                                XMMatrixTranslation(0.80f, 1.35f, 0.0f);
                        break;
                    default:
                        local = XMMatrixScaling(1.05f, 1.00f, 0.75f) *
                                XMMatrixTranslation(0.0f, 0.55f, 0.0f);
                        break;
                    }
                    actor.Parts[p]->Visible = true;
                    StoreWorld(actor.Parts[p], local * root);
                }
            }
        };

        // Ground telegraph: a stretched quad along the locked charge line.
        RenderItem* telegraph = mWardenTelegraphs[i];
        const bool warning = active &&
            (warden.Phase == SurvivalGame::WardenPhase::Windup ||
             warden.Phase == SurvivalGame::WardenPhase::Charge);
        telegraph->Visible = warning;
        if (warning)
        {
            constexpr float length = 13.0f;
            const float dirX = warden.ChargeDirX;
            const float dirZ = warden.ChargeDirZ;
            const float yaw = std::atan2(dirX, dirZ);
            StoreWorld(telegraph,
                       XMMatrixScaling(1.7f, length, 1.0f) *
                       XMMatrixRotationX(XM_PIDIV2) *
                       XMMatrixRotationY(yaw) *
                       XMMatrixTranslation(warden.X + dirX * (length * 0.5f), 0.025f,
                                           warden.Z + dirZ * (length * 0.5f)));
            const bool charging = warden.Phase == SurvivalGame::WardenPhase::Charge;
            telegraph->FxParams.x = charging ? 1.35f : 0.9f;
            telegraph->FxParams.z = charging ? 1.0f
                : Clampf(warden.PhaseTimer / SurvivalGame::WardenWindupTime,
                         0.0f, 1.0f);
        }

        if (!active)
        {
            if (actor.DeathTimer <= 0.0f)
            {
                hideActor();
                continue;
            }

            actor.DeathTimer = std::max(0.0f, actor.DeathTimer - dt);
            const float progress = 1.0f - actor.DeathTimer;
            const float sink = -2.4f * SmoothStep01(progress);

            const XMMATRIX root =
                XMMatrixRotationZ(0.18f * progress) *
                XMMatrixRotationX(0.10f + 0.40f * progress) *
                XMMatrixRotationY(actor.DeathYaw) *
                XMMatrixTranslation(actor.DeathX, sink, actor.DeathZ);
            placeBody(root);
            for (int e = 0; e < 2; ++e)
                actor.Eyes[e]->Visible = false;
            continue;
        }

        actor.DeathTimer = 0.0f;

        float rise = 0.0f;
        if (warden.Phase == SurvivalGame::WardenPhase::Spawning)
        {
            const float t = Clampf(warden.SpawnTimer / SurvivalGame::WardenSpawnTime,
                                   0.0f, 1.0f);
            rise = -2.4f * (1.0f - SmoothStep01(t));
        }

        float deltaYaw = warden.Yaw - actor.SmoothYaw;
        while (deltaYaw > Pi)
            deltaYaw -= TwoPi;
        while (deltaYaw < -Pi)
            deltaYaw += TwoPi;
        actor.SmoothYaw += deltaYaw * (1.0f - std::exp(-9.0f * std::max(dt, 0.0f)));

        const float speed = std::sqrt(warden.VelX * warden.VelX + warden.VelZ * warden.VelZ);
        const float walkT = Clampf(speed / SurvivalGame::WardenStalkSpeed, 0.0f, 1.0f);
        const float bob = walkT * 0.06f * std::fabs(std::sin(mVisualTime * 5.0f + (float)i * 1.9f));
        const float lean = warden.Phase == SurvivalGame::WardenPhase::Charge ? 0.32f
                          : (warden.Phase == SurvivalGame::WardenPhase::Windup ? 0.18f : 0.06f);

        const XMMATRIX root =
            XMMatrixRotationX(lean) *
            XMMatrixRotationY(actor.SmoothYaw) *
            XMMatrixTranslation(warden.X, rise + bob, warden.Z);
        placeBody(root);

        const float flash = warden.HitFlash > 0.0f ? warden.HitFlash / 0.15f : 0.0f;
        const float chargeGlow =
            (warden.Phase == SurvivalGame::WardenPhase::Windup ||
             warden.Phase == SurvivalGame::WardenPhase::Charge) ? 1.8f : 0.0f;
        for (int e = 0; e < 2; ++e)
        {
            XMMATRIX eyeWorld =
                XMMatrixScaling(0.095f, 0.060f, 0.050f) *
                XMMatrixTranslation(-0.13f + 0.26f * (float)e, 3.03f, 0.27f) *
                root;
            RenderItem* eye = actor.Eyes[e];
            eye->Visible = true;
            StoreWorld(eye, eyeWorld);
            eye->FxParams.x = 2.4f + chargeGlow + 6.0f * flash;
        }
    }
}

void LitShapesApp::UpdateLichVisuals(float dt)
{
    const int activeCount = mGame.GetActiveLichCount();

    for (int i = 0; i < SurvivalGame::MaxLiches; ++i)
    {
        ModelActor& actor = mLichActors[(size_t)i];
        const SurvivalGame::Lich lich = mGame.GetLichRender(i);
        const bool active = i < activeCount && lich.Active;

        auto hideActor = [&]()
        {
            for (RenderItem* item : actor.Parts)
                item->Visible = false;
            for (int e = 0; e < 2; ++e)
                actor.Eyes[e]->Visible = false;
        };

        auto placeBody = [&](const XMMATRIX& root)
        {
            if (mUseLichModel)
            {
                for (RenderItem* item : actor.Parts)
                {
                    item->Visible = true;
                    StoreWorld(item, root);
                }
            }
            else
            {
                for (size_t p = 0; p < actor.Parts.size(); ++p)
                {
                    XMMATRIX local;
                    switch (p)
                    {
                    case 0:
                        local = XMMatrixScaling(0.35f, 1.60f, 0.35f) *
                                XMMatrixTranslation(0.0f, 0.80f, 0.0f);
                        break;
                    case 1:
                        local = XMMatrixScaling(0.28f, 0.25f, 0.28f) *
                                XMMatrixTranslation(0.0f, 1.90f, 0.0f);
                        break;
                    case 2:
                        local = XMMatrixScaling(0.06f, 1.90f, 0.06f) *
                                XMMatrixTranslation(0.45f, 1.00f, 0.10f);
                        break;
                    default:
                        local = XMMatrixScaling(0.16f, 0.16f, 0.16f) *
                                XMMatrixTranslation(0.45f, 2.05f, 0.10f);
                        break;
                    }
                    actor.Parts[p]->Visible = true;
                    StoreWorld(actor.Parts[p], local * root);
                }
            }
        };

        if (!active)
        {
            if (actor.DeathTimer <= 0.0f)
            {
                hideActor();
                continue;
            }

            actor.DeathTimer = std::max(0.0f, actor.DeathTimer - dt);
            const float progress = 1.0f - actor.DeathTimer;
            const float sink = -2.2f * SmoothStep01(progress);

            const XMMATRIX root =
                XMMatrixRotationZ(0.22f * progress) *
                XMMatrixRotationX(0.35f * progress) *
                XMMatrixRotationY(actor.DeathYaw) *
                XMMatrixTranslation(actor.DeathX, 0.45f + sink, actor.DeathZ);
            placeBody(root);
            for (int e = 0; e < 2; ++e)
                actor.Eyes[e]->Visible = false;
            continue;
        }

        actor.DeathTimer = 0.0f;

        float rise = 0.0f;
        if (lich.Phase == SurvivalGame::LichPhase::Spawning)
        {
            const float t = Clampf(lich.SpawnTimer / SurvivalGame::LichSpawnTime,
                                   0.0f, 1.0f);
            rise = -2.2f * (1.0f - SmoothStep01(t));
        }

        float deltaYaw = lich.Yaw - actor.SmoothYaw;
        while (deltaYaw > Pi)
            deltaYaw -= TwoPi;
        while (deltaYaw < -Pi)
            deltaYaw += TwoPi;
        actor.SmoothYaw += deltaYaw * (1.0f - std::exp(-8.0f * std::max(dt, 0.0f)));

        const float hover = 0.45f + 0.06f * std::sin(mVisualTime * 1.7f + (float)i * 2.3f);
        const float sway = 0.035f * std::sin(mVisualTime * 1.3f + (float)i);

        const XMMATRIX root =
            XMMatrixRotationZ(sway) *
            XMMatrixRotationY(actor.SmoothYaw) *
            XMMatrixTranslation(lich.X, hover + rise, lich.Z);
        placeBody(root);

        const float flash = lich.HitFlash > 0.0f ? lich.HitFlash / 0.15f : 0.0f;
        for (int e = 0; e < 2; ++e)
        {
            XMMATRIX eyeWorld =
                XMMatrixScaling(0.060f, 0.046f, 0.040f) *
                XMMatrixTranslation(-0.085f + 0.17f * (float)e, 2.02f, 0.22f) *
                root;
            RenderItem* eye = actor.Eyes[e];
            eye->Visible = true;
            StoreWorld(eye, eyeWorld);
            eye->FxParams.x = 2.0f + 6.0f * flash;
        }
    }
}

void LitShapesApp::UpdateBossVisuals(float dt)
{
    const SurvivalGame::Boss boss = mGame.GetBossRender();
    const bool active = boss.Active;

    const bool chargeWarn = active &&
        (boss.State == SurvivalGame::BossState::ChargeWindup ||
         boss.State == SurvivalGame::BossState::Charge);
    mBossTelegraph->Visible = chargeWarn;
    if (chargeWarn)
    {
        constexpr float length = 12.0f;
        const float dirX = boss.ChargeDirX;
        const float dirZ = boss.ChargeDirZ;
        const float yaw = std::atan2(dirX, dirZ);
        StoreWorld(mBossTelegraph,
                   XMMatrixScaling(2.6f, length, 1.0f) *
                   XMMatrixRotationX(XM_PIDIV2) *
                   XMMatrixRotationY(yaw) *
                   XMMatrixTranslation(boss.X + dirX * (length * 0.5f), 0.030f,
                                       boss.Z + dirZ * (length * 0.5f)));
        const bool charging = boss.State == SurvivalGame::BossState::Charge;
        mBossTelegraph->FxParams.x = charging ? 1.6f : 1.1f;
        mBossTelegraph->FxParams.z = charging ? 1.0f
            : Clampf(boss.StateTimer / SurvivalGame::BossChargeWindup, 0.0f, 1.0f);
    }

    if (mBossNovaTimer > 0.0f)
    {
        mBossNovaTimer = std::max(0.0f, mBossNovaTimer - dt);
        const float progress = Clampf(1.0f - mBossNovaTimer / 0.80f, 0.0f, 1.0f);
        const float radius = 2.0f +
            progress * (SurvivalGame::BossNovaRadius - 2.0f);
        mBossNovaRing->Visible = true;
        StoreWorld(mBossNovaRing,
                   XMMatrixScaling(radius * 2.0f, radius * 2.0f, 1.0f) *
                   XMMatrixRotationX(XM_PIDIV2) *
                   XMMatrixTranslation(mBossNovaX, 0.045f, mBossNovaZ));
        mBossNovaRing->FxParams.x = 2.4f * (1.0f - progress);
        mBossNovaRing->FxParams.z = progress;
    }
    else
    {
        mBossNovaRing->Visible = false;
    }

    auto hideActor = [&]()
    {
        for (RenderItem* item : mBossActor.Parts)
            item->Visible = false;
        for (int e = 0; e < 2; ++e)
            mBossActor.Eyes[e]->Visible = false;
    };

    auto placeBody = [&](const XMMATRIX& root)
    {
        if (mUseBossModel)
        {
            for (RenderItem* item : mBossActor.Parts)
            {
                item->Visible = true;
                StoreWorld(item, root);
            }
            return;
        }

        for (size_t p = 0; p < mBossActor.Parts.size(); ++p)
        {
            XMMATRIX local;
            switch (p)
            {
            case 0:
                local = XMMatrixScaling(2.20f, 2.40f, 1.10f) *
                        XMMatrixTranslation(0.0f, 2.10f, 0.0f);
                break;
            case 1:
                local = XMMatrixScaling(1.00f, 0.90f, 0.90f) *
                        XMMatrixTranslation(0.0f, 3.80f, 0.0f);
                break;
            case 2:
                local = XMMatrixScaling(1.30f, 0.50f, 0.90f) *
                        XMMatrixTranslation(0.0f, 4.45f, 0.0f);
                break;
            case 3:
                local = XMMatrixScaling(1.40f, 0.80f, 0.90f) *
                        XMMatrixTranslation(0.0f, 0.70f, 0.0f);
                break;
            default:
                local = XMMatrixScaling(0.45f, 0.45f, 0.45f) *
                        XMMatrixTranslation(0.0f, 2.50f, 0.35f);
                break;
            }
            mBossActor.Parts[p]->Visible = true;
            StoreWorld(mBossActor.Parts[p], local * root);
        }
    };

    if (!active)
    {
        if (mBossActor.DeathTimer <= 0.0f)
        {
            hideActor();
            return;
        }

        mBossActor.DeathTimer = std::max(0.0f, mBossActor.DeathTimer - dt);
        const float progress = 1.0f - mBossActor.DeathTimer;
        const float sink = -4.0f * SmoothStep01(progress);

        const XMMATRIX root =
            XMMatrixRotationZ(0.25f * progress) *
            XMMatrixRotationX(0.30f + 0.55f * progress) *
            XMMatrixRotationY(mBossActor.DeathYaw) *
            XMMatrixTranslation(mBossActor.DeathX, sink, mBossActor.DeathZ);
        placeBody(root);
        for (int e = 0; e < 2; ++e)
            mBossActor.Eyes[e]->Visible = false;
        return;
    }

    mBossActor.DeathTimer = 0.0f;

    float deltaYaw = boss.Yaw - mBossActor.SmoothYaw;
    while (deltaYaw > Pi)
        deltaYaw -= TwoPi;
    while (deltaYaw < -Pi)
        deltaYaw += TwoPi;
    mBossActor.SmoothYaw += deltaYaw *
        (1.0f - std::exp(-6.0f * std::max(dt, 0.0f)));

    const float spawnT = Clampf(boss.SpawnTimer / 1.2f, 0.0f, 1.0f);
    const float rise = -3.4f * (1.0f - SmoothStep01(spawnT));
    const float bob = 0.05f * std::sin(mVisualTime * 1.8f);
    const float lean = boss.State == SurvivalGame::BossState::Charge ? 0.30f
                      : (boss.State == SurvivalGame::BossState::ChargeWindup ? 0.16f
                      : (boss.State == SurvivalGame::BossState::NovaWindup ? -0.10f : 0.04f));

    const XMMATRIX root =
        XMMatrixRotationX(lean) *
        XMMatrixRotationY(mBossActor.SmoothYaw) *
        XMMatrixTranslation(boss.X, rise + bob, boss.Z);

    Material* core = boss.Phase >= 3 ? mMaterials["bossCore3"].get()
                    : (boss.Phase == 2 ? mMaterials["bossCore2"].get()
                                       : mMaterials["bossCore1"].get());
    for (RenderItem* part : mBossCoreParts)
        part->Mat = core;

    placeBody(root);

    const float flash = boss.HitFlash > 0.0f ? boss.HitFlash / 0.15f : 0.0f;
    const float novaGlow = boss.State == SurvivalGame::BossState::NovaWindup ? 2.5f : 0.0f;
    for (int e = 0; e < 2; ++e)
    {
        XMMATRIX eyeWorld =
            XMMatrixScaling(0.16f, 0.09f, 0.07f) *
            XMMatrixTranslation(-0.24f + 0.48f * (float)e, 3.82f, 0.42f) *
            root;
        RenderItem* eye = mBossActor.Eyes[e];
        eye->Mat = core;
        eye->Visible = true;
        StoreWorld(eye, eyeWorld);
        eye->FxParams.x = 2.5f + novaGlow + 6.0f * flash;
    }
}

void LitShapesApp::UpdateHexVisuals()
{
    constexpr float totalLifetime = SurvivalGame::HexWarnTime + SurvivalGame::HexActiveTime;

    for (int i = 0; i < SurvivalGame::MaxHexes; ++i)
    {
        const SurvivalGame::HexZone& hex = mGame.GetHex(i);
        RenderItem* item = mHexItems[i];

        item->Visible = hex.Active;
        if (!hex.Active)
            continue;

        const float size = SurvivalGame::HexRadius * 2.0f;
        StoreWorld(item,
                   XMMatrixScaling(size, size, 1.0f) *
                   XMMatrixRotationX(XM_PIDIV2) *
                   XMMatrixTranslation(hex.X, 0.030f, hex.Z));

        const bool warning = hex.Age < SurvivalGame::HexWarnTime;
        item->FxParams.x = warning ? 0.90f : 1.30f;
        item->FxParams.z = Clampf(hex.Age / totalLifetime, 0.0f, 1.0f);
    }
}

void LitShapesApp::UpdatePickupVisuals()
{
    for (int i = 0; i < SurvivalGame::MaxPickups; ++i)
    {
        const SurvivalGame::Pickup pickup = mGame.GetPickup(i);
        RenderItem* core = mPickupCores[i];
        RenderItem* halo = mPickupHalos[i];

        bool visible = pickup.Active;
        if (visible && pickup.Age > SurvivalGame::PickupLifetime - 2.0f)
        {
            // Blink out during the last two seconds before it fades.
            const float blink = std::fmod(pickup.Age * 6.0f, 1.0f);
            visible = blink < 0.6f;
        }

        core->Visible = visible;
        halo->Visible = visible;
        if (!visible)
            continue;

        const float bob = 0.06f * std::sin(mVisualTime * 3.0f + (float)i * 1.3f);
        StoreWorld(core,
                   XMMatrixScaling(0.11f, 0.11f, 0.11f) *
                   XMMatrixTranslation(pickup.X, 0.55f + bob, pickup.Z));
        StoreWorld(halo,
                   XMMatrixScaling(0.30f, 0.30f, 0.30f) *
                   XMMatrixTranslation(pickup.X, 0.55f + bob, pickup.Z));

        core->FxParams.x = 1.6f + 0.35f * std::sin(mVisualTime * 5.0f + (float)i);
        halo->FxParams.x = 0.70f + 0.15f * std::sin(mVisualTime * 4.0f + (float)i);
    }
}

void LitShapesApp::UpdateFireballVisuals()
{
    for (int i = 0; i < SurvivalGame::MaxFireballs; ++i)
    {
        const SurvivalGame::Fireball fireball = mGame.GetFireballRender(i);
        RenderItem* core = mFireballCores[i];
        RenderItem* halo = mFireballHalos[i];

        core->Visible = fireball.Active;
        halo->Visible = fireball.Active;
        if (!fireball.Active)
            continue;

        // Lich ghost fire burns green, boss fire crimson; parried shots revert
        // to the default soul-fire look.
        Material* coreMat = mMaterials["fireCore"].get();
        Material* haloMat = mMaterials["fireHalo"].get();
        if (!fireball.Reflected && fireball.OwnerKind == 1)
        {
            coreMat = mMaterials["lichFire"].get();
            haloMat = mMaterials["lichHalo"].get();
        }
        else if (!fireball.Reflected && fireball.OwnerKind == 2)
        {
            coreMat = mMaterials["bossFire"].get();
            haloMat = mMaterials["bossHalo"].get();
        }
        core->Mat = coreMat;
        halo->Mat = haloMat;

        XMMATRIX coreWorld =
            XMMatrixScaling(0.55f, 0.55f, 0.55f) *
            XMMatrixTranslation(fireball.X, 1.10f, fireball.Z);
        StoreWorld(core, coreWorld);

        XMMATRIX haloWorld =
            XMMatrixScaling(1.35f, 1.35f, 1.35f) *
            XMMatrixTranslation(fireball.X, 1.10f, fireball.Z);
        StoreWorld(halo, haloWorld);
    }
}

void LitShapesApp::UpdateBoltVisuals()
{
    for (int i = 0; i < SurvivalGame::MaxBolts; ++i)
    {
        const SurvivalGame::Bolt bolt = mGame.GetBoltRender(i);
        RenderItem* core = mBoltCores[i];
        RenderItem* halo = mBoltHalos[i];

        core->Visible = bolt.Active;
        halo->Visible = bolt.Active;
        if (!bolt.Active)
            continue;

        StoreWorld(core, XMMatrixScaling(0.48f, 0.48f, 0.48f) *
                          XMMatrixTranslation(bolt.X, 1.02f, bolt.Z));
        StoreWorld(halo, XMMatrixScaling(1.05f, 1.05f, 1.05f) *
                          XMMatrixTranslation(bolt.X, 1.02f, bolt.Z));
    }
}

void LitShapesApp::UpdatePylonVisuals()
{
    const int pylonCount = mGame.GetPylonCount();

    for (int i = 0; i < SurvivalGame::MaxPylons; ++i)
    {
        PylonActor& actor = mPylonActors[(size_t)i];
        const SurvivalGame::Pylon& pylon = mGame.GetPylon(i);
        const bool inUse = i < pylonCount && pylon.InUse;
        const bool alive = inUse && pylon.Alive;

        for (RenderItem* item : actor.Parts)
            item->Visible = alive;

        if (actor.Crystal == nullptr || actor.Ring == nullptr || actor.Scorch == nullptr)
            continue;

        actor.Crystal->Visible = alive;
        actor.Ring->Visible = alive;
        actor.Scorch->Visible = inUse && !alive;

        if (!alive)
            continue;

        const float healthRatio = pylon.MaxHealth > 0
            ? Clampf((float)pylon.Health / (float)pylon.MaxHealth, 0.0f, 1.0f)
            : 0.0f;
        const float hitFlash = pylon.HitFlash > 0.0f
            ? pylon.HitFlash / 0.15f
            : 0.0f;
        const float guardFlash = Clampf(mPylonFlash[i] / 1.2f, 0.0f, 1.0f);

        const float crystalPulse = 0.9f + 1.4f * healthRatio +
                                   2.2f * hitFlash + 1.6f * guardFlash;
        actor.Crystal->FxParams.x = crystalPulse;
        StoreWorld(actor.Crystal,
                   XMMatrixScaling(0.30f + 0.05f * hitFlash,
                                   0.44f + 0.07f * hitFlash,
                                   0.30f + 0.05f * hitFlash) *
                   XMMatrixTranslation(pylon.X, 3.16f, pylon.Z));

        actor.Ring->FxParams.x = 0.55f + 0.35f * hitFlash + 0.5f * guardFlash;
        actor.Ring->FxParams.z = healthRatio;
        StoreWorld(actor.Ring,
                   XMMatrixScaling(5.4f, 5.4f, 1.0f) *
                   XMMatrixRotationX(XM_PIDIV2) *
                   XMMatrixTranslation(pylon.X, 0.020f, pylon.Z));
    }
}

void LitShapesApp::UpdateSlashVisual()
{
    if (mSlashArc == nullptr)
        return;

    const bool visible = mSwingTimer > 0.12f && mSwingTimer <= PlayerSwingDuration;
    mSlashArc->Visible = visible;
    if (!visible)
        return;

    const SurvivalGame::Player& player = mGame.GetPlayer();
    const float progress = Clampf(
        1.0f - (mSwingTimer - 0.12f) / (PlayerSwingDuration - 0.12f), 0.0f, 1.0f);

    StoreWorld(mSlashArc,
               XMMatrixScaling(5.0f, 5.0f, 1.0f) *
               XMMatrixRotationX(XM_PIDIV2) *
               XMMatrixRotationY(player.Yaw) *
               XMMatrixTranslation(player.X, 0.040f, player.Z));
    mSlashArc->FxParams.x = 1.5f * (1.0f - 0.35f * progress);
    mSlashArc->FxParams.z = progress;
}

void LitShapesApp::UpdateDefenseVisuals()
{
    const SurvivalGame::Player player = mGame.GetPlayerRender();

    if (mShieldArc != nullptr)
    {
        const bool blocking = mGame.IsBlocking();
        mShieldArc->Visible = blocking;
        if (blocking)
        {
            StoreWorld(mShieldArc,
                       XMMatrixScaling(2.9f, 2.4f, 1.0f) *
                       XMMatrixRotationY(player.Yaw) *
                       XMMatrixTranslation(player.X, 1.15f, player.Z));
            const float pulse = 0.85f + 0.15f * std::sin(mVisualTime * 16.0f);
            mShieldArc->FxParams.x = pulse;
            mShieldArc->FxParams.y = mGame.GetBlockCharge01();
        }
    }

    if (mNovaRing != nullptr)
    {
        if (mNovaTimer > 0.0f)
        {
            const float progress = Clampf(1.0f - mNovaTimer / 0.70f, 0.0f, 1.0f);
            const float radius = 3.0f + progress * (SurvivalGame::UltimateRadius - 3.0f);
            mNovaRing->Visible = true;
            StoreWorld(mNovaRing,
                       XMMatrixScaling(radius * 2.0f, radius * 2.0f, 1.0f) *
                       XMMatrixRotationX(XM_PIDIV2) *
                       XMMatrixTranslation(player.X, 0.05f, player.Z));
            mNovaRing->FxParams.x = 2.2f * (1.0f - progress);
            mNovaRing->FxParams.z = progress;
        }
        else
        {
            mNovaRing->Visible = false;
        }
    }
}

void LitShapesApp::EmitBurst(float x, float z, int count, Material* material, float y)
{
    for (int n = 0; n < count; ++n)
    {
        int slot = -1;
        for (int i = 0; i < MaxTrailParticles; ++i)
        {
            if (mTrailParticles[(size_t)i].Age >= mTrailParticles[(size_t)i].Lifetime)
            {
                slot = i;
                break;
            }
        }

        if (slot < 0)
            return;

        const float angle = MathHelper::RandF(0.0f, TwoPi);
        const float speed = MathHelper::RandF(2.0f, 5.0f);

        TrailParticle& particle = mTrailParticles[(size_t)slot];
        particle.Position = XMFLOAT3(
            x + MathHelper::RandF(-0.20f, 0.20f),
            y + MathHelper::RandF(-0.10f, 0.20f),
            z + MathHelper::RandF(-0.20f, 0.20f));
        particle.Velocity = XMFLOAT3(
            std::cos(angle) * speed,
            MathHelper::RandF(1.0f, 3.0f),
            std::sin(angle) * speed);
        particle.Age = 0.0f;
        particle.Lifetime = MathHelper::RandF(0.30f, 0.60f);
        particle.Size = MathHelper::RandF(0.12f, 0.24f);
        particle.Seed = MathHelper::RandF(0.0f, 1.0f);

        RenderItem* item = mTrailItems[slot];
        item->Mat = material != nullptr ? material : mMaterials["fireTrail"].get();
        item->FxParams.y = particle.Seed;
        item->Visible = true;
    }
}

void LitShapesApp::UpdateTrailParticles(float dt)
{
    for (int i = 0; i < MaxTrailParticles; ++i)
    {
        TrailParticle& particle = mTrailParticles[(size_t)i];
        RenderItem* item = mTrailItems[i];

        if (particle.Age < particle.Lifetime)
        {
            particle.Age += dt;
            particle.Position.x += particle.Velocity.x * dt;
            particle.Position.y += particle.Velocity.y * dt;
            particle.Position.z += particle.Velocity.z * dt;
            particle.Velocity.y -= 0.9f * dt;
        }

        if (particle.Age >= particle.Lifetime)
        {
            item->Visible = false;
            continue;
        }

        item->Visible = true;
        const float lifeT = Clampf(particle.Age / particle.Lifetime, 0.0f, 1.0f);
        const float scale = particle.Size * (1.0f - lifeT * 0.65f);
        XMMATRIX world =
            XMMatrixScaling(scale, scale, scale) *
            XMMatrixTranslation(particle.Position.x, particle.Position.y, particle.Position.z);
        StoreWorld(item, world);
        item->FxParams.x = (1.0f - lifeT) * 1.4f;
    }

    if (mGame.GetState() != SurvivalGame::RunState::Playing || dt <= 0.0f)
        return;

    // Soul-fire wake while dashing: cyan embers shed behind the knight.
    if (mGame.IsDashing())
    {
        const SurvivalGame::Player& player = mGame.GetPlayer();
        for (int n = 0; n < 3; ++n)
        {
            int slot = -1;
            for (int i = 0; i < MaxTrailParticles; ++i)
            {
                if (mTrailParticles[(size_t)i].Age >= mTrailParticles[(size_t)i].Lifetime)
                {
                    slot = i;
                    break;
                }
            }

            if (slot < 0)
                break;

            TrailParticle& particle = mTrailParticles[(size_t)slot];
            particle.Position = XMFLOAT3(
                player.X - player.DashDirX * 0.35f + MathHelper::RandF(-0.25f, 0.25f),
                MathHelper::RandF(0.30f, 1.10f),
                player.Z - player.DashDirZ * 0.35f + MathHelper::RandF(-0.25f, 0.25f));
            particle.Velocity = XMFLOAT3(
                -player.DashDirX * 3.0f + MathHelper::RandF(-1.4f, 1.4f),
                MathHelper::RandF(0.3f, 1.4f),
                -player.DashDirZ * 3.0f + MathHelper::RandF(-1.4f, 1.4f));
            particle.Age = 0.0f;
            particle.Lifetime = MathHelper::RandF(0.28f, 0.55f);
            particle.Size = MathHelper::RandF(0.10f, 0.18f);
            particle.Seed = MathHelper::RandF(0.0f, 1.0f);

            RenderItem* item = mTrailItems[slot];
            item->Mat = mMaterials["soulTrail"].get();
            item->FxParams.y = particle.Seed;
            item->Visible = true;
        }
    }

    // Cyan soul-fire wake behind every player bolt, sharing the particle pool.
    const int activeBolts = mGame.GetActiveBoltCount();
    if (activeBolts > 0)
    {
        mBoltTrailAccumulator += dt * 18.0f * (float)activeBolts;
        while (mBoltTrailAccumulator >= 1.0f)
        {
            mBoltTrailAccumulator -= 1.0f;

            int boltSlot = -1;
            for (int offset = 0; offset < SurvivalGame::MaxBolts; ++offset)
            {
                const int candidate = (mTrailBoltCursor + offset) % SurvivalGame::MaxBolts;
                if (mGame.GetBolt(candidate).Active)
                {
                    boltSlot = candidate;
                    mTrailBoltCursor = (candidate + 1) % SurvivalGame::MaxBolts;
                    break;
                }
            }

            if (boltSlot < 0)
                break;

            int particleSlot = -1;
            for (int i = 0; i < MaxTrailParticles; ++i)
            {
                if (mTrailParticles[(size_t)i].Age >= mTrailParticles[(size_t)i].Lifetime)
                {
                    particleSlot = i;
                    break;
                }
            }

            if (particleSlot < 0)
                break;

            const SurvivalGame::Bolt& bolt = mGame.GetBolt(boltSlot);
            TrailParticle& particle = mTrailParticles[(size_t)particleSlot];
            particle.Position = XMFLOAT3(
                bolt.X + MathHelper::RandF(-0.10f, 0.10f),
                1.02f + MathHelper::RandF(-0.10f, 0.12f),
                bolt.Z + MathHelper::RandF(-0.10f, 0.10f));
            particle.Velocity = XMFLOAT3(
                -bolt.VelX * 0.08f + MathHelper::RandF(-1.0f, 1.0f),
                MathHelper::RandF(0.0f, 0.5f),
                -bolt.VelZ * 0.08f + MathHelper::RandF(-1.0f, 1.0f));
            particle.Age = 0.0f;
            particle.Lifetime = MathHelper::RandF(0.25f, 0.55f);
            particle.Size = MathHelper::RandF(0.08f, 0.16f);
            particle.Seed = MathHelper::RandF(0.0f, 1.0f);

            mTrailItems[particleSlot]->Mat = mMaterials["soulTrail"].get();
            mTrailItems[particleSlot]->FxParams.y = particle.Seed;
            mTrailItems[particleSlot]->Visible = true;
        }
    }
    else
    {
        mBoltTrailAccumulator = 0.0f;
    }

    const int activeFireballs = mGame.GetActiveFireballCount();
    if (activeFireballs <= 0)
    {
        mTrailAccumulator = 0.0f;
        return;
    }

    mTrailAccumulator += dt * 14.0f * (float)activeFireballs;
    while (mTrailAccumulator >= 1.0f)
    {
        mTrailAccumulator -= 1.0f;

        int fireballSlot = -1;
        for (int offset = 0; offset < SurvivalGame::MaxFireballs; ++offset)
        {
            const int candidate = (mTrailFireballCursor + offset) % SurvivalGame::MaxFireballs;
            if (mGame.GetFireball(candidate).Active)
            {
                fireballSlot = candidate;
                mTrailFireballCursor = (candidate + 1) % SurvivalGame::MaxFireballs;
                break;
            }
        }

        if (fireballSlot < 0)
            break;

        int particleSlot = -1;
        for (int i = 0; i < MaxTrailParticles; ++i)
        {
            if (mTrailParticles[(size_t)i].Age >= mTrailParticles[(size_t)i].Lifetime)
            {
                particleSlot = i;
                break;
            }
        }

        if (particleSlot < 0)
            break;

        const SurvivalGame::Fireball& fireball = mGame.GetFireball(fireballSlot);
        TrailParticle& particle = mTrailParticles[(size_t)particleSlot];
        particle.Position = XMFLOAT3(
            fireball.X + MathHelper::RandF(-0.12f, 0.12f),
            1.10f + MathHelper::RandF(-0.12f, 0.15f),
            fireball.Z + MathHelper::RandF(-0.12f, 0.12f));
        particle.Velocity = XMFLOAT3(
            -fireball.VelX * 0.10f + MathHelper::RandF(-1.3f, 1.3f),
            MathHelper::RandF(0.0f, 0.7f),
            -fireball.VelZ * 0.10f + MathHelper::RandF(-1.3f, 1.3f));
        particle.Age = 0.0f;
        particle.Lifetime = MathHelper::RandF(0.35f, 0.7f);
        particle.Size = MathHelper::RandF(0.10f, 0.20f);
        particle.Seed = MathHelper::RandF(0.0f, 1.0f);

        mTrailItems[particleSlot]->Mat = mMaterials["fireTrail"].get();
        mTrailItems[particleSlot]->FxParams.y = particle.Seed;
        mTrailItems[particleSlot]->Visible = true;
    }
}

void LitShapesApp::BuildSkullInstances()
{
    mSkullInstances.clear();

    const uint32_t boneMaterial = (uint32_t)mMaterials["enemyBone"]->MatIndex;
    const uint32_t chargeMaterial = (uint32_t)mMaterials["enemyCharge"]->MatIndex;
    // Skulls turn faint phantoms in daylight and solid at night.
    const float skullAlpha = 1.0f - 0.65f * Clampf(mGame.GetDaylightFactor(), 0.0f, 1.0f);

    auto appendInstance = [&](const XMMATRIX& world, uint32_t materialIndex, float alpha)
    {
        if (mSkullInstances.size() >= MaxSkullInstances)
            return;

        InstanceData data = {};
        XMStoreFloat4x4(&data.World, XMMatrixTranspose(world));
        XMStoreFloat4x4(&data.TexTransform, XMMatrixTranspose(XMMatrixIdentity()));
        data.MaterialIndex = materialIndex;
        data.CubeMapIndex = 0;
        data.Alpha = alpha;
        mSkullInstances.push_back(data);
    };

    for (int i = 0; i < mGame.GetActiveEnemyCount(); ++i)
    {
        const SurvivalGame::Enemy enemy = mGame.GetEnemyRender(i);
        if (!enemy.Active)
            continue;

        float spawnScale = 1.0f;
        if (enemy.Phase == SurvivalGame::EnemyPhase::Spawning)
            spawnScale = SmoothStep01(enemy.SpawnTimer / 1.5f);

        const float scale = std::max(0.008f, 0.24f * spawnScale);
        const float bob = 0.07f * std::sin(mVisualTime * 2.5f + (float)i * 1.7f);
        const float height = 0.25f + 0.5f * spawnScale + bob;

        XMMATRIX world =
            XMMatrixScaling(scale, scale, scale) *
            XMMatrixRotationY(enemy.Yaw) *
            XMMatrixTranslation(enemy.X, height, enemy.Z);

        const uint32_t material =
            enemy.Phase == SurvivalGame::EnemyPhase::Windup ? chargeMaterial : boneMaterial;
        const float hitAlpha = enemy.HitFlash > 0.0f ? 0.60f : 1.0f;
        appendInstance(world, material, skullAlpha * hitAlpha);
    }

    for (const InstanceData& decor : mDecorSkullInstances)
    {
        if (mSkullInstances.size() >= MaxSkullInstances)
            break;
        mSkullInstances.push_back(decor);
    }
}

void LitShapesApp::DrawRenderItems(ID3D12GraphicsCommandList* cmdList,
                                  const std::vector<RenderItem*>& ritems)
{
    for (RenderItem* ri : ritems)
    {
        if (!ri->Visible)
            continue;

        cmdList->IASetVertexBuffers(0, 1, &ri->Geo->VertexBufferView());
        cmdList->IASetIndexBuffer(&ri->Geo->IndexBufferView());
        cmdList->IASetPrimitiveTopology(ri->PrimitiveType);
        cmdList->SetGraphicsRootConstantBufferView(
            GFX_ROOT_ARG_OBJECT_CBV, ri->MemHandleToObjectCB.GpuAddress());
        cmdList->DrawIndexedInstanced(
            ri->IndexCount, 1, ri->StartIndexLocation, ri->BaseVertexLocation, 0);
    }
}

void LitShapesApp::DrawSkullInstances(ID3D12GraphicsCommandList* cmdList)
{
    if (mSkullInstances.empty())
        return;

    MeshGeometry* geo = mGeometries["skullGeo"].get();
    SubmeshGeometry& drawArgs = geo->DrawArgs["skull"];

    // Instanced draws still need a valid object CB: the pixel shader reads the
    // material-detail flags from it. The per-instance material comes from the
    // instance buffer instead.
    PerObjectCB constants = {};
    constants.gWorld = MathHelper::Identity4x4();
    constants.gTexTransform = MathHelper::Identity4x4();
    constants.gMaterialIndex = 0;
    constants.gMiscUint4 = XMUINT4(15, mProceduralMaterials ? 1u : 0u, 0, 0);
    constants.gMiscFloat4 = XMFLOAT4(1.0f, 0.0f, 0.0f, 0.0f);
    auto handle = mLinearAllocator->AllocateConstant(constants);

    cmdList->IASetVertexBuffers(0, 1, &geo->VertexBufferView());
    cmdList->IASetIndexBuffer(&geo->IndexBufferView());
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->SetGraphicsRootConstantBufferView(
        GFX_ROOT_ARG_OBJECT_CBV, handle.GpuAddress());
    cmdList->DrawIndexedInstanced(
        drawArgs.IndexCount, (UINT)mSkullInstances.size(),
        drawArgs.StartIndexLocation, drawArgs.BaseVertexLocation, 0);
}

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
            const int cost = mGame.GetUpgradeCost(i);
            ImGui::Text("%d. %s   Lv %d", i + 1,
                        SurvivalGame::UpgradeName(offer.Kind), level);
            ImGui::TextDisabled("   %s", SurvivalGame::UpgradeDescription(offer.Kind));

            const bool affordable = mGame.GetShards() >= cost;
            if (!affordable)
                ImGui::BeginDisabled();
            const std::string label = "BUY (" + std::to_string(i + 1) + ")   " +
                std::to_string(cost) + " SHARDS##buy" + std::to_string(i);
            if (ImGui::Button(label.c_str(), ImVec2(320.0f, 30.0f)))
            {
                if (mGame.TryBuyUpgrade(i))
                    mAudio.PlayBlock(0.0f);
            }
            if (!affordable)
                ImGui::EndDisabled();
            ImGui::Spacing();
        }

        ImGui::Separator();
        ImGui::TextDisabled("Space / Enter continues. Upgrades last until the run ends.");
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
        ImGui::Text("MOUSE  LOOK        ESC/P  PAUSE");
        ImGui::Text("F1     DEBUG");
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

        ImGui::SetNextWindowPos(ImVec2(uiWidth - 340.0f, 420.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.60f);
        ImGui::Begin("Render (F1)", nullptr,
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
        ImGui::SliderFloat("Mouse Sensitivity", &mMouseSensitivity, 0.2f, 2.5f, "%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            SaveSettings();
        if (ImGui::Checkbox("Invert Y", &mInvertY))
            SaveSettings();
        if (ImGui::Checkbox("Bloom", &mBloomEnabled))
            SaveSettings();
        if (ImGui::Checkbox("Sun/Moon Shadows", &mShadowsEnabled))
            SaveSettings();
        ImGui::Checkbox("Shadow Map View", &mDebugShadowMap);
        if (ImGui::Checkbox("Procedural Materials", &mProceduralMaterials))
            SaveSettings();
        ImGui::SliderFloat("Bloom Intensity", &mBloomIntensity, 0.0f, 2.0f, "%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            SaveSettings();
        ImGui::SliderFloat("Bloom Threshold", &mBloomThreshold, 0.0f, 3.0f, "%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            SaveSettings();
        ImGui::SliderFloat("Exposure", &mExposure, 0.2f, 2.5f, "%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            SaveSettings();
        ImGui::End();
    }

    ImGui::Render();
}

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

    // Pylon shop hotkeys: 1/2/3 buy, Space/Enter continues.
    if (mGame.GetState() == SurvivalGame::RunState::Playing &&
        mGame.GetPhase() == SurvivalGame::GamePhase::Choosing)
    {
        if (digit1Down && !mDigit1WasDown && mGame.TryBuyUpgrade(0))
            mAudio.PlayBlock(0.0f);
        if (digit2Down && !mDigit2WasDown && mGame.TryBuyUpgrade(1))
            mAudio.PlayBlock(0.0f);
        if (digit3Down && !mDigit3WasDown && mGame.TryBuyUpgrade(2))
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
            TriggerPlayerAction("Hit");
            break;

        case SurvivalGame::EventType::DashStarted:
            mAudio.PlayDash();
            mFovKick = 6.0f;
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
            }
            EmitBurst(event.X, event.Z, 12, mMaterials["enemyBone"].get(), 0.8f);
            mAudio.PlayZombieGroan(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::WardenWindup:
            mAudio.PlayZombieGroan(positionPan(event.X, event.Z));
            AddCameraShake(0.15f, 0.06f);
            break;

        case SurvivalGame::EventType::WardenCharge:
            // Reuse the dash whoosh until M10-2 adds a dedicated charge sound.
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
            mAudio.PlayEnemyDeath(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::LichSpawned:
            if (event.EnemyIndex >= 0 && event.EnemyIndex < SurvivalGame::MaxLiches)
            {
                ModelActor& actor = mLichActors[(size_t)event.EnemyIndex];
                actor.DeathTimer = 0.0f;
                actor.SmoothYaw = mGame.GetLich(event.EnemyIndex).Yaw;
            }
            EmitBurst(event.X, event.Z, 12, mMaterials["soulTrail"].get(), 0.9f);
            mAudio.PlayZombieGroan(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::LichCast:
            EmitBurst(event.X, event.Z, 10, mMaterials["hexZone"].get(), 1.6f);
            mAudio.PlayPylonHit(positionPan(event.X, event.Z));
            break;

        case SurvivalGame::EventType::HexSpawned:
            EmitBurst(event.X, event.Z, 8, mMaterials["hexZone"].get(), 0.4f);
            break;

        case SurvivalGame::EventType::HexExpired:
            EmitBurst(event.X, event.Z, 4, mMaterials["hexZone"].get(), 0.3f);
            break;

        case SurvivalGame::EventType::LichBoltFired:
            mAudio.PlayFireball(positionPan(event.X, event.Z));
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
            mScreenFlash = 0.60f;
            AddCameraShake(0.90f, 0.60f);
            mAudio.PlayPylonBreak(0.0f);
            break;

        case SurvivalGame::EventType::BossSpawned:
            EmitBurst(event.X, event.Z, 40, mMaterials["eyeGlow"].get(), 1.4f);
            mScreenFlashColor = XMFLOAT3(180.0f, 30.0f, 40.0f);
            mScreenFlash = 0.50f;
            AddCameraShake(1.00f, 0.70f);
            mAudio.PlayPylonBreak(0.0f);
            break;

        case SurvivalGame::EventType::BossPhaseChanged:
            mScreenFlash = 0.30f;
            mScreenFlashColor = event.EnemyIndex >= 3
                ? XMFLOAT3(120.0f, 190.0f, 255.0f)
                : (event.EnemyIndex == 2 ? XMFLOAT3(170.0f, 60.0f, 255.0f)
                                         : XMFLOAT3(200.0f, 40.0f, 50.0f));
            AddCameraShake(0.50f, 0.30f);
            mAudio.PlayPylonHit(0.0f);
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
            mAudio.PlayPylonBreak(0.0f);
            break;
        }
    }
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

void LitShapesApp::LoadSettings()
{
    std::ifstream fin("settings.txt");
    if (!fin)
        return;

    std::string line;
    std::getline(fin, line);
    if (line != "v1")
        return;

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
        else if (key == "materials")
        {
            int value = 1;
            iss >> value;
            mProceduralMaterials = value != 0;
        }
    }

    mMouseSensitivity = Clampf(mMouseSensitivity, 0.2f, 2.5f);
    mBloomIntensity = Clampf(mBloomIntensity, 0.0f, 2.0f);
    mBloomThreshold = Clampf(mBloomThreshold, 0.0f, 3.0f);
    mExposure = Clampf(mExposure, 0.2f, 2.5f);
}

void LitShapesApp::SaveSettings()
{
    std::ofstream fout("settings.txt", std::ios::trunc);
    if (!fout)
        return;

    fout << "v1\n";
    fout << "sensitivity " << mMouseSensitivity << "\n";
    fout << "invertY " << (mInvertY ? 1 : 0) << "\n";
    fout << "bloom " << (mBloomEnabled ? 1 : 0) << "\n";
    fout << "bloomIntensity " << mBloomIntensity << "\n";
    fout << "bloomThreshold " << mBloomThreshold << "\n";
    fout << "exposure " << mExposure << "\n";
    fout << "shadows " << (mShadowsEnabled ? 1 : 0) << "\n";
    fout << "materials " << (mProceduralMaterials ? 1 : 0) << "\n";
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
