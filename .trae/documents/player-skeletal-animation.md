# 玩家骑士骨骼蒙皮动画方案

> **历史设计文档（非当前规范）**：本文记录当时的分析与方案，部分数值、流程和模型决策已被后续实现取代；当前状态请以 [README.md](../../README.md) 和 [AGENTS.md](../../AGENTS.md) 为准。

## 1. 摘要

把玩家骑士从「按材质色组合并的静态网格 + 整体起伏/转向」升级为**骨骼蒙皮角色**：

* 在 `tools/blender_assets.py` 中保留现有骑士外观，为其添加约 21 根骨骼、刚性蒙皮权重和 6 个动画片段（Idle / Walk / Run / Attack / Cast / Hit）。
* 扩展 `tools/glb_to_model.py`，从 GLB 中导出蒙皮顶点、骨架（逆绑定矩阵）和动画关键帧，生成项目自有文本格式。
* 运行时新增 GPU 蒙皮渲染路径（新顶点布局、`SKINNED` Shader、新 PSO、b2 骨骼常量缓冲），并实现动画状态机与多片段权重混合。
* 由现有游戏事件（`MeleeSwung` / `BoltFired` / `PlayerHit`）驱动一次性动作，移动速度驱动 Idle/Walk/Run 混合。
* 保留旧静态骑士和程序化幽灵作为回退路径，模型/骨架缺失时不崩溃。

本次**不包含**：死亡/倒地、冲刺专用动画、根运动（root motion）、动画帧驱动的攻击判定（攻击判定仍保持现有即时逻辑）。这些作为后续扩展。

***

## 2. 现状分析

### 2.1 当前玩家表现

* 玩家模型由 `Models/player/manifest.txt` 描述，按材质颜色拆成 7 个 `player_XX.txt` 静态网格；`d3dUtil::BuildTxtModelGeometrySet()` 加载后每个色组一个 `RenderItem`（[d3dUtil.cpp](file:///d:/3d_projects/02/Common/d3dUtil.cpp#L398-L440)）。
* 所有部件共享同一个世界矩阵，`UpdateKnightVisuals()` 只做整体上下浮动、前倾、平滑转向；挥剑时用 `swingSweep` 让**整个身体**转一下（[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L1790-L1834)）。
* 地面弧光 `FX_SLASH` 由 `mSwingTimer` 驱动（[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L2123-L2143)），`mSwingTimer` 在 `MeleeSwung` 事件中设为 0.22 秒（[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L3137-L3140)）。
* 模型没有手臂/武器/腿部独立节点，因此无法只挥动手臂或迈步。

### 2.2 引擎中已存在但未接线的蒙皮能力

* `Common/SkinnedData.h/.cpp`：关键帧、`BoneAnimation`、`AnimationClip`、`SkinnedData::GetFinalTransforms()`，与 Frank Luna 书中的 m3d 蒙皮方案一致。
* `Common/LoadM3d.h/.cpp`：m3d 文本格式加载器（含 `SkinnedVertex` 和骨骼/动画解析）。
* `Shaders/Common.hlsl`：`ApplySkinning()` 已实现 3 权重 + 4 索引的线性混合蒙皮。
* `Shaders/SharedTypes.h`：`DEFINE_CBUFFER(SkinnedCB, b2) { float4x4 gBoneTransforms[96]; }`。
* 当前 `C8_LitShapes` **没有使用**上述能力：`BasicLit.hlsl` 只有 POSITION/NORMAL，PSO 输入布局没有 WEIGHTS/BONEINDICES，根签名只有 b0/b1，资源管线也没有骨骼 CB。

结论：采用「骨骼蒙皮」路线不需要重造引擎级动画系统，只需把这条已存在的书内管线接通，并补齐资产导出与状态机。

### 2.3 资产管线

* `tools/blender_assets.py`：程序化建模。`Builder` 按材质把几何合并到 `self.geo`，`emit()` 每种材质生成一个 Blender 对象；骑士由 `build_knight()` 用 box/cyl/sphere 拼成（[blender\_assets.py](file:///d:/3d_projects/02/tools/blender_assets.py#L436-L487)）。
* `tools/glb_to_model.py`：读取 GLB 的 POSITION/NORMAL，按材质色合并，镜像 X、缩放到 1.8 m、脚底落到 y=0，输出 `player_XX.txt` + `manifest.txt`（[glb\_to\_model.py](file:///d:/3d_projects/02/tools/glb_to_model.py#L109-L269)）。
* 转换器目前**完全忽略** `skins` / `JOINTS_0` / `WEIGHTS_0` / `animations`。
* Blender 5.1 已安装在本机（`C:\Program Files\Blender Foundation\Blender 5.1`），glTF 导出器默认 `export_animation_mode='ACTIONS'`，会把 NLA 轨道上的动作导出为独立动画。
* `Models/src/knight_vaporworks.glb` 是旧版已绑定骑士（24 骨 + 1 段动画），仅作参考，不采用。
* 构建脚本会复制 `Models/player/*.txt` 到 `bin/Models/player/`（[build\_C8.bat](file:///d:/3d_projects/02/build_C8.bat#L31-L35)）。

### 2.4 渲染管线约束

* 根签名：`GFX_ROOT_ARG_OBJECT_CBV(b0)`、`GFX_ROOT_ARG_PASS_CBV(b1)`、材质 SRV(t0)、实例 SRV(t1)（[FrameResource.h](file:///d:/3d_projects/02/Demos/C8_LitShapes/FrameResource.h#L12-L19)、[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L694-L726)）。
* 每对象常量由 `GraphicsMemory` 每帧分配，`RenderItem::MemHandleToObjectCB` 保存句柄（[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L490-L509)）。
* 绘制按 `RenderLayer` 分层，Opaque 层用 `opaque` PSO 一次性绘制（[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L305-L380)）。
* `SkinnedCB` 为 96 × 64 = 6144 字节，远低于 64 KB CB 上限；骨骼数远小于 96。

***

## 3. 方案选择（参考成熟项目）

| 方案           | 行业实践                                                         | 本项目适配度                                                                 | 结论     |
| ------------ | ------------------------------------------------------------ | ---------------------------------------------------------------------- | ------ |
| 骨骼蒙皮 + 动画状态机 | Unity / Unreal / Godot 的标准角色动画做法：蒙皮网格 + 骨骼层级 + 动画片段 + 交叉淡入淡出 | 引擎已有 `SkinnedData`、`ApplySkinning`、`SkinnedCB`，只缺资产和接线；骑士为硬表面低模，刚性权重即可 | **采用** |
| 分件刚性绑定       | 低模/像素风常用：躯干/上臂/前臂等分别旋转                                       | 改动小，但每部件独立 draw call，关节有硬缝，扩展性差                                        | 不采用    |
| 顶点着色器按区域变形   | 少量特效或布料的局部变形                                                 | 无真实骨架权重，动作质量不可控                                                        | 不采用    |

参考实现要点（与成熟引擎一致）：

1. **资产与运行时分离**：Blender 中绑定骨架、蒙皮、制作片段；运行时只读骨骼矩阵和关键帧。
2. **GPU 蒙皮**：顶点属性带权重/索引，VS 中做 4 骨线性混合，避免每帧上传顶点。
3. **动画状态机**：基础移动层（Idle/Walk/Run）+ 一次性动作层（Attack/Cast/Hit），按权重混合，动作结束自动回到基础层。
4. **原地动画**：位移由 `SurvivalGame` 负责，动画不含根运动，避免与现有移动/碰撞冲突。

***

## 4. 详细改动

### 4.1 Blender 资产：给现有骑士加骨架与动画

文件：`tools/blender_assets.py`

#### 4.1.1 Builder 支持逐顶点骨骼标记

* 把 `self.geo` 的 bucket 从 `[verts, faces]` 扩展为 `[verts, faces, bones]`（`bones` 与 `verts` 一一对应，其他资产保持 `None`）。
* `_add(matname, verts, faces, bone=None)` 追加骨骼标签。
* `box()/cyl()/sphere()/torus()` 增加可选参数 `bone=None`，透传给 `_add()`。
* 非骑士资产不传 `bone`，`emit()` 忽略即可，不影响现有道具/僵尸。

#### 4.1.2 骨架定义（游戏空间，Y 向上，+Z 向前）

在 `build_knight()` 内定义 `b.rig = KNIGHT_BONES`。建议骨骼（名称 / 父级 / head / tail）：

| 骨骼           | 父级           | head                 | tail                 |
| ------------ | ------------ | -------------------- | -------------------- |
| Root         | -            | (0, 0, 0)            | (0, 0.96, 0)         |
| Hips         | Root         | (0, 0.96, 0)         | (0, 1.10, 0)         |
| Chest        | Hips         | (0, 1.10, 0)         | (0, 1.50, 0)         |
| Neck         | Chest        | (0, 1.50, 0)         | (0, 1.58, 0)         |
| Head         | Neck         | (0, 1.58, 0)         | (0, 1.85, 0)         |
| Shoulder.L/R | Chest        | (±0.13, 1.45, 0)     | (±0.285, 1.45, 0)    |
| UpperArm.L/R | Shoulder.L/R | (±0.285, 1.45, 0)    | (±0.305, 1.13, 0)    |
| Forearm.L/R  | UpperArm.L/R | (±0.305, 1.13, 0)    | (±0.325, 0.86, 0)    |
| Hand.L/R     | Forearm.L/R  | (±0.325, 0.86, 0)    | (±0.335, 0.76, 0)    |
| Thigh.L/R    | Hips         | (±0.125, 0.96, 0)    | (±0.13, 0.54, 0)     |
| Shin.L/R     | Thigh.L/R    | (±0.13, 0.54, 0)     | (±0.13, 0.10, 0)     |
| Foot.L/R     | Shin.L/R     | (±0.13, 0.10, 0)     | (±0.13, 0.065, 0.22) |
| Sword        | Hand.R       | (0.335, 0.90, 0.06)  | (0.335, 0.10, 0.06)  |
| Shield       | Forearm.L    | (-0.415, 1.05, 0.03) | (-0.45, 1.05, 0.03)  |

共约 21 根骨骼（含 Root），低于 Shader 上限 96。

#### 4.1.3 顶点→骨骼映射（刚性权重）

骑士是硬表面低模，采用**每个 primitive 100% 绑定一根骨骼**的刚性权重，避免自动权重在硬边处产生拉伸：

| 几何 primitive                     | 骨骼                      |      |
| -------------------------------- | ----------------------- | :--- |
| 双脚 box（y≈0.065）                  | Foot.L / Foot.R         |      |
| 小腿 cyl（y≈0.33）、膝盖 sphere（y≈0.54） | Shin.L / Shin.R         |      |
| 大腿 cyl（y≈0.75）                   | Thigh.L / Thigh.R       |      |
| 骨盆 box、腰带、腰扣                     | Hips                    |      |
| 胸甲 cyl、金色胸饰                      | Chest                   |      |
| 肩甲 sphere                        | Shoulder.L / Shoulder.R |      |
| 上臂 cyl                           | UpperArm.L / UpperArm.R |      |
| 前臂 cyl                           | Forearm.L / Forearm.R   |      |
| 手 box                            | Hand.L / Hand.R         |      |
| 颈部 cyl                           | Neck                    |      |
| 头盔 sphere、面罩、盔缨                  | Head                    |      |
| 披风上段                             | Chest；披风下段              | Hips |
| 剑柄/护手/剑身（x≈+0.335）               | Sword                   |      |
| 盾牌/盾环/盾心（x≈-0.415）               | Shield                  |      |

#### 4.1.4 `emit()` 生成骨架与蒙皮

在 `Builder.emit()`（或新增 `emit_rigged()`）中，当 `self.rig` 存在时：

1. 用 `to_blender`（现有 `Matrix.Rotation(PI*0.5, 4, 'X')`）把骨骼 head/tail 变换到 Blender Z-up 空间，创建 `bpy.data.armatures` + armature object，按父子关系建立 edit bones。
2. 对每种材质的 mesh object：
   * 为其骨骼标签创建 vertex group，`vg.add(indices, 1.0, 'REPLACE')`；
   * 添加 `ARMATURE` modifier 并指向骨架；
   * 设置 `ob.parent = armature`（两者都在原点，不需要 parent inverse）。
3. 其他资产不创建骨架，保持现状。

#### 4.1.5 动画片段（30 fps，片段从第 0 帧开始）

在骨架创建后生成 6 个 Action，并推入同名 NLA 轨道（每个 armature 一条轨道，片段从 0 开始），确保 glTF 导出为独立动画：

| 片段     | 帧数/时长      | 循环 | 内容                                   |
| ------ | ---------- | -- | ------------------------------------ |
| Idle   | 60f / 2.0s | 是  | 胸腔轻微起伏、头部微摆、持剑手臂放松                   |
| Walk   | 30f / 1.0s | 是  | 大腿前后 ±25°、小腿弯曲、手臂反向摆动、躯干轻微上下         |
| Run    | 18f / 0.6s | 是  | 大腿 ±40°、小腿弯曲更大、前倾约 8°、手臂摆动 ±35°      |
| Attack | 12f / 0.4s | 否  | 0–3f 抬剑后摆蓄力；4–7f 横向挥砍；8–11f 收势回 Idle |
| Cast   | 12f / 0.4s | 否  | 0–4f 抬手持剑蓄力；5–7f 向前推出；8–11f 收势       |
| Hit    | 9f / 0.3s  | 否  | 躯干后仰、头部顿挫、手臂外张、膝盖微屈                  |

* 用 pose bone 的 `rotation_quaternion` + `location` 打关键帧；`Sword`/`Shield` 跟随手部骨骼，无需单独关键帧。
* 片段均为原地动画；允许 Hips 有轻微上下/左右位移，Root 保持不动。
* 动作幅度以「挥剑方向与现有 `FX_SLASH` 弧光一致、脚不滑步」为验收标准；实现时用 Workbench 预览逐帧检查。

#### 4.1.6 glTF 导出

修改 `export_glb()`：

```python
bpy.ops.export_scene.gltf(
    filepath=path, export_format='GLB',
    use_selection=False, export_apply=True, export_yup=True,
    export_animations=True, export_animation_mode='ACTIONS',
    export_skins=True, export_force_sampling=True)
```

* `export_apply=True` 在导出蒙皮时会临时关闭 Armature modifier，不会烘焙掉蒙皮（已确认 Blender 5.1 导出器行为）。
* 保持 `export_yup=True`，现有静态模型朝向/比例不变。
* 仅骑士资产有骨架/动画；道具和僵尸仍走原来的静态路径。

***

### 4.2 转换器：输出蒙皮网格 + 骨架/动画文件

文件：`tools/glb_to_model.py`

#### 4.2.1 自动检测与输出目录

* 当 GLB 含 `skins` 时进入蒙皮导出模式；否则保持现有静态逻辑。
* 骑士转换命令改为输出到独立目录（保留旧静态模型作为回退）：

```bat
python tools/glb_to_model.py Models/src/blender/knight.glb Models/player_skinned --height 1.8 --prefix player
```

输出：

```text
Models/player_skinned/
  manifest.txt          # 与原格式一致
  player_00.txt ...     # 每个材质色组，带蒙皮顶点
  player_rig.txt        # 骨骼 + 动画片段
```

#### 4.2.2 坐标转换（关键）

现有 `bake_transform()` 会镜像 X、缩放、平移。蒙皮需要把同一变换应用到骨架：

* 构造行向量约定的 4×4 矩阵 `B`，其效果与现有 `xform(p)` 完全一致：
  * `x' = -(x - cx) * s`
  * `y' = (y - loY) * s`
  * `z' = (z - cz) * s`
* 顶点：`p_game = p_gltf * B`；法线：`n_game = normalize(-nx, ny, nz)`（与现有实现一致）。
* 骨架：新增一个**合成 Root 骨骼**（索引 0，无父级），其本地绑定变换为 `B`（平移 = `(cx*s, -loY*s, -cz*s)`，缩放 = `(-s, s, s)`，旋转 = 单位四元数）。所有原 glTF 关节作为其子节点，保留原有父子关系与本地变换。
* 逆绑定矩阵：对每个骨骼 `i`，先按 glTF 节点层级计算世界绑定矩阵 `W_i`（行向量约定），写出 `inverse(W_i * B)` 的 16 个行主序浮点数。
* 动画局部变换（平移/旋转/缩放）**保持不变**；合成 Root 的每个片段写两个常量关键帧（t=0 与片段时长），值为 `B` 的 TRS 分解。这样运行时骨骼世界矩阵自动带镜像，无需逐通道改 quaternion。
* 关节顺序：对骨骼做拓扑排序，保证父索引小于子索引且索引 0 是合成 Root（`SkinnedData` 假定此顺序）。

#### 4.2.3 蒙皮顶点输出格式

每个 `player_XX.txt`：

```text
VertexCount: N
TriangleCount: T
SkinCount: 4
VertexList (pos, normal, weights, joints)
{
    px py pz nx ny nz w0 w1 w2 w3 i0 i1 i2 i3
    ...
}
TriangleList
{
    a b c
    ...
}
```

* 权重/关节来自 `JOINTS_0` / `WEIGHTS_0`；多个 skin 时按节点索引合并为全局关节表。
* 本项目使用刚性权重，每个顶点只有一个非零权重；仍写出 4 个权重槽，运行时只读取前 3 个（与 `ApplySkinning` 的三权重约定一致）并保证前 3 个归一化（若第 4 个非零则并入第 3 个）。
* `manifest.txt` 格式不变，加载器靠 `SkinCount` 行区分静态/蒙皮文件。

#### 4.2.4 骨架/动画文件格式

`player_rig.txt`（全部行主序，行向量约定）：

```text
BoneCount: 21
Bones
{
    <i> <parentIndex> <m00 m01 m02 m03> <m10 ... m13> <m20 ... m23> <m30 ... m33>   // 逆绑定矩阵
    ...
}
ClipCount: 6
Clip Idle
{
    Bone 0 Keys: 2
    {
        <t> <tx ty tz> <sx sy sz> <qx qy qz qw>
        <t> <tx ty tz> <sx sy sz> <qx qy qz qw>
    }
    Bone 1 Keys: 2
    { ... }
    ...
}
Clip Walk
{ ... }
```

* 每个骨骼在每个片段至少 2 个关键帧（`SkinnedData` 的插值前提）。
* glTF 中某骨骼没有动画通道时，用其绑定局部变换写常量关键帧。
* 同一骨骼的 T/R/S 通道采样时间不同，统一取三者时间并集，逐时间采样。
* 片段名称规范化：去掉 `Armature|`、对象名前缀等，只保留 `Idle/Walk/Run/Attack/Cast/Hit`。
* 转换结束时打印：骨骼数、每个片段名称/时长/关键帧数、顶点数、权重异常计数；若权重和 ≤ 0 或关节越界则报错退出（避免静默生成坏资产）。

***

### 4.3 运行时：蒙皮模型加载

文件：`Common/d3dUtil.h/.cpp`

新增结构与接口：

```cpp
struct SkinnedModelVertex
{
    DirectX::XMFLOAT3 Pos;          // offset 0
    DirectX::XMFLOAT3 Normal;       // offset 12
    DirectX::XMFLOAT3 BoneWeights;  // offset 24
    uint8_t BoneIndices[4];         // offset 36
};
static_assert(sizeof(SkinnedModelVertex) == 40, "skinned vertex stride");

// 单文件（一个材质色组）的蒙皮几何
static std::unique_ptr<MeshGeometry> BuildSkinnedTxtModelGeometry(
    ID3D12Device* device, DirectX::ResourceUploadBatch& uploadBatch,
    const std::string& filename, const std::string& geoName,
    const std::string& submeshName);

// manifest + rig 一起加载；失败返回空 vector
static std::vector<TxtModelPart> BuildSkinnedTxtModelGeometrySet(
    ID3D12Device* device, DirectX::ResourceUploadBatch& uploadBatch,
    const std::string& manifestFilename, const std::string& rigFilename,
    const std::string& geoNamePrefix, SkinnedData& skinInfo,
    std::vector<std::string>& clipNames);
```

实现要点：

* `BuildSkinnedTxtModelGeometry`：按 4.2.3 的格式解析 14 个浮点，构造 `SkinnedModelVertex`，用现有 `CreateStaticBuffer` 上传；`VertexByteStride = 40`，`IndexFormat = R32_UINT`，`DrawArgs["model"]`。
* 骨架解析放在 `d3dUtil.cpp` 的内部辅助函数中：读 parent/逆绑定矩阵和所有片段，填充 `SkinnedData::Set(parents, offsets, clips)`，并把片段名填入 `clipNames`。
* 文件缺失或解析失败时返回空/`false`，由上层回退。
* 静态格式的 `BuildTxtModelGeometrySet` 保持不变。

`LitShapesApp::Initialize()` 的加载顺序（[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L168-L172)）：

1. 先尝试 `Models/player_skinned/manifest.txt` + `player_rig.txt`；成功则 `mUseSkinnedPlayer = true`，不再加载静态骑士。
2. 失败则回退到现有 `Models/player/manifest.txt` 静态网格。
3. 两者都失败则保留程序化幽灵。

`build_C8.bat` 增加一行复制：

```bat
if not exist "%ROOT%bin\Models\player_skinned" mkdir "%ROOT%bin\Models\player_skinned"
xcopy /Y /Q "%ROOT%Models\player_skinned\*.txt" "%ROOT%bin\Models\player_skinned\" >nul
```

***

### 4.4 渲染管线：GPU 蒙皮

#### 4.4.1 Shader

文件：`Shaders/BasicLit.hlsl`

* `VertexIn` 增加：

```hlsl
#if SKINNED
    float3 BoneWeights : WEIGHTS;
    uint4  BoneIndices : BONEINDICES;
#endif
```

* VS 在世界变换前蒙皮：

```hlsl
    float3 posL    = vin.PosL;
    float3 normalL = vin.NormalL;
#if SKINNED
    float3 tangentU = float3(1.0f, 0.0f, 0.0f);
    ApplySkinning(vin.BoneWeights, vin.BoneIndices, posL, normalL, tangentU);
#endif
```

随后用 `posL/normalL` 做世界变换。PS 不变。

#### 4.4.2 根签名与 PSO

文件：`Demos/C8_LitShapes/FrameResource.h`、`LitShapesApp.h/.cpp`

* `GFX_ROOT_ARG` 增加 `GFX_ROOT_ARG_BONES_CBV`（作为第 4 个参数，`InitAsConstantBufferView(2)`，即 b2），放在 `GFX_ROOT_ARG_COUNT` 之前。
* `LitShapesApp` 增加：
  * `std::vector<D3D12_INPUT_ELEMENT_DESC> mSkinnedInputLayout;`
  * shader 编译：`BasicLit.hlsl` 额外加 `-D SKINNED=1` 生成 `skinnedVS/skinnedPS`。
  * `BuildPSOs()` 用同一 `basePsoDesc` 克隆出 `mPSOs["skinned"]`，改用蒙皮 shader + `mSkinnedInputLayout`。
* 蒙皮输入布局：

```cpp
{ "POSITION",    0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
{ "NORMAL",      0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, ..., 0 },
{ "WEIGHTS",     0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, ..., 0 },
{ "BONEINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT,   0, 36, ..., 0 },
```

#### 4.4.3 渲染层与绘制

* `RenderLayer` 增加 `Skinned`（放在 `Opaque` 之后、`FxOpaque` 之前）。
* `BuildPlayerAvatar()`：蒙皮路径下把 7 个色组 `RenderItem` 放入 `RenderLayer::Skinned`，材质仍用 `mPlayerPartMats`；隐藏幽灵部件。
* `Draw()`（[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L346-L359)）在 Opaque 之后：

```cpp
if (mUseSkinnedPlayer)
{
    mCommandList->SetPipelineState(mPSOs["skinned"].Get());
    mCommandList->SetGraphicsRootConstantBufferView(
        GFX_ROOT_ARG_BONES_CBV, mPlayerBonesCB.GpuAddress());
    DrawRenderItems(mCommandList.Get(), mRitemLayer[(int)RenderLayer::Skinned]);
}
```

* 每帧骨骼缓冲：在 `UpdatePlayerVisuals()` 中把 `SkinnedCB` 通过 `mLinearAllocator->AllocateConstant()` 分配，句柄存为 `GraphicsResource mPlayerBonesCB;`；与每对象 CB 一样，Draw 末尾 `Commit` 前一直有效。
* `UpdatePerObjectCB()` 无需特殊处理，蒙皮 `RenderItem` 仍走现有世界矩阵/材质 CB。

***

### 4.5 动画播放与状态机

#### 4.5.1 多片段混合 API

文件：`Common/SkinnedData.h/.cpp`

新增：

```cpp
struct AnimationSample
{
    std::string Clip;
    float Time = 0.0f;
    float Weight = 1.0f;
};

bool HasClip(const std::string& clipName) const;
float GetClipDuration(const std::string& clipName) const; // GetClipEndTime 的安全封装
void GetFinalTransforms(const std::vector<AnimationSample>& samples,
                        std::vector<DirectX::XMFLOAT4X4>& finalTransforms) const;
```

实现：

1. 对每个 sample 用 `BoneAnimation::Interpolate()` 得到每根骨骼的局部矩阵，`XMMatrixDecompose` 为 T/S/Q。
2. 按 sample 权重累加 T/S，四元数做符号修正后加权归一并归一化（短时交叉淡入足够；如需更高质量可逐对 slerp）。
3. 重新组合局部矩阵，按现有 `GetFinalTransforms` 的层级遍历 + 逆绑定矩阵 + 转置逻辑输出。
4. 权重大于 0 的 sample 才参与；总权重为 0 时使用 Idle/第一个片段。
5. 保留现有单片段 `GetFinalTransforms(clipName, timePos, ...)` 供 m3d 用法兼容。

#### 4.5.2 状态机

在 `LitShapesApp` 内新增轻量状态（不新建类/文件）：

```cpp
struct PlayerAnimState
{
    float IdleTime = 0.0f;
    float WalkTime = 0.0f;
    float RunTime  = 0.0f;
    std::string ActionClip;   // 空 = 无一次性动作
    float ActionTime = 0.0f;
    float ActionDuration = 0.0f;
};
PlayerAnimState mPlayerAnim;
```

* **基础移动层**：由 `speed = length(player.VelX, player.VelZ)` 得到 `move01 = clamp(speed / PlayerSpeed, 0, 1)`：
  * `move01 <= 0.5`：Idle 与 Walk 按 `move01/0.5` 混合；
  * `move01 > 0.5`：Walk 与 Run 按 `(move01-0.5)/0.5` 混合。
  * 三个循环片段各自推进时间并按 `GetClipDuration()` 取模；Walk 时间缩放 `clamp(speed/2.5, 0.6, 1.6)`，Run 时间缩放 `clamp(speed/8.0, 0.7, 1.4)`，避免脚滑。
  * 键盘当前为数字输入，主要看到 Idle/Run；Walk 在低速/被击退等场景参与混合。
* **一次性动作层**：
  * `TriggerPlayerAction("Attack"/"Cast"/"Hit")` 设置 `ActionClip`、`ActionTime=0`、`ActionDuration=GetClipDuration()`。
  * 优先级：`Hit` 最高，可打断 Attack/Cast；Attack/Cast 不互相打断；动作播放期间忽略同级或更低优先级触发。
  * 混合权重：淡入 `min(ActionTime/0.06, 1)`、淡出 `min((ActionDuration-ActionTime)/0.12, 1)`，最终 `actionWeight = min(fadeIn, fadeOut)`。
  * 动作权重把基础层权重整体乘以 `(1 - actionWeight)`，再与动作 sample 一起归一化。
* **事件接线**（`ProcessGameEvents()`，[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L3084-L3140)）：
  * `MeleeSwung`：`TriggerPlayerAction("Attack")`，并把 `mSwingTimer` 从 0.22 改为 0.4（与片段时长对齐；近战冷却 `MeleeCooldownTime=0.45` 不变）。
  * `BoltFired`：`TriggerPlayerAction("Cast")`。
  * `PlayerHit`：`TriggerPlayerAction("Hit")`。
* **暂停/状态切换**：
  * `mGame.GetState() == Paused` 时动画 `dt = 0`，保持姿势冻结；其他状态（Ready/Playing/GameOver/Victory）Idle 继续播放。
  * `StartGame/RestartGame/ReturnToMenu` 重置 `mPlayerAnim` 时间与动作。
* **根节点变换**：
  * 蒙皮路径移除 `swingSweep` 全身旋转与程序化上下浮动；世界矩阵只保留平滑转向和 XZ 平移（可保留冲刺时轻微前倾/侧倾，但不叠加腿部动画）。
  * 角色朝向仍由 `mSmoothPlayerYaw` 控制，动画片段按 +Z 朝向前进方向制作。
  * 受击红闪仍通过替换 `mPlayerPartMats` 为 `playerHit` 材质实现。
* **调试面板**：在现有 F1 面板增加一行 `ANIM base/action speed blend`，便于验证状态切换（不改游戏逻辑）。

#### 4.5.3 弧光/音效对齐

* `UpdateSlashVisual()` 的 0.22/0.07/0.15 常量改为基于新的挥剑时长（0.4s）计算，使地面弧光与手臂挥砍同步。建议提为文件内常量 `PlayerSwingDuration`，供 `ProcessGameEvents()` 与 `UpdateSlashVisual()` 共用。
* 挥剑/施法音效触发时机不变（仍由事件触发）。

***

### 4.6 回退与兼容

* `Models/player/` 旧静态文件保持不变；`Models/player_skinned/` 为新管线输出。加载顺序保证：
  * 新资产可用 → 蒙皮 + 动画；
  * 新资产缺失/解析失败 → 旧静态骑士 + 现有全身程序化动画；
  * 两者都无 → 程序化幽灵。
* `mUseSkinnedPlayer`、`mUseKnightModel` 互斥；`UpdatePlayerVisuals()` 先判断蒙皮，再判断静态骑士，最后幽灵。
* 道具、僵尸、仪式柱仍走静态 `BuildTxtModelGeometrySet`，不受影响。
* 若某个动画片段缺失，运行时记录调试输出并退化为 Idle（不崩溃）；转换器会在生成阶段打印缺失检查。

### 4.7 文档

* `README.md`：
  * 「替换玩家模型」与「限制」章节改为骨骼蒙皮说明；补充 `Models/player_skinned/`、`player_rig.txt` 格式、6 个片段、重新生成命令。
  * 移除「玩家骑士……都是静态网格（无骨骼动画）」的过时描述（僵尸/道具仍为静态）。
* `AGENTS.md`（原开发指南）：
  * 在 demo 描述中补充蒙皮渲染路径（Skinned 层、b2 骨骼 CB、`BasicLit.hlsl` 的 `SKINNED` 分支）。
  * 在资产管线说明中补充 Blender 骨架/动画与 `glb_to_model.py` 的蒙皮输出。

***

## 5. 关键决策与假设

1. **动画只影响表现，不改变玩法**：攻击判定、冷却、伤害仍按 `SurvivalGame` 现有即时逻辑；动画不会延迟命中帧。
2. **刚性蒙皮**：每个 primitive 绑定一根骨骼（权重 1.0），符合低模硬表面风格；不引入自动权重和关节平滑，避免硬边拉伸。
3. **单骨架**：剑、盾、披风全部绑定到同一 armature 的骨骼；不使用多 skin。
4. **镜像是全局烘焙**：顶点与骨架逆绑定矩阵使用同一 `B`；新增合成 Root 承载 `B`，动画局部通道无需逐通道改数学。
5. **片段时长**：Idle 2.0s / Walk 1.0s / Run 0.6s / Attack 0.4s / Cast 0.4s / Hit 0.3s，30 fps 制作。
6. **挥剑时长从 0.22s 延长到 0.4s** 仅为视觉；近战冷却 0.45s 不变，攻击仍立即结算。
7. **Walk 片段保留**：当前键盘是数字输入，主要显示 Idle/Run；Walk 用于低速/混合，未来接入手柄模拟量时可直接使用。
8. **不做死亡/冲刺片段**（user 选择的基础动作范围），Run 片段在冲刺期间可提高播放速率。
9. **骨骼上限 96**：本方案约 21 根，满足 `SkinnedCB` 限制。
10. **顶点格式三权重**：刚性权重只需一个非零权重，兼容现有 `ApplySkinning`；第 4 个权重在转换器归一化时并入前三。
11. **回退优先**：保留旧静态模型目录，避免资产转换失败导致玩家不可见。

***

## 6. 验证步骤

### 6.1 资产生成验证

```bat
"C:\Program Files\Blender Foundation\Blender 5.1\blender.exe" --background --factory-startup ^
  --python tools/blender_assets.py -- --asset knight --out Models/src/blender --preview .screenshots

python tools/glb_to_model.py Models/src/blender/knight.glb Models/player_skinned --height 1.8 --prefix player
```

检查：

* Blender 日志包含 6 个 Action / NLA 轨道；预览图 `.screenshots/blender_knight.png` 外观与当前一致。
* 转换器打印骨骼数（约 21）、片段名 `Idle/Walk/Run/Attack/Cast/Hit`、每片段关键帧数、顶点数；无权重/关节越界报错。
* `Models/player_skinned/` 下存在 `manifest.txt`、`player_00..06.txt`、`player_rig.txt`；每个顶点行有 14 个数值。

### 6.2 构建验证

```bat
build_C8.bat
```

* 编译通过；`bin/Models/player_skinned/` 已更新。
* Debug 层无根签名/输入布局/资源状态错误。

### 6.3 运行验证（从 `bin/` 启动）

| 场景        | 预期                                                          |
| --------- | ----------------------------------------------------------- |
| 站立/菜单     | Idle 呼吸动画，剑/盾随手臂轻微摆动，无整体旋转                                  |
| WASD 移动   | 跑步循环：双腿交替、手臂反向摆动、持剑手与盾牌随动；转向平滑                              |
| LMB/J 挥剑  | 手臂/剑有明显挥砍动作，地面弧光与动作同步，身体不再整体旋转                              |
| RMB/K 魂火弹 | 施法姿势（抬手—前推—收势）                                              |
| 被火球/僵尸击中  | Hit 后仰硬直，随后回到移动/待机                                          |
| 暂停        | 动画冻结，不继续推进                                                  |
| 回退测试      | 临时重命名 `bin/Models/player_skinned/player_rig.txt`，旧静态骑士仍正常显示 |

### 6.4 回归检查

* 墓园道具、僵尸、仪式柱、骷髅实例、FX 均正常显示，说明静态模型路径未被破坏。
* 近战/魂火弹/碰撞/计分逻辑不变（仅 `mSwingTimer` 视觉时长变化）。
* 帧率无明显下降（玩家仅增加 7 个蒙皮 draw call 和一次 6 KB CB 上传）。

***

## 7. 执行顺序

1. **Blender**：Builder 骨骼标记 → 骨架创建/蒙皮 → 6 个 Action/NLA → 导出设置调整 → 生成并预览 `knight.glb`。
2. **转换器**：蒙皮检测、骨架/逆绑定、动画采样、`player_rig.txt`、蒙皮顶点输出、校验打印。
3. **加载器**：`SkinnedModelVertex` + 蒙皮几何/骨架解析 + 回退逻辑。
4. **渲染**：`BasicLit.hlsl` SKINNED 分支 → 输入布局/PSO → 根签名 b2 → Skinned 层与绘制 → 骨骼 CB。
5. **动画状态机**：`SkinnedData` 多片段混合 → 状态推进/权重 → 事件触发 → 根节点变换清理。
6. **对齐**：挥剑时长/弧光、暂停冻结、重开重置、调试面板。
7. **文档与回退**：README/CODEBUDDY、旧静态模型保留、回退验证。
8. **构建与实机验证**，按第 6 节逐项检查。
