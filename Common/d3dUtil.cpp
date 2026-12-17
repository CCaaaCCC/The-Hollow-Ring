
#include "d3dUtil.h"
#include "MeshGen.h"
#include "LoadM3d.h"
#include <comdef.h>
#include <cstdlib>
#include <fstream>

using Microsoft::WRL::ComPtr;
using namespace DirectX;
using namespace DirectX::PackedVector;

namespace
{
    // S1: parse the optional trailing manifest columns. Old 5-column lines
    // simply leave the defaults (legacy heuristic / no emissive / no texture).
    void ParseTxtModelPartMetadata(std::istringstream& stream, TxtModelPart& part)
    {
        std::string token;
        while(stream >> token)
        {
            if(token.rfind("surface=", 0) == 0)
                part.SurfaceType = std::atoi(token.c_str() + 8);
            else if(token.rfind("emissive=", 0) == 0)
                part.Emissive = (float)std::atof(token.c_str() + 9);
            else if(token.rfind("tex=", 0) == 0)
                part.TextureSet = token.substr(4);
        }
    }
}

void d3dUtil::WriteBinaryToFile(IDxcBlob* blob, const std::wstring& filename)
{
    std::ofstream fout(filename, std::ios::binary);
    fout.write((char*)blob->GetBufferPointer(), blob->GetBufferSize());
    fout.close();
}

bool d3dUtil::IsKeyDown(int vkeyCode)
{
    return (GetAsyncKeyState(vkeyCode) & 0x8000) != 0;
}

// See "HLSL Compiler | Michael Dougherty | DirectX Developer Day"
// https://www.youtube.com/watch?v=tyyKeTsdtmo
ComPtr<IDxcBlob> d3dUtil::CompileShader(
    const std::wstring& filename,
    std::vector<LPCWSTR>& compileArgs)
{
    static ComPtr<IDxcUtils> utils = nullptr;
    static ComPtr<IDxcCompiler3> compiler = nullptr;
    static ComPtr<IDxcIncludeHandler> defaultIncludeHandler = nullptr;

    if(!std::filesystem::exists(filename))
    {
        std::wstring msg = filename + L" not found.";
        OutputDebugStringW(msg.c_str());
        MessageBox(0, msg.c_str(), 0, 0);
    }

    // Only need one of these.
    if (compiler == nullptr)
    {
        ThrowIfFailed(DxcCreateInstance(
            CLSID_DxcUtils, IID_PPV_ARGS(&utils)));
        ThrowIfFailed(DxcCreateInstance(
            CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)));
        ThrowIfFailed(utils->CreateDefaultIncludeHandler(
            &defaultIncludeHandler));
    }

    // Use IDxcUtils to load the text file.
    uint32_t codePage = CP_UTF8;
    ComPtr<IDxcBlobEncoding> sourceBlob = nullptr;
    ThrowIfFailed(utils->LoadFile(filename.c_str(), &codePage, &sourceBlob));

    // Create a DxcBuffer buffer to the source code.
    DxcBuffer sourceBuffer;
    sourceBuffer.Ptr = sourceBlob->GetBufferPointer();
    sourceBuffer.Size = sourceBlob->GetBufferSize();
    sourceBuffer.Encoding = 0;

    ComPtr<IDxcResult> result = nullptr;
    HRESULT hr = compiler->Compile(
        &sourceBuffer,               // source code
        compileArgs.data(),          // arguments
        (UINT)compileArgs.size(),    // argument count
        defaultIncludeHandler.Get(), // include handler
        IID_PPV_ARGS(result.GetAddressOf())); // output

    if(SUCCEEDED(hr))
        result->GetStatus(&hr);

    // Get errors and output them if any.
    ComPtr<IDxcBlobUtf8> errorMsgs = nullptr;
    result->GetOutput(DXC_OUT_ERRORS, 
                      IID_PPV_ARGS(&errorMsgs), nullptr);

    if (errorMsgs && errorMsgs->GetStringLength())
    {
        std::wstring errorText = AnsiToWString(errorMsgs->GetStringPointer());

        // replace the hlsl.hlsl placeholder in the error string with the shader filename.
        std::wstring dummyFilename = L"hlsl.hlsl";
        errorText.replace(errorText.find(dummyFilename), dummyFilename.length(), filename);

        OutputDebugStringW(errorText.c_str());
        ThrowIfFailed(E_FAIL);
    }

    // Get the DX intermediate language, which the GPU driver will translate
    // into native GPU code.
    ComPtr<IDxcBlob> dxil = nullptr;
    ThrowIfFailed(result->GetOutput(DXC_OUT_OBJECT,
                  IID_PPV_ARGS(&dxil), nullptr));

#if defined(DEBUG) || defined(_DEBUG)  
    // Write PDB data for PIX debugging.
    const std::string pdbDirectory = "HLSL PDB/";
    if(!std::filesystem::exists(pdbDirectory))
    {
        std::filesystem::create_directory(pdbDirectory);
    }

    ComPtr<IDxcBlob> pdbData = nullptr;
    ComPtr<IDxcBlobUtf16> pdbPathFromCompiler = nullptr;
    ThrowIfFailed(result->GetOutput(DXC_OUT_PDB, IID_PPV_ARGS(&pdbData), &pdbPathFromCompiler));
    WriteBinaryToFile(pdbData.Get(), 
        AnsiToWString(pdbDirectory) + 
        std::wstring(pdbPathFromCompiler->GetStringPointer()));
#endif

    // Return the data blob containing the DXIL code.
    return dxil;
}

D3D12_GRAPHICS_PIPELINE_STATE_DESC d3dUtil::InitDefaultPso(DXGI_FORMAT rtvFormat, DXGI_FORMAT dsvFormat, 
    const std::vector<D3D12_INPUT_ELEMENT_DESC>& inputLayout, ID3D12RootSignature* rootSig, 
    IDxcBlob* vertexShader, IDxcBlob* pixelShader)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc;
    ZeroMemory(&psoDesc, sizeof(D3D12_GRAPHICS_PIPELINE_STATE_DESC));

    psoDesc.InputLayout = { inputLayout.data(), (UINT)inputLayout.size() };
    psoDesc.pRootSignature = rootSig;
    psoDesc.VS = ByteCodeFromBlob(vertexShader);
    psoDesc.PS = ByteCodeFromBlob(pixelShader);

    psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
    psoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
    psoDesc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
    psoDesc.SampleMask = UINT_MAX;
    psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    psoDesc.NumRenderTargets = 1;
    psoDesc.RTVFormats[0] = rtvFormat;
    psoDesc.SampleDesc.Count = 1;
    psoDesc.SampleDesc.Quality = 0;
    psoDesc.DSVFormat = dsvFormat;

    return psoDesc;
}

ComPtr<ID3D12Resource> d3dUtil::CreateRandomTexture(
    ID3D12Device* device, ResourceUploadBatch& resourceUpload,
    size_t width, size_t height)
{
    std::vector<XMCOLOR> initData(width * height);
    for(int i = 0; i < height; ++i)
    {
        for(int j = 0; j < width; ++j)
        {
            // Random vector in [0,1).
            DirectX::XMFLOAT4 v(
                MathHelper::RandF(), 
                MathHelper::RandF(), 
                MathHelper::RandF(), 
                MathHelper::RandF());

            initData[i * width + j] = XMCOLOR(v.x, v.y, v.z, v.w);
        }
    }

    D3D12_SUBRESOURCE_DATA subResourceData = {};
    subResourceData.pData = initData.data();
    subResourceData.RowPitch = width * sizeof(XMCOLOR);
    subResourceData.SlicePitch = subResourceData.RowPitch * width;

    ComPtr<ID3D12Resource> randomTex;
    ThrowIfFailed(CreateTextureFromMemory(device,
                  resourceUpload,
                  width, height,
                  DXGI_FORMAT_R8G8B8A8_UNORM,
                  subResourceData,
                  &randomTex));

    return randomTex;
}

std::unique_ptr<MeshGeometry> d3dUtil::BuildShapeGeometry(ID3D12Device* device, DirectX::ResourceUploadBatch& uploadBatch, bool useIndex32)
{
    MeshGen meshGen;
    MeshGenData box = meshGen.CreateBox(1.0f, 1.0f, 1.0f, 3);
    MeshGenData grid = meshGen.CreateGrid(20.0f, 30.0f, 30, 20);
    MeshGenData sphere = meshGen.CreateSphere(0.5f, 20, 20);
    MeshGenData cylinder = meshGen.CreateCylinder(0.5f, 0.3f, 3.0f, 20, 20);
    // Ground/telegraph quads are authored around the origin so a translation
    // lands the effect centre exactly on its world position.
    MeshGenData quad = meshGen.CreateQuad(-0.5f, 0.5f, 1.0f, 1.0f, 0.0f);

    //
    // We are concatenating all the geometry into one big vertex/index buffer.  So
    // define the regions in the buffer each submesh covers.
    //
    MeshGenData compositeMesh;
    SubmeshGeometry boxSubmesh = compositeMesh.AppendSubmesh(box);
    SubmeshGeometry gridSubmesh = compositeMesh.AppendSubmesh(grid);
    SubmeshGeometry sphereSubmesh = compositeMesh.AppendSubmesh(sphere);
    SubmeshGeometry cylinderSubmesh = compositeMesh.AppendSubmesh(cylinder);
    SubmeshGeometry quadSubmesh = compositeMesh.AppendSubmesh(quad);

    // Extract the vertex elements we are interested into our vertex buffer. 
    std::vector<ModelVertex> vertices(compositeMesh.Vertices.size());
    for(size_t i = 0; i < compositeMesh.Vertices.size(); ++i)
    {
        vertices[i].Pos = compositeMesh.Vertices[i].Position;
        vertices[i].Normal = compositeMesh.Vertices[i].Normal;
        vertices[i].TexC = compositeMesh.Vertices[i].TexC;
        vertices[i].TangentU = compositeMesh.Vertices[i].TangentU;
    }

    const uint32_t indexCount = (UINT)compositeMesh.Indices32.size();

    const UINT indexElementByteSize = useIndex32 ? sizeof(uint32_t) : sizeof(uint16_t);
    const UINT vbByteSize = (UINT)vertices.size() * sizeof(ModelVertex);
    const UINT ibByteSize = indexCount * indexElementByteSize;

    const byte* indexData = useIndex32 ?
        reinterpret_cast<byte*>(compositeMesh.Indices32.data()) :
        reinterpret_cast<byte*>(compositeMesh.GetIndices16().data());

    auto geo = std::make_unique<MeshGeometry>();
    geo->Name = "shapeGeo";

    geo->VertexBufferCPU.resize(vbByteSize);
    CopyMemory(geo->VertexBufferCPU.data(), vertices.data(), vbByteSize);

    geo->IndexBufferCPU.resize(ibByteSize);
    CopyMemory(geo->IndexBufferCPU.data(), indexData, ibByteSize);

    CreateStaticBuffer(device, uploadBatch,
                       vertices.data(), vertices.size(), sizeof(ModelVertex),
                       D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, &geo->VertexBufferGPU);

    CreateStaticBuffer(device, uploadBatch,
                       indexData, indexCount, indexElementByteSize,
                       D3D12_RESOURCE_STATE_INDEX_BUFFER, &geo->IndexBufferGPU);

    geo->VertexByteStride = sizeof(ModelVertex);
    geo->VertexBufferByteSize = vbByteSize;
    geo->IndexFormat = useIndex32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT;
    geo->IndexBufferByteSize = ibByteSize;

    geo->DrawArgs["box"] = boxSubmesh;
    geo->DrawArgs["grid"] = gridSubmesh;
    geo->DrawArgs["sphere"] = sphereSubmesh;
    geo->DrawArgs["cylinder"] = cylinderSubmesh;
    geo->DrawArgs["quad"] = quadSubmesh;

    return geo;
}

std::unique_ptr<MeshGeometry> d3dUtil::BuildSkullGeometry(ID3D12Device* device, DirectX::ResourceUploadBatch& uploadBatch)
{
    // S0.5: prefer the project-owned gothic skull and fall back to the
    // original book sample (kept unmodified) when the new asset is missing.
    auto geo = BuildTxtModelGeometry(device, uploadBatch,
        "Models/skull/skull_00.txt", "skullGeo", "skull");
    if(geo == nullptr)
        geo = BuildTxtModelGeometry(device, uploadBatch,
            "Models/skull.txt", "skullGeo", "skull");
    if(geo == nullptr)
        MessageBox(0, L"Models/skull/skull_00.txt and Models/skull.txt not found.", 0, 0);
    return geo;
}

std::unique_ptr<MeshGeometry> d3dUtil::BuildTxtModelGeometry(
    ID3D12Device* device,
    DirectX::ResourceUploadBatch& uploadBatch,
    const std::string& filename,
    const std::string& geoName,
    const std::string& submeshName)
{
    std::ifstream fin(filename);

    if(!fin)
        return nullptr;

    UINT vcount = 0;
    UINT tcount = 0;
    std::string ignore;

    fin >> ignore >> vcount;
    fin >> ignore >> tcount;
    fin >> ignore >> ignore >> ignore >> ignore;

    if(!fin || vcount == 0 || tcount == 0)
        return nullptr;

    XMFLOAT3 vMinf3(+MathHelper::Infinity, +MathHelper::Infinity, +MathHelper::Infinity);
    XMFLOAT3 vMaxf3(-MathHelper::Infinity, -MathHelper::Infinity, -MathHelper::Infinity);

    XMVECTOR vMin = XMLoadFloat3(&vMinf3);
    XMVECTOR vMax = XMLoadFloat3(&vMaxf3);

    std::vector<ModelVertex> vertices(vcount);
    for(UINT i = 0; i < vcount; ++i)
    {
        fin >> vertices[i].Pos.x >> vertices[i].Pos.y >> vertices[i].Pos.z;
        fin >> vertices[i].Normal.x >> vertices[i].Normal.y >> vertices[i].Normal.z;

        XMVECTOR P = XMLoadFloat3(&vertices[i].Pos);

        // Project point onto unit sphere and generate spherical texture coordinates.
        XMFLOAT3 spherePos;
        XMStoreFloat3(&spherePos, XMVector3Normalize(P));

        XMVECTOR N = XMLoadFloat3(&vertices[i].Normal);

        // Generate a tangent vector so normal mapping works.  We aren't applying
        // a texture map to the skull, so we just need any tangent vector so that
        // the math works out to give us the original interpolated vertex normal.
        XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
        if(fabsf(XMVectorGetX(XMVector3Dot(N, up))) < 1.0f - 0.001f)
        {
            XMVECTOR T = XMVector3Normalize(XMVector3Cross(up, N));
            XMStoreFloat3(&vertices[i].TangentU, T);
        }
        else
        {
            up = XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f);
            XMVECTOR T = XMVector3Normalize(XMVector3Cross(N, up));
            XMStoreFloat3(&vertices[i].TangentU, T);
        }

        // The skull mesh does not have defined texture coordinates, but 
        // we can auto generate some. We generate sphereical projection
        // texture coordinates by projecting the vertices onto the unit
        // sphere. Because the skull is not a sphere, there will be some
        // distortion from this transformation, but it gives reasonable 
        // texture coordinates when we have none.

        float theta = atan2f(spherePos.z, spherePos.x);

        // Put in [0, 2pi].
        if(theta < 0.0f)
            theta += XM_2PI;

        float phi = acosf(spherePos.y);

        float u = theta / (2.0f*XM_PI);
        float v = phi / XM_PI;

        vertices[i].TexC = { u, v };

        vMin = XMVectorMin(vMin, P);
        vMax = XMVectorMax(vMax, P);
    }

    BoundingBox bounds;
    XMStoreFloat3(&bounds.Center, 0.5f*(vMin + vMax));
    XMStoreFloat3(&bounds.Extents, 0.5f*(vMax - vMin));

    fin >> ignore;
    fin >> ignore;
    fin >> ignore;

    std::vector<std::int32_t> indices(3 * tcount);
    for(UINT i = 0; i < tcount; ++i)
    {
        fin >> indices[i * 3 + 0] >> indices[i * 3 + 1] >> indices[i * 3 + 2];
    }

    fin.close();


    const UINT vbByteSize = (UINT)vertices.size() * sizeof(ModelVertex);

    const UINT ibByteSize = (UINT)indices.size() * sizeof(std::int32_t);

    auto geo = std::make_unique<MeshGeometry>();
    geo->Name = geoName;

    geo->VertexBufferCPU.resize(vbByteSize);
    CopyMemory(geo->VertexBufferCPU.data(), vertices.data(), vbByteSize);

    geo->IndexBufferCPU.resize(ibByteSize);
    CopyMemory(geo->IndexBufferCPU.data(), indices.data(), ibByteSize);

    CreateStaticBuffer(device, uploadBatch,
                       vertices.data(), vertices.size(), sizeof(ModelVertex),
                       D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, &geo->VertexBufferGPU);

    CreateStaticBuffer(device, uploadBatch,
                       indices.data(), indices.size(), sizeof(std::uint32_t),
                       D3D12_RESOURCE_STATE_INDEX_BUFFER, &geo->IndexBufferGPU);

    geo->VertexByteStride = sizeof(ModelVertex);
    geo->VertexBufferByteSize = vbByteSize;
    geo->IndexFormat = DXGI_FORMAT_R32_UINT;
    geo->IndexBufferByteSize = ibByteSize;

    SubmeshGeometry submesh;
    submesh.IndexCount = (UINT)indices.size();
    submesh.StartIndexLocation = 0;
    submesh.BaseVertexLocation = 0;
    submesh.VertexCount = (UINT)vertices.size();
    submesh.Bounds = bounds;

    geo->DrawArgs[submeshName] = submesh;

    return geo;
}

std::vector<TxtModelPart> d3dUtil::BuildTxtModelGeometrySet(
    ID3D12Device* device,
    DirectX::ResourceUploadBatch& uploadBatch,
    const std::string& manifestFilename,
    const std::string& geoNamePrefix)
{
    std::vector<TxtModelPart> parts;

    std::ifstream manifest(manifestFilename);
    if(!manifest)
        return parts;

    const std::filesystem::path manifestDir = std::filesystem::path(manifestFilename).parent_path();

    std::string line;
    UINT partIndex = 0;
    while(std::getline(manifest, line))
    {
        if(line.empty() || line[0] == '#')
            continue;

        std::istringstream stream(line);
        std::string file;
        if(!(stream >> file))
            continue;

        TxtModelPart part;
        if(!(stream >> part.DiffuseAlbedo.x >> part.DiffuseAlbedo.y
                    >> part.DiffuseAlbedo.z >> part.Roughness))
            continue;
        part.DiffuseAlbedo.w = 1.0f;
        ParseTxtModelPartMetadata(stream, part);

        const std::string path = (manifestDir / file).string();
        const std::string geoName = geoNamePrefix + std::to_string(partIndex);
        part.Geometry = BuildTxtModelGeometry(device, uploadBatch, path, geoName, "model");
        if(part.Geometry == nullptr)
            continue;

        parts.push_back(std::move(part));
        ++partIndex;
    }

    return parts;
}

namespace
{
    bool LoadSkinnedRigFile(const std::string& filename, SkinnedData& skinInfo,
                            std::vector<std::string>& clipNames)
    {
        std::ifstream fin(filename);
        if(!fin)
            return false;

        std::string token;
        UINT boneCount = 0;
        if(!(fin >> token >> boneCount) || token != "BoneCount:" || boneCount == 0)
            return false;
        if(!(fin >> token >> token) || token != "{")
            return false;

        std::vector<int> parents(boneCount);
        std::vector<XMFLOAT4X4> offsets(boneCount);
        for(UINT i = 0; i < boneCount; ++i)
        {
            UINT index = 0;
            int parent = -1;
            fin >> index >> parent;
            if(!fin || index != i)
                return false;

            for(int r = 0; r < 4; ++r)
                for(int c = 0; c < 4; ++c)
                    fin >> offsets[i](r, c);

            if(!fin || parent >= (int)i)
                return false;
            parents[i] = parent;
        }

        // Bone offsets are consumed by the shader as-is; this loader only
        // requires the parent list to be topological (parents before children).
        if(!(fin >> token) || token != "}")
            return false;

        UINT clipCount = 0;
        if(!(fin >> token >> clipCount) || token != "ClipCount:")
            return false;

        std::unordered_map<std::string, AnimationClip> animations;
        clipNames.clear();
        for(UINT ci = 0; ci < clipCount; ++ci)
        {
            std::string clipName;
            if(!(fin >> token >> clipName) || token != "Clip")
                return false;
            if(!(fin >> token) || token != "{")
                return false;

            AnimationClip clip;
            clip.BoneAnimations.resize(boneCount);
            for(UINT bi = 0; bi < boneCount; ++bi)
            {
                UINT boneIndex = 0;
                UINT keyCount = 0;
                if(!(fin >> token >> boneIndex) || token != "Bone" || boneIndex != bi)
                    return false;
                if(!(fin >> token >> keyCount) || token != "Keys:")
                    return false;
                if(!(fin >> token) || token != "{" || keyCount < 2)
                    return false;

                BoneAnimation& animation = clip.BoneAnimations[bi];
                animation.Keyframes.resize(keyCount);
                for(UINT k = 0; k < keyCount; ++k)
                {
                    Keyframe& keyframe = animation.Keyframes[k];
                    fin >> keyframe.TimePos;
                    fin >> keyframe.Translation.x >> keyframe.Translation.y >> keyframe.Translation.z;
                    fin >> keyframe.Scale.x >> keyframe.Scale.y >> keyframe.Scale.z;
                    fin >> keyframe.RotationQuat.x >> keyframe.RotationQuat.y
                        >> keyframe.RotationQuat.z >> keyframe.RotationQuat.w;
                }
                if(!fin)
                    return false;
                if(!(fin >> token) || token != "}")
                    return false;
            }

            if(!(fin >> token) || token != "}")
                return false;

            animations[clipName] = clip;
            clipNames.push_back(clipName);
        }

        skinInfo.Set(parents, offsets, animations);
        return true;
    }
}

std::unique_ptr<MeshGeometry> d3dUtil::BuildSkinnedTxtModelGeometry(
    ID3D12Device* device,
    DirectX::ResourceUploadBatch& uploadBatch,
    const std::string& filename,
    const std::string& geoName,
    const std::string& submeshName)
{
    std::ifstream fin(filename);
    if(!fin)
        return nullptr;

    std::string token;
    UINT vcount = 0;
    UINT tcount = 0;
    UINT skinCount = 0;
    if(!(fin >> token >> vcount) || token != "VertexCount:")
        return nullptr;
    if(!(fin >> token >> tcount) || token != "TriangleCount:")
        return nullptr;
    if(!(fin >> token >> skinCount) || token != "SkinCount:")
        return nullptr;
    if(skinCount != 4 || vcount == 0 || tcount == 0)
        return nullptr;

    // VertexList (pos, normal, weights, joints) plus the opening brace.
    if(!(fin >> token >> token >> token >> token >> token >> token))
        return nullptr;

    XMFLOAT3 vMinf3(+MathHelper::Infinity, +MathHelper::Infinity, +MathHelper::Infinity);
    XMFLOAT3 vMaxf3(-MathHelper::Infinity, -MathHelper::Infinity, -MathHelper::Infinity);
    XMVECTOR vMin = XMLoadFloat3(&vMinf3);
    XMVECTOR vMax = XMLoadFloat3(&vMaxf3);

    std::vector<SkinnedModelVertex> vertices(vcount);
    for(UINT i = 0; i < vcount; ++i)
    {
        int indices[4] = {};
        float w3 = 0.0f;
        fin >> vertices[i].Pos.x >> vertices[i].Pos.y >> vertices[i].Pos.z;
        fin >> vertices[i].Normal.x >> vertices[i].Normal.y >> vertices[i].Normal.z;
        fin >> vertices[i].BoneWeights.x >> vertices[i].BoneWeights.y
            >> vertices[i].BoneWeights.z >> w3;
        fin >> indices[0] >> indices[1] >> indices[2] >> indices[3];
        if(!fin)
            return nullptr;

        for(int k = 0; k < 4; ++k)
        {
            if(indices[k] < 0 || indices[k] > 255)
                return nullptr;
            vertices[i].BoneIndices[k] = (uint8_t)indices[k];
        }

        XMVECTOR P = XMLoadFloat3(&vertices[i].Pos);
        vMin = XMVectorMin(vMin, P);
        vMax = XMVectorMax(vMax, P);
    }

    BoundingBox bounds;
    XMStoreFloat3(&bounds.Center, 0.5f * (vMin + vMax));
    XMStoreFloat3(&bounds.Extents, 0.5f * (vMax - vMin));

    if(!(fin >> token >> token >> token) || token != "{")
        return nullptr;

    std::vector<std::uint32_t> indices(3 * (size_t)tcount);
    for(UINT i = 0; i < tcount * 3; ++i)
        fin >> indices[i];
    if(!fin)
        return nullptr;

    fin.close();

    const UINT vbByteSize = (UINT)vertices.size() * sizeof(SkinnedModelVertex);
    const UINT ibByteSize = (UINT)indices.size() * sizeof(std::uint32_t);

    auto geo = std::make_unique<MeshGeometry>();
    geo->Name = geoName;

    geo->VertexBufferCPU.resize(vbByteSize);
    CopyMemory(geo->VertexBufferCPU.data(), vertices.data(), vbByteSize);
    geo->IndexBufferCPU.resize(ibByteSize);
    CopyMemory(geo->IndexBufferCPU.data(), indices.data(), ibByteSize);

    CreateStaticBuffer(device, uploadBatch,
                       vertices.data(), vertices.size(), sizeof(SkinnedModelVertex),
                       D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, &geo->VertexBufferGPU);

    CreateStaticBuffer(device, uploadBatch,
                       indices.data(), indices.size(), sizeof(std::uint32_t),
                       D3D12_RESOURCE_STATE_INDEX_BUFFER, &geo->IndexBufferGPU);

    geo->VertexByteStride = sizeof(SkinnedModelVertex);
    geo->VertexBufferByteSize = vbByteSize;
    geo->IndexFormat = DXGI_FORMAT_R32_UINT;
    geo->IndexBufferByteSize = ibByteSize;

    SubmeshGeometry submesh;
    submesh.IndexCount = (UINT)indices.size();
    submesh.StartIndexLocation = 0;
    submesh.BaseVertexLocation = 0;
    submesh.VertexCount = (UINT)vertices.size();
    submesh.Bounds = bounds;
    geo->DrawArgs[submeshName] = submesh;

    return geo;
}

std::vector<TxtModelPart> d3dUtil::BuildSkinnedTxtModelGeometrySet(
    ID3D12Device* device,
    DirectX::ResourceUploadBatch& uploadBatch,
    const std::string& manifestFilename,
    const std::string& rigFilename,
    const std::string& geoNamePrefix,
    SkinnedData& skinInfo,
    std::vector<std::string>& clipNames)
{
    std::vector<TxtModelPart> parts;

    if(!LoadSkinnedRigFile(rigFilename, skinInfo, clipNames))
        return parts;
    if(skinInfo.BoneCount() == 0)
        return parts;

    std::ifstream manifest(manifestFilename);
    if(!manifest)
        return parts;

    const std::filesystem::path manifestDir = std::filesystem::path(manifestFilename).parent_path();

    std::string line;
    UINT partIndex = 0;
    while(std::getline(manifest, line))
    {
        if(line.empty() || line[0] == '#')
            continue;

        std::istringstream stream(line);
        std::string file;
        if(!(stream >> file))
            continue;

        TxtModelPart part;
        if(!(stream >> part.DiffuseAlbedo.x >> part.DiffuseAlbedo.y
                    >> part.DiffuseAlbedo.z >> part.Roughness))
            continue;
        part.DiffuseAlbedo.w = 1.0f;
        ParseTxtModelPartMetadata(stream, part);

        const std::string path = (manifestDir / file).string();
        const std::string geoName = geoNamePrefix + std::to_string(partIndex);
        part.Geometry = BuildSkinnedTxtModelGeometry(device, uploadBatch, path, geoName, "model");
        if(part.Geometry == nullptr)
            continue;

        parts.push_back(std::move(part));
        ++partIndex;
    }

    return parts;
}

std::unique_ptr<MeshGeometry> d3dUtil::LoadSimpleModelGeometry(
    ID3D12Device* device, 
    DirectX::ResourceUploadBatch& uploadBatch,
    const std::string& filename, 
    const std::string& geoName, 
    bool useIndex32)
{
    std::vector<M3DLoader::Vertex> m3dVertices;
    std::vector<UINT> indices32;
    std::vector<M3DLoader::Subset> subsets;
    std::vector<M3DLoader::M3dMaterial> mats;

    M3DLoader loader;
    loader.LoadM3d(filename, m3dVertices, indices32, subsets, mats);

    // Assume simple model has one subset and one material.
    assert(subsets.size() == 1);
    assert(mats.size() == 1);

    XMFLOAT3 vMinf3(+MathHelper::Infinity, +MathHelper::Infinity, +MathHelper::Infinity);
    XMFLOAT3 vMaxf3(-MathHelper::Infinity, -MathHelper::Infinity, -MathHelper::Infinity);

    XMVECTOR vMin = XMLoadFloat3(&vMinf3);
    XMVECTOR vMax = XMLoadFloat3(&vMaxf3);

    std::vector<ModelVertex> vertices(m3dVertices.size());
    for(UINT i = 0; i < m3dVertices.size(); ++i)
    {
        XMVECTOR P = XMLoadFloat3(&m3dVertices[i].Pos);

        vertices[i].Pos = m3dVertices[i].Pos;
        vertices[i].Normal = m3dVertices[i].Normal;
        vertices[i].TangentU = XMFLOAT3(m3dVertices[i].TangentU.x, m3dVertices[i].TangentU.y, m3dVertices[i].TangentU.z);
        vertices[i].TexC = m3dVertices[i].TexC;

        vMin = XMVectorMin(vMin, P);
        vMax = XMVectorMax(vMax, P);
    }

    BoundingBox bounds;
    XMStoreFloat3(&bounds.Center, 0.5f*(vMin + vMax));
    XMStoreFloat3(&bounds.Extents, 0.5f*(vMax - vMin));

    const UINT indexElementByteSize = useIndex32 ? sizeof(uint32_t) : sizeof(uint16_t);
    const UINT vbByteSize = (UINT)vertices.size() * sizeof(ModelVertex);
    const UINT ibByteSize = (UINT)indices32.size() * indexElementByteSize;

    auto geo = std::make_unique<MeshGeometry>();
    geo->Name = geoName;

    geo->VertexBufferCPU.resize(vbByteSize);
    CopyMemory(geo->VertexBufferCPU.data(), vertices.data(), vbByteSize);

    CreateStaticBuffer(device, uploadBatch,
                       vertices.data(), vertices.size(), sizeof(ModelVertex),
                       D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, &geo->VertexBufferGPU);

    if(useIndex32)
    {
        geo->IndexBufferCPU.resize(ibByteSize);
        CopyMemory(geo->IndexBufferCPU.data(), indices32.data(), ibByteSize);

        CreateStaticBuffer(
            device, uploadBatch,
            indices32.data(), indices32.size(), sizeof(uint32_t),
            D3D12_RESOURCE_STATE_INDEX_BUFFER, &geo->IndexBufferGPU);
    }
    else
    {
        std::vector<USHORT> indices16(indices32.size());
        std::transform(std::begin(indices32), std::end(indices32), std::begin(indices16), [](UINT x)
        {
            return static_cast<USHORT>(x);
        });

        geo->IndexBufferCPU.resize(ibByteSize);
        CopyMemory(geo->IndexBufferCPU.data(), indices16.data(), ibByteSize);

        CreateStaticBuffer(
            device, uploadBatch,
            indices16.data(), indices16.size(), sizeof(uint16_t),
            D3D12_RESOURCE_STATE_INDEX_BUFFER, &geo->IndexBufferGPU);
    }

    geo->VertexByteStride = sizeof(ModelVertex);
    geo->VertexBufferByteSize = vbByteSize;
    geo->IndexFormat = useIndex32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT;
    geo->IndexBufferByteSize = ibByteSize;

    SubmeshGeometry submesh;
    submesh.IndexCount = (UINT)indices32.size();
    submesh.StartIndexLocation = 0;
    submesh.BaseVertexLocation = 0;
    submesh.VertexCount = (UINT)vertices.size();
    submesh.Bounds = bounds;

    geo->DrawArgs["subset0"] = submesh;

    return geo;
}


std::vector<float> d3dUtil::CalcGaussWeights(float sigma)
{
    float twoSigma2 = 2.0f*sigma*sigma;

    // Estimate the blur radius based on sigma since sigma controls the "width" of the bell curve.
    // For example, for sigma = 3, the width of the bell curve is 
    int blurRadius = (int)ceil(2.0f * sigma);

    std::vector<float> weights;
    weights.resize(2 * blurRadius + 1);

    float weightSum = 0.0f;

    for(int i = -blurRadius; i <= blurRadius; ++i)
    {
        float x = (float)i;

        weights[i + blurRadius] = expf(-x*x / twoSigma2);

        weightSum += weights[i + blurRadius];
    }

    // Divide by the sum so all the weights add up to 1.0.
    for(int i = 0; i < weights.size(); ++i)
    {
        weights[i] /= weightSum;
    }

    return weights;
}

std::wstring DxException::ToString()const
{
    // Get the string description of the error code.
    _com_error err(ErrorCode);
    std::wstring msg = err.ErrorMessage();

    return FunctionName + L" failed in " + Filename + L"; line " + std::to_wstring(LineNumber) + L"; error: " + msg;
}

