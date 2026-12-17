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

void LitShapesApp::CreateRtvAndDsvDescriptorHeaps()
{
    // Swap-chain buffers, the HDR scene target and the bloom mip chain.
    mRtvHeap.Init(md3dDevice.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
                  SwapChainBufferCount + 1 + BloomLevels);
    // Depth buffer plus the shadow map (M3).
    mDsvHeap.Init(md3dDevice.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 2);
}

void LitShapesApp::BuildCbvSrvUavDescriptorHeap()
{
    CbvSrvUavHeap& cbvSrvUavHeap = CbvSrvUavHeap::Get();
    cbvSrvUavHeap.Init(md3dDevice.Get(), CBV_SRV_UAV_HEAP_CAPACITY);

    // S1: reserve bindless index 0 as the "no texture" sentinel before ImGui or
    // any SRV can claim it, so shaders can test `DiffuseMapIndex != 0`.
    (void)cbvSrvUavHeap.NextFreeIndex();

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
