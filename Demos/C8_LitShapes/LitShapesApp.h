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

    Material* Mat = nullptr;
    MeshGeometry* Geo = nullptr;

    D3D_PRIMITIVE_TOPOLOGY PrimitiveType = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;

    UINT IndexCount = 0;
    UINT StartIndexLocation = 0;
    int BaseVertexLocation = 0;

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
};

class LitShapesApp : public D3DApp
{
public:
    LitShapesApp(HINSTANCE hInstance);
    LitShapesApp(const LitShapesApp& rhs) = delete;
    LitShapesApp& operator=(const LitShapesApp& rhs) = delete;
    ~LitShapesApp();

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
    void DrawRenderItems(ID3D12GraphicsCommandList* cmdList, const std::vector<RenderItem*>& ritems);
    void DrawSkullInstances(ID3D12GraphicsCommandList* cmdList);

    // HDR offscreen scene target + bloom mip chain.
    void CreateOffscreenTargets();
    void DrawPostProcessing();
    void TransitionResource(ID3D12Resource* resource,
                            D3D12_RESOURCE_STATES before,
                            D3D12_RESOURCE_STATES after);
    void CreateShadowMap();
    void DrawShadowPass();

    void SyncGameToRenderItems(float dt);
    void UpdateSkyVisuals();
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
    void UpdateChargeVisuals();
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
    DirectX::GraphicsResource mPlayerBonesCB;
    std::vector<DirectX::XMFLOAT4X4> mPlayerBoneMats;
    struct PlayerAnimState
    {
        float IdleTime = 0.0f;
        float WalkTime = 0.0f;
        float RunTime = 0.0f;
        std::string ActionClip;
        float ActionTime = 0.0f;
        float ActionDuration = 0.0f;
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

    static constexpr UINT ShadowMapSize = 2048;
    Microsoft::WRL::ComPtr<ID3D12Resource> mShadowMap;
    uint32_t mShadowMapSrv = 0;
    bool mShadowsEnabled = true;
    bool mDebugShadowMap = false;
    bool mProceduralMaterials = true;

    PerPassCB mMainPassCB;
    DirectX::XMFLOAT4X4 mView = MathHelper::Identity4x4();
    DirectX::XMFLOAT4X4 mProj = MathHelper::Identity4x4();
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
};
