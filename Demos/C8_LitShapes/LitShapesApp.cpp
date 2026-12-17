#include "LitShapesApp.h"
#include "AppInternal.h"
#include "SurvivalGameTests.h"

#include <algorithm>
#include <cmath>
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

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE prevInstance,
    PSTR cmdLine, int showCmd)
{
#if defined(DEBUG) | defined(_DEBUG)
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif

    const std::string commandLine = cmdLine != nullptr ? cmdLine : "";
    if (commandLine.find("--selftest") != std::string::npos)
        return RunSurvivalGameSelfTest(commandLine);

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
    if (md3dDevice != nullptr && !mGpuFenceFailure)
    {
        // If the device is already lost, let COM release resources normally.
        try
        {
            FlushCommandQueue();
        }
        catch (const DxException&)
        {
        }
    }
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

    // Skinned knight first (S2 prefers the V2 rig with 9 clips), then the
    // archived V1 rig, then the legacy static mesh, then the procedural ghost.
    mPlayerParts.clear();
    mPlayerClips.clear();
    auto tryLoadSkinnedPlayer = [&](const char* dir) -> bool
    {
        std::vector<std::string> clips;
        std::vector<TxtModelPart> parts = d3dUtil::BuildSkinnedTxtModelGeometrySet(
            md3dDevice.Get(), *mUploadBatch.get(),
            std::string(dir) + "/manifest.txt",
            std::string(dir) + "/player_rig.txt",
            "playerSkinnedGeo", mPlayerSkin, clips);
        if (parts.empty() || mPlayerSkin.BoneCount() == 0)
            return false;
        mPlayerParts = std::move(parts);
        mPlayerClips = std::move(clips);
        return true;
    };
    mUseSkinnedPlayer = tryLoadSkinnedPlayer("Models/player_skinned_v2") ||
                       tryLoadSkinnedPlayer("Models/player_skinned");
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
    // the builders fall back to primitives. S1: the ritual pylon prefers the V2
    // directory (metadata driven) and falls back to the legacy folder.
    auto loadPropSet = [&](const char* key, const char* dirName, const char* fallbackDir)
    {
        PropSet set;
        const std::string geoPrefix = std::string("prop_") + key;
        set.Parts = d3dUtil::BuildTxtModelGeometrySet(
            md3dDevice.Get(), *mUploadBatch.get(),
            std::string("Models/props/") + dirName + "/manifest.txt", geoPrefix);
        if (set.Parts.empty() && fallbackDir != nullptr)
        {
            set.Parts = d3dUtil::BuildTxtModelGeometrySet(
                md3dDevice.Get(), *mUploadBatch.get(),
                std::string("Models/props/") + fallbackDir + "/manifest.txt", geoPrefix);
        }
        if (!set.Parts.empty())
            mPropTypes[key] = std::move(set);
    };
    // S4: every prop prefers its V2 directory and falls back to the legacy
    // folder when the new asset is missing.
    loadPropSet("headstone_a", "headstone_a_v2", "headstone_a");
    loadPropSet("headstone_b", "headstone_b_v2", "headstone_b");
    loadPropSet("cross", "cross_v2", "cross");
    loadPropSet("tree", "tree_v2", "tree");
    loadPropSet("crypt", "crypt_v2", "crypt");
    loadPropSet("fence", "fence_v2", "fence");
    loadPropSet("obelisk", "obelisk_v2", "obelisk");
    loadPropSet("lantern", "lantern_v2", "lantern");
    loadPropSet("pillar", "pillar_v2", "pillar");
    loadPropSet("pillar_broken", "pillar_broken_v2", "pillar_broken");
    loadPropSet("ritual_pylon", "ritual_pylon_v2", "ritual_pylon");

    auto loadStaticModelSet = [&](const char* geoPrefix, const char* dirName,
                                  const char* fallbackDir) -> std::vector<TxtModelPart>
    {
        std::vector<TxtModelPart> parts = d3dUtil::BuildTxtModelGeometrySet(
            md3dDevice.Get(), *mUploadBatch.get(),
            std::string("Models/") + dirName + "/manifest.txt", geoPrefix);
        if (parts.empty() && fallbackDir != nullptr)
        {
            parts = d3dUtil::BuildTxtModelGeometrySet(
                md3dDevice.Get(), *mUploadBatch.get(),
                std::string("Models/") + fallbackDir + "/manifest.txt", geoPrefix);
        }
        return parts;
    };
    mZombieModel.Parts = loadStaticModelSet("zombieGeo", "zombie_v2", "zombie");

    // Static warden stays as the skinned warden's first fallback.
    mWardenModel.Parts = d3dUtil::BuildTxtModelGeometrySet(
        md3dDevice.Get(), *mUploadBatch.get(), "Models/warden/manifest.txt", "wardenGeo");
    // S3: skinned warden; the static model above stays as the first fallback.
    mWardenSkinnedModel.Parts = d3dUtil::BuildSkinnedTxtModelGeometrySet(
        md3dDevice.Get(), *mUploadBatch.get(),
        "Models/warden_skinned/manifest.txt",
        "Models/warden_skinned/warden_rig.txt",
        "wardenSkinnedGeo", mWardenSkin, mWardenClips);
    mUseSkinnedWarden = !mWardenSkinnedModel.Parts.empty() && mWardenSkin.BoneCount() > 0;
    if (mUseSkinnedWarden)
        mWardenBoneMats.assign(mWardenSkin.BoneCount(), MathHelper::Identity4x4());
    mLichModel.Parts = loadStaticModelSet("lichGeo", "lich_v2", "lich");
    mBossModel.Parts = loadStaticModelSet("bossGeo", "boss_v2", "boss");

    // S1: stage the procedural modulation textures inside the upload batch.
    // Missing files are non-fatal and simply leave index 0 (no texture).
    const char* textureNames[] = {
        "stone_detail", "rune_detail", "crystal_detail",
        "metal_detail", "cloth_detail", "bone_detail", "wood_detail"
    };
    for (const char* textureName : textureNames)
        LoadTextureSet(textureName);

    std::future<void> result = mUploadBatch->End(mCommandQueue.Get());

    BuildRootSignature();
    BuildCbvSrvUavDescriptorHeap();
    // Descriptor heap (and the reserved index 0) now exist: register SRVs.
    RegisterTextureSrvs();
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

    if (mCurrFrameResource->Fence != 0)
        WaitForFenceValue(mCurrFrameResource->Fence);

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

    // S0: reset the scene counters before recording this frame's shadow and
    // main passes; the next frame's F1 panel reads the completed totals.
    mStatDrawCalls = 0;
    mStatVisibleItems = 0;
    mStatTriangles = 0;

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

    // S3: every skinned actor binds its own bone CB inside DrawRenderItems.
    if (!mRitemLayer[(int)RenderLayer::Skinned].empty())
    {
        mCommandList->SetPipelineState(mPSOs["skinned"].Get());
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

    ID3D12CommandList* cmdsLists[] = { mCommandList.Get() };
    mCommandQueue->ExecuteCommandLists(_countof(cmdsLists), cmdsLists);

    // GraphicsMemory must fence its pages after the frame's commands are
    // submitted; committing earlier lets a page be recycled while the GPU is
    // still reading this frame's constants.
    mLinearAllocator->Commit(mCommandQueue.Get());

    DXGI_PRESENT_PARAMETERS presentParams = { 0 };
    // Avoid rendering as fast as the GPU can possibly run by default; this
    // keeps power use and queued work under control on lower-end laptops.
    ThrowIfFailed(mSwapChain->Present1(mVSyncEnabled ? 1u : 0u, 0, &presentParams));
    mCurrBackBuffer = (mCurrBackBuffer + 1) % SwapChainBufferCount;

    mCurrFrameResource->Fence = ++mCurrentFence;
    mCommandQueue->Signal(mFence.Get(), mCurrentFence);
}
