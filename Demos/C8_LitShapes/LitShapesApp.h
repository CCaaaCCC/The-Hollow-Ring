#pragma once

#include "../../Common/d3dApp.h"
#include "../../Common/MathHelper.h"
#include "../../Common/UploadBuffer.h"
#include "../../Common/MeshGen.h"
#include "../../Common/DescriptorUtil.h"
#include "../../Common/SkinnedData.h"
#include "FrameResource.h"
#include "SurvivalGame.h"
#include "ProceduralAudio.h"

#include <array>
#include <string>
#include <vector>

enum class RenderLayer : int
{
    Sky = 0,
    Opaque,
    Skinned,
    FxOpaque,
    FxAdditive,
    Count
};

// Lightweight structure storing everything needed to draw one object.
struct RenderItem
{
    RenderItem() = default;
    RenderItem(const RenderItem& rhs) = delete;

    DirectX::XMFLOAT4X4 World = MathHelper::Identity4x4();
    DirectX::XMFLOAT4X4 TexTransform = MathHelper::Identity4x4();

    DirectX::GraphicsResource MemHandleToObjectCB;
    // S3: per-actor bone palette. DrawRenderItems binds this before the draw
    // when UsesBones is set, so several skinned actors can share one layer.
    // SharedGraphicsResource is copyable, so every part of one actor can hold
    // a handle to the same per-frame allocation.
    DirectX::SharedGraphicsResource MemHandleToBonesCB;
    bool UsesBones = false;

    Material* Mat = nullptr;
    MeshGeometry* Geo = nullptr;

    D3D_PRIMITIVE_TOPOLOGY PrimitiveType = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;

    UINT IndexCount = 0;
    UINT StartIndexLocation = 0;
    int BaseVertexLocation = 0;

    // S4: local-space bounds from SubmeshGeometry for CPU frustum culling.
    DirectX::XMFLOAT3 BoundsCenter = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 BoundsExtents = { 0.0f, 0.0f, 0.0f };
    bool Cullable = false;

    bool Visible = true;

    // Consumed by GameFX.hlsl through PerObjectCB::gMiscUint4/gMiscFloat4.
    uint32_t FxType = 0;
    DirectX::XMFLOAT4 FxParams = { 1.0f, 0.0f, 0.0f, 0.0f };
};

// One Blender-authored prop type: colour-grouped parts plus their materials.
struct PropSet
{
    std::vector<TxtModelPart> Parts;
    std::vector<Material*> Mats;
};

// Per-enemy render bundle for a colour-grouped model: body parts, two glowing
// eyes and a smoothed facing angle.
struct ModelActor
{
    std::vector<RenderItem*> Parts;
    RenderItem* Eyes[2] = {};
    float SmoothYaw = 0.0f;
    float DeathTimer = 0.0f;
    float DeathX = 0.0f;
    float DeathZ = 0.0f;
    float DeathYaw = 0.0f;
};

using ZombieActor = ModelActor;

// One ritual pylon: model colour groups, a glowing crystal, an HP/alert ring
// and the scorch mark left after it is destroyed.
struct PylonActor
{
    std::vector<RenderItem*> Parts;
    // Part transforms relative to the pylon origin, so a new run can relocate
    // the whole actor without rebuilding geometry.
    std::vector<DirectX::XMMATRIX> PartLocals;
    DirectX::XMMATRIX ScorchLocal = DirectX::XMMatrixIdentity();
    RenderItem* Crystal = nullptr;
    RenderItem* Ring = nullptr;
    RenderItem* Scorch = nullptr;
    // S4: soft additive pool of light on the ground below the pylon.
    RenderItem* GroundGlow = nullptr;
};

class LitShapesApp : public D3DApp
{
public:
    LitShapesApp(HINSTANCE hInstance);
    LitShapesApp(const LitShapesApp& rhs) = delete;
    LitShapesApp& operator=(const LitShapesApp& rhs) = delete;
    ~LitShapesApp();

    // Frames in flight; also the number of GPU timestamp slots.
    static constexpr int FrameResourceCount = 3;

    virtual bool Initialize() override;
    virtual LRESULT MsgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) override;

private:
    struct TrailParticle
    {
        DirectX::XMFLOAT3 Position = {};
        DirectX::XMFLOAT3 Velocity = {};
        float Age = 1.0f;
        float Lifetime = 1.0f;
        float Size = 0.1f;
        float Seed = 0.0f;
    };

    virtual void CreateRtvAndDsvDescriptorHeaps() override;
    virtual void OnResize() override;
    virtual void Update(const GameTimer& gt) override;
    virtual void Draw(const GameTimer& gt) override;
    virtual void UpdateImgui(const GameTimer& gt) override;

    virtual void OnMouseDown(WPARAM btnState, int x, int y) override;
    virtual void OnMouseMove(WPARAM btnState, int x, int y) override;

    void OnKeyboardInput(float& inputX, float& inputZ);
    void UpdateFollowCamera(float dt);
    void UpdatePerObjectCB(const GameTimer& gt);
    void UpdateSkullInstanceBuffer();
    void UpdateMaterialBuffer();
    void UpdateMainPassCB(const GameTimer& gt);
    void UpdateTrailParticles(float dt);

    void BuildCbvSrvUavDescriptorHeap();
    void BuildRootSignature();
    void BuildShadersAndInputLayout();
    void BuildPSOs();
    void BuildFrameResources();
    void LoadTextureSet(const std::string& name);
    void RegisterTextureSrvs();
    void BuildMaterials();
    void BuildArena();
    void BuildGraveyard();
    void BuildSkyDome();
    void BuildPlayerAvatar();
    void BuildPlayerGhost();
    void BuildEffectRenderPool();
    void BuildSkullInstances();
    void BuildZombies();
    void BuildWardens();
    void BuildLiches();
    void BuildBoss();
    void BuildPylons();
    void GeneratePylonSpots(uint32_t seed);
    void RepositionPylons(uint32_t seed);
    void AddStaticCollider(float x, float z, float radius);

    bool AddModelInstance(const std::string& type, const DirectX::XMMATRIX& world);
    void EmitBurst(float x, float z, int count, Material* material = nullptr,
                   float y = 1.0f);
    void AddCameraShake(float duration, float strength);

    RenderItem* AddRenderItem(RenderLayer layer, Material* mat, MeshGeometry* geo,
                              SubmeshGeometry& drawArgs, bool visible = true);
    void DrawRenderItems(ID3D12GraphicsCommandList* cmdList,
                         const std::vector<RenderItem*>& ritems,
                         bool shadowPass = false);
    void DrawSkullInstances(ID3D12GraphicsCommandList* cmdList);

    // HDR offscreen scene target + bloom mip chain.
    void CreateOffscreenTargets();
    void DrawPostProcessing();
    void TransitionResource(ID3D12Resource* resource,
                            D3D12_RESOURCE_STATES before,
                            D3D12_RESOURCE_STATES after);
    void CreateShadowMap();
    void DrawShadowPass();

    // M10-1: Low (no bloom/shadows), Medium (bloom + 2048 shadow map) and
    // High (bloom + 4096 shadow map) presets.
    enum class QualityPreset
    {
        Low = 0,
        Medium,
        High
    };
    void ApplyQualityPreset(QualityPreset preset, bool save);
    void ApplyShadowMapSize(UINT size);

    // M0-1: GPU timings from D3D12 timestamp queries (no external tooling).
    void CreateGpuTimers();
    void ReadGpuTimings();
    float GpuFrameMs() const { return mGpuFrameMs; }

    void SyncGameToRenderItems(float dt);
    void UpdateSkyVisuals();
    void UpdateLanternGlows();
    void UpdatePlayerVisuals(float dt);
    void UpdateKnightVisuals(const SurvivalGame::Player& player, float dt);
    void UpdateSkinnedPlayerVisuals(const SurvivalGame::Player& player, float dt);
    void TriggerPlayerAction(const std::string& clipName);
    void ResetPlayerAnimation();
    void UpdateEnemyVisuals();
    void UpdateZombieVisuals(float dt);
    void UpdateWardenVisuals(float dt);
    void UpdateLichVisuals(float dt);
    void UpdateBossVisuals(float dt);
    void UpdateHexVisuals();
    void UpdatePickupVisuals();
    void UpdateFireballVisuals();
    void UpdateBoltVisuals();
    void UpdatePylonVisuals();
    void UpdateSlashVisual();
    void UpdateDefenseVisuals();
    void ProcessGameEvents();

    void StartGame();
    void RestartGame(bool sameSeed = false);
    void ReturnToMenu();
    void PauseGame();
    void ResumeGame();
    void TogglePause();
    void PollHotkeys();
    void SetMouseLookEnabled(bool enabled);
    void LoadBestScore();
    void SaveBestScore();
    void LoadSettings();
    void SaveSettings();
    void CommitBestScore();
    bool CommitVictoryRecord();
    int CurrentBestScore() const;
    float CurrentBestTime() const;

    float GetEnemyPan(const SurvivalGame::Enemy& enemy) const;
    float GetZombiePan(const SurvivalGame::Zombie& zombie) const;

private:
    SurvivalGame mGame;
    ProceduralAudio mAudio;

    std::vector<std::unique_ptr<FrameResource>> mFrameResources;
    FrameResource* mCurrFrameResource = nullptr;
    int mCurrFrameResourceIndex = 0;

    Microsoft::WRL::ComPtr<ID3D12RootSignature> mRootSignature = nullptr;

    std::unordered_map<std::string, std::unique_ptr<MeshGeometry>> mGeometries;
    std::unordered_map<std::string, Microsoft::WRL::ComPtr<IDxcBlob>> mShaders;
    std::unordered_map<std::string, std::unique_ptr<Material>> mMaterials;
    std::unordered_map<std::string, Microsoft::WRL::ComPtr<ID3D12PipelineState>> mPSOs;

    // S1: bindless modulation textures loaded from Textures/<name>.png. The
    // upload runs inside the mUploadBatch window; SRV indices are assigned
    // after BuildCbvSrvUavDescriptorHeap (index 0 is the no-texture sentinel).
    struct TextureSrv
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> Resource;
        uint32_t SrvIndex = 0;
    };
    std::unordered_map<std::string, TextureSrv> mTextureSets;
    bool mTextureDetailEnabled = true;
    int TextureIndexFor(const std::string& name) const;

    std::vector<D3D12_INPUT_ELEMENT_DESC> mInputLayout;
    std::vector<D3D12_INPUT_ELEMENT_DESC> mSkinnedInputLayout;

    std::vector<std::unique_ptr<RenderItem>> mAllRitems;
    std::vector<RenderItem*> mRitemLayer[(int)RenderLayer::Count];

    static constexpr UINT MaxSkullInstances = 32;
    std::vector<InstanceData> mSkullInstances;
    std::vector<InstanceData> mDecorSkullInstances;

    RenderItem* mGhostBody = nullptr;
    RenderItem* mGhostHood = nullptr;
    RenderItem* mGhostFace = nullptr;
    RenderItem* mGhostShoulders = nullptr;
    RenderItem* mGhostEyes[2] = {};
    RenderItem* mGhostRags[3] = {};
    RenderItem* mGhostAura = nullptr;
    RenderItem* mGhostLanternCore = nullptr;
    RenderItem* mGhostLanternHalo = nullptr;

    // Player avatar comes from Models/player_skinned when available, otherwise
    // the legacy static knight or the procedural ghost.
    std::vector<TxtModelPart> mPlayerParts;
    std::vector<RenderItem*> mPlayerPartItems;
    std::vector<Material*> mPlayerPartMats;
    bool mUseKnightModel = false;
    bool mUseSkinnedPlayer = false;
    float mSmoothPlayerYaw = 0.0f;

    // GPU skinning for the player: shared skeleton, per-frame bone palette and
    // the animation state machine (locomotion + one-shot actions).
    SkinnedData mPlayerSkin;
    std::vector<std::string> mPlayerClips;
    DirectX::SharedGraphicsResource mPlayerBonesCB;
    std::vector<DirectX::XMFLOAT4X4> mPlayerBoneMats;
    struct PlayerAnimState
    {
        float IdleTime = 0.0f;
        float WalkTime = 0.0f;
        float RunTime = 0.0f;
        std::string ActionClip;
        float ActionTime = 0.0f;
        float ActionDuration = 0.0f;
        // S2: Death holds its last pose instead of fading out; Block is a
        // persistent layer polled from mGame.IsBlocking().
        bool ActionHold = false;
        float BlockTime = 0.0f;
        float BlockWeight = 0.0f;
    };
    PlayerAnimState mPlayerAnim;

    // Blender-authored graveyard props and the risen enemy.
    std::unordered_map<std::string, PropSet> mPropTypes;
    PropSet mZombieModel;
    std::vector<ZombieActor> mZombieActors;
    bool mUseZombieModel = false;

    // New enemy models (M8-1/M8-2) and their per-actor render bundles.
    PropSet mWardenModel;
    PropSet mLichModel;
    PropSet mBossModel;
    std::vector<ModelActor> mWardenActors;
    std::vector<ModelActor> mLichActors;
    ModelActor mBossActor;
    std::vector<RenderItem*> mBossCoreParts;
    bool mUseWardenModel = false;
    bool mUseLichModel = false;
    bool mUseBossModel = false;

    // S3: skinned warden (Models/warden_skinned) with per-actor animation
    // state and a dedicated bone palette per actor.
    PropSet mWardenSkinnedModel;
    SkinnedData mWardenSkin;
    std::vector<std::string> mWardenClips;
    std::vector<DirectX::XMFLOAT4X4> mWardenBoneMats;
    bool mUseSkinnedWarden = false;
    struct WardenAnimState
    {
        std::string Clip;
        float Time = 0.0f;
        std::string PrevClip;
        float PrevTime = 0.0f;
        float Fade = 1.0f;
        float StalkTime = 0.0f;
        float HitTimer = 0.0f;
        float PrevHitFlash = 0.0f;
    };
    std::array<WardenAnimState, SurvivalGame::MaxWardens> mWardenAnim;
    void UpdateSkinnedWardenAnim(int index, ModelActor& actor,
                                 const SurvivalGame::Warden* warden,
                                 bool dying, float deathProgress, float animDt);

    std::array<PylonActor, SurvivalGame::MaxPylons> mPylonActors;
    std::vector<SurvivalGame::CircleCollider> mStaticColliders;
    std::vector<SurvivalGame::PylonSpot> mPylonSpots;
    float mPylonFlash[SurvivalGame::MaxPylons] = {};

    RenderItem* mSkyDome = nullptr;

    RenderItem* mFireballCores[SurvivalGame::MaxFireballs] = {};
    RenderItem* mFireballHalos[SurvivalGame::MaxFireballs] = {};
    RenderItem* mBoltCores[SurvivalGame::MaxBolts] = {};
    RenderItem* mBoltHalos[SurvivalGame::MaxBolts] = {};
    RenderItem* mSlashArc = nullptr;
    RenderItem* mShieldArc = nullptr;
    RenderItem* mNovaRing = nullptr;
    float mNovaTimer = 0.0f;
    RenderItem* mChargeItems[SurvivalGame::MaxEnemies] = {};
    RenderItem* mTelegraphItems[SurvivalGame::MaxEnemies] = {};
    RenderItem* mWardenTelegraphs[SurvivalGame::MaxWardens] = {};
    RenderItem* mHexItems[SurvivalGame::MaxHexes] = {};
    RenderItem* mPickupCores[SurvivalGame::MaxPickups] = {};
    RenderItem* mPickupHalos[SurvivalGame::MaxPickups] = {};
    RenderItem* mBossTelegraph = nullptr;
    RenderItem* mBossNovaRing = nullptr;
    float mBossNovaTimer = 0.0f;
    float mBossNovaX = 0.0f;
    float mBossNovaZ = 0.0f;

    // S4: lantern positions/ground glows for local lights and additive pools.
    std::vector<DirectX::XMFLOAT2> mLanternPositions;
    std::vector<RenderItem*> mLanternGlows;
    float mEmberAccumulator = 0.0f;

    static constexpr int MaxTrailParticles = 96;
    std::array<TrailParticle, MaxTrailParticles> mTrailParticles;
    RenderItem* mTrailItems[MaxTrailParticles] = {};
    float mTrailAccumulator = 0.0f;
    float mBoltTrailAccumulator = 0.0f;
    int mTrailFireballCursor = 0;
    int mTrailBoltCursor = 0;

    // Programmatic swing pose and slash arc lifetime.
    float mSwingTimer = 0.0f;

    static constexpr int BloomLevels = 5;
    static constexpr DXGI_FORMAT SceneColorFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

    struct BloomTarget
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> Resource;
        UINT Width = 1;
        UINT Height = 1;
    };

    Microsoft::WRL::ComPtr<ID3D12Resource> mSceneColor;
    uint32_t mSceneColorSrv = 0;
    BloomTarget mBloomTargets[BloomLevels];
    uint32_t mBloomSrvs[BloomLevels] = {};
    bool mOffscreenReady = false;
    bool mBloomEnabled = true;
    float mBloomIntensity = 0.55f;
    float mBloomThreshold = 0.90f;
    float mExposure = 1.00f;

    static constexpr UINT DefaultShadowMapSize = 2048;
    UINT mShadowMapSize = DefaultShadowMapSize;
    Microsoft::WRL::ComPtr<ID3D12Resource> mShadowMap;
    uint32_t mShadowMapSrv = 0;
    bool mShadowsEnabled = true;
    bool mVSyncEnabled = true;
    bool mDebugShadowMap = false;
    bool mProceduralMaterials = true;
    QualityPreset mQuality = QualityPreset::Medium;

    // GPU timestamp queries: two timestamps per frame resource, resolved into
    // a readback buffer and picked up once that frame slot is reused.
    static constexpr int GpuTimestampsPerFrame = 2;
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> mGpuQueryHeap;
    Microsoft::WRL::ComPtr<ID3D12Resource> mGpuTimingReadback;
    UINT64 mGpuTimestampFrequency = 0;
    float mGpuFrameMs = 0.0f;
    bool mGpuTimingActive = false;
    bool mShowGpuTiming = true;

    // S0: scene statistics accumulated while recording the current frame's
    // shadow + main passes. The F1 panel reads the previous frame's totals
    // (UpdateImgui runs before the counters are reset in Draw).
    uint32_t mStatDrawCalls = 0;
    uint32_t mStatVisibleItems = 0;
    uint64_t mStatTriangles = 0;

    PerPassCB mMainPassCB;
    DirectX::XMFLOAT4X4 mView = MathHelper::Identity4x4();
    DirectX::XMFLOAT4X4 mProj = MathHelper::Identity4x4();
    // S4: light-space view-projection for shadow-pass CPU culling.
    DirectX::XMFLOAT4X4 mShadowViewProj = MathHelper::Identity4x4();
    DirectX::XMFLOAT3 mEyePos = { 0.0f, 0.0f, 0.0f };

    float mCameraYaw = 0.0f;
    float mCameraPitch = 0.3141593f; // 18 degrees, keeps the horizon in frame
    float mCameraDistance = 7.0f;
    bool mCameraSnap = true;
    bool mLookEnabled = false;

    // Persisted in bin/settings.txt (M10-1).
    float mMouseSensitivity = 1.0f;
    bool mInvertY = false;

    float mVisualTime = 0.0f;
    float mScreenFlash = 0.0f;
    DirectX::XMFLOAT3 mScreenFlashColor = { 150.0f, 10.0f, 8.0f };
    int mBestScores[3] = { 0, 0, 0 };
    int mBestTimes[3] = { 0, 0, 0 };
    bool mVictoryNewBest = false;
    SurvivalGame::DifficultyPreset mSelectedPreset = SurvivalGame::DifficultyPreset::Standard;
    bool mShowDebug = false;
    DirectX::XMFLOAT3 mGhostLanternPos = { 0.0f, 1.4f, 0.0f };

    // Camera punch: shake on hits and nearby bursts, FOV kick on dash.
    float mShakeTime = 0.0f;
    float mShakeDuration = 0.0f;
    float mShakeStrength = 0.0f;
    float mFovKick = 0.0f;
    float mBaseFovDegrees = 55.0f;

    // Day/night state shared by the sky dome, the lights and the fog.
    float mDaylight = 1.0f;
    DirectX::XMFLOAT3 mToSun = { 0.0f, 1.0f, 0.0f };
    DirectX::XMFLOAT4 mClearColor = { 0.520f, 0.580f, 0.680f, 1.0f };

    // M9-2: prop collision radii (metres) that used to be inline literals in
    // BuildArena() / BuildGraveyard(). Exposed in the F1 panel.
    struct PropTuning
    {
        float Tree = 0.55f;
        float Crypt = 3.4f;
        float Obelisk = 0.85f;
        float Pillar = 0.95f;
        float Cross = 0.5f;
        float Fence = 1.5f;
        float Lantern = 0.45f;
        float Headstone = 0.45f;
    };
    PropTuning mPropTuning;

    // M9-2: day/night lighting keys. Dusk is a Gaussian bump around daylight
    // 0.5 whose width is DuskWidth.
    struct DayNightKeys
    {
        // Ambient sky/bounce light: night and day endpoints.
        DirectX::XMFLOAT4 AmbientNight = { 0.100f, 0.115f, 0.160f, 1.0f };
        DirectX::XMFLOAT4 AmbientDay = { 0.660f, 0.700f, 0.780f, 1.0f };
        // Directional (sun by day, mirrored moon at night) intensity.
        DirectX::XMFLOAT4 DirNight = { 0.55f, 0.60f, 0.78f, 0.0f };
        DirectX::XMFLOAT4 DirDay = { 1.65f, 1.55f, 1.35f, 0.0f };
        DirectX::XMFLOAT4 DirDuskTint = { 1.40f, 0.72f, 0.40f, 0.0f };
        float DuskWidth = 0.22f;
        float DuskLightBlend = 0.5f;
        // Fog colour endpoints, dusk tint and the purify (pylon) drift.
        DirectX::XMFLOAT4 FogNight = { 0.012f, 0.016f, 0.030f, 1.0f };
        DirectX::XMFLOAT4 FogDay = { 0.520f, 0.580f, 0.680f, 1.0f };
        DirectX::XMFLOAT4 FogDusk = { 0.550f, 0.300f, 0.180f, 1.0f };
        float DuskFogBlend = 0.6f;
        DirectX::XMFLOAT4 FogPurify = { 0.66f, 0.68f, 0.74f, 1.0f };
        float PurifyFogBlend = 0.32f;
        float FogStartBase = 18.0f;
        float FogStartDay = 12.0f;
        float FogStartPurify = 5.0f;
        float FogRangeBase = 50.0f;
        float FogRangeDay = 60.0f;
        float FogRangePurify = 18.0f;
        // Night exposure lift applied in the composite pass.
        float NightExposureLift = 1.0f;
    };
    DayNightKeys mDayKeys;

    uint32_t mCurrentSeed = 0;
    bool mTWasDown = false;
    bool mSpaceWasDown = false;
    bool mRWasDown = false;
    bool mPWasDown = false;
    bool mShiftWasDown = false;
    bool mLeftWasDown = false;
    bool mRightWasDown = false;
    bool mMWasDown = false;
    bool mMeleeWasDown = false;
    bool mBoltWasDown = false;
    bool mUltimateWasDown = false;
    bool mDigit1WasDown = false;
    bool mDigit2WasDown = false;
    bool mDigit3WasDown = false;
    bool mDigit4WasDown = false;
    bool mDigit5WasDown = false;
};
