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
        DXGI_FORMAT_R32_TYPELESS, mShadowMapSize, mShadowMapSize, 1, 1, 1, 0,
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

void LitShapesApp::ApplyShadowMapSize(UINT size)
{
    const UINT clamped = (size >= 4096u) ? 4096u : 2048u;
    if (clamped == mShadowMapSize && mShadowMap != nullptr)
        return;

    // In-flight frames may still reference the old shadow map, so drain the
    // queue before swapping the resource and its descriptor.
    FlushCommandQueue();
    mShadowMapSize = clamped;
    CreateShadowMap();
}

void LitShapesApp::ApplyQualityPreset(QualityPreset preset, bool save)
{
    mQuality = preset;
    switch (preset)
    {
    case QualityPreset::Low:
        mBloomEnabled = false;
        mShadowsEnabled = false;
        ApplyShadowMapSize(DefaultShadowMapSize);
        break;
    case QualityPreset::High:
        mBloomEnabled = true;
        mShadowsEnabled = true;
        ApplyShadowMapSize(4096u);
        break;
    case QualityPreset::Medium:
    default:
        mBloomEnabled = true;
        mShadowsEnabled = true;
        ApplyShadowMapSize(DefaultShadowMapSize);
        break;
    }

    if (save)
        SaveSettings();
}

void LitShapesApp::CreateGpuTimers()
{
    D3D12_QUERY_HEAP_DESC queryHeapDesc = {};
    queryHeapDesc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    queryHeapDesc.Count = (UINT)(FrameResourceCount * GpuTimestampsPerFrame);
    queryHeapDesc.NodeMask = 0;
    if (FAILED(md3dDevice->CreateQueryHeap(
            &queryHeapDesc, IID_PPV_ARGS(&mGpuQueryHeap))))
    {
        mGpuTimingActive = false;
        return;
    }

    const UINT64 bufferSize =
        (UINT64)queryHeapDesc.Count * (UINT64)sizeof(UINT64);
    const CD3DX12_RESOURCE_DESC bufferDesc =
        CD3DX12_RESOURCE_DESC::Buffer(bufferSize);
    if (FAILED(md3dDevice->CreateCommittedResource(
            &CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_READBACK),
            D3D12_HEAP_FLAG_NONE,
            &bufferDesc,
            D3D12_RESOURCE_STATE_COPY_DEST,
            nullptr,
            IID_PPV_ARGS(&mGpuTimingReadback))))
    {
        mGpuTimingActive = false;
        return;
    }

    mGpuTimingActive = true;
    if (FAILED(mCommandQueue->GetTimestampFrequency(&mGpuTimestampFrequency)) ||
        mGpuTimestampFrequency == 0)
    {
        mGpuTimestampFrequency = 0;
        mGpuTimingActive = false;
    }
}

void LitShapesApp::ReadGpuTimings()
{
    if (!mGpuTimingActive || mGpuTimingReadback == nullptr ||
        mCurrFrameResourceIndex < 0 ||
        mCurrFrameResourceIndex >= FrameResourceCount)
    {
        return;
    }

    // This frame slot's fence has just been waited on, so its resolved
    // timestamps are final and the readback buffer is not in flight.
    const UINT slot = (UINT)mCurrFrameResourceIndex * GpuTimestampsPerFrame;
    const SIZE_T offset = (SIZE_T)slot * sizeof(UINT64);
    const D3D12_RANGE readRange = { offset,
                                    offset + 2 * sizeof(UINT64) };

    void* mapped = nullptr;
    if (FAILED(mGpuTimingReadback->Map(0, &readRange, &mapped)) ||
        mapped == nullptr)
    {
        return;
    }

    const UINT64* stamps = reinterpret_cast<const UINT64*>(
        reinterpret_cast<const BYTE*>(mapped) + offset);
    const UINT64 begin = stamps[0];
    const UINT64 end = stamps[1];
    const D3D12_RANGE writeRange = { 0, 0 };
    mGpuTimingReadback->Unmap(0, &writeRange);

    if (end <= begin || begin == 0)
        return;

    const float milliseconds =
        (float)(end - begin) * 1000.0f / (float)mGpuTimestampFrequency;
    mGpuFrameMs = mGpuFrameMs > 0.0f
        ? mGpuFrameMs * 0.85f + milliseconds * 0.15f
        : milliseconds;
}

void LitShapesApp::DrawShadowPass()
{
    if (!mShadowsEnabled || mShadowMap == nullptr || mShadowMapSrv == 0)
        return;

    TransitionResource(mShadowMap.Get(),
                       D3D12_RESOURCE_STATE_COMMON,
                       D3D12_RESOURCE_STATE_DEPTH_WRITE);

    D3D12_VIEWPORT viewport = {
        0.0f, 0.0f, (float)mShadowMapSize, (float)mShadowMapSize, 0.0f, 1.0f };
    D3D12_RECT scissor = { 0, 0, (LONG)mShadowMapSize, (LONG)mShadowMapSize };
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

    const float nightLift =
        1.0f + (mDayKeys.NightExposureLift - 1.0f) * (1.0f - mDaylight);
    const uint32_t bloomIndex = mBloomEnabled ? mBloomSrvs[0] : mSceneColorSrv;
    mCommandList->SetPipelineState(mPSOs["pp_composite"].Get());
    bindPostCB(mSceneColorSrv, bloomIndex,
               XMFLOAT4(mBloomEnabled ? mBloomIntensity : 0.0f,
                        mExposure * nightLift,
                        (mDebugShadowMap && mShadowsEnabled) ? 1.0f : 0.0f,
                        mDaylight));
    drawFullscreen();
}
