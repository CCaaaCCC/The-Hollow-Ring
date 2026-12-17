# The Hollow Ring — 视觉升级定稿实施计划

> **历史文档（已归档，2026-12-17；原 `docs/VISUAL_OVERHAUL_PLAN.md`）**：S0–S4 已实施完成，当前实现与性能/评估记录见 [README.md](../../README.md)、[AGENTS.md](../../AGENTS.md)、[PERF_LOG.md](../PERF_LOG.md)、[SSAO_EVALUATION.md](../SSAO_EVALUATION.md) 与 [Models/SOURCES.md](../../Models/SOURCES.md)。本文中的“现状”“本轮交付”“计划”等表述仅代表计划编写时状态，不再作为当前实现依据。

> **文档状态**：定稿可执行实施计划（基于源码全量核查、三轮审查结论与需求方 6 项决策拍板生成）
> **交付范围**：`tools/`、`Models/`、`Textures/`（新增）、`Shaders/`、`Common/`、`Demos/C8_LitShapes/`、`build_C8.bat`、`README.md`
> **权威依据**：当前实现事实以源码与 `README.md` 为准；工程规范与禁止事项以 `AGENTS.md` 为准；本计划中所有"现状"结论均已在源码或模型数据中验证。
> **基线状态**：计划编写时工作区干净，`HEAD = a02fef0`（`git status --short` 无输出）。
> **本轮交付**：仅本计划文档，不包含任何代码、模型、贴图或构建改动。

---

## 目录

- [0. 已拍板决策与边界](#0-已拍板决策与边界)
- [1. 现状审查结论（已验证）](#1-现状审查结论已验证)
- [2. 美术规范](#2-美术规范)
- [3. 资产、动画与纹理工作流](#3-资产动画与纹理工作流)
- [4. 全局工程约束与不变量](#4-全局工程约束与不变量)
- [5. 阶段总览与依赖关系](#5-阶段总览与依赖关系)
- [6. S0 — 性能与画面基线](#6-s0--性能与画面基线)
- [7. S0.5 — 项目自有骷髅（第一优先级）](#7-s05--项目自有骷髅第一优先级)
- [8. S1 — 仪式柱：三平面材质 + 贴图 + 自发光](#8-s1--仪式柱三平面材质--贴图--自发光)
- [9. S2 — 骑士模型、蒙皮权重与动画升级](#9-s2--骑士模型蒙皮权重与动画升级)
- [10. S3 — 墓卫骨骼动画与多蒙皮演员支持](#10-s3--墓卫骨骼动画与多蒙皮演员支持)
- [11. S4 — 场景、光照、阴影、特效打磨与 SSAO 评估](#11-s4--场景光照阴影特效打磨与-ssao-评估)
- [12. 跨阶段机制](#12-跨阶段机制)
- [13. 风险登记与 go/no-go 门槛](#13-风险登记与-gonogo-门槛)
- [14. 附录](#14-附录)

---

## 0. 已拍板决策与边界

| 编号 | 决策议题 | 已确认结论 |
|---|---|---|
| **D1** | 贴图路线 | 采用 **A（三平面投影 + 程序化）**。第一阶段不修改顶点格式、蒙皮顶点结构、输入布局；复用 `MaterialData` 已有贴图索引字段与 bindless 描述符系统。先实现 Base Color、Roughness、程序化表面细节与 Emissive；Normal Map 暂不作为第一阶段硬性要求，但必须先用测试贴图验证三平面法线变换正确。真实 UV 路线保留，仅用于后续需要精细纹理的角色/重要资产。 |
| **D2** | 渲染通道 | 允许新增，分阶段评估。第一阶段（S0–S3）不新增任何渲染通道；优先完善材质、自发光、局部光照、阴影与环境效果。SSAO 放入 S4 做"可行性评估"，通过 go/no-go 门槛后才立项实现；任何新增通道须有明确视觉收益，并纳入画质档位与性能预算。 |
| **D3** | 骷髅资产 | 原"降模"方案改为 **B：用项目自有脚本新建哥特骷髅**（2,000–4,000 三角面），避免衍生资产许可问题。原 `Models/skull.txt` 原样保留作为回退，永不修改。 |
| **D4** | 实施顺序 | **S0 → S0.5 → S1 → S2 → S3 → S4**。S0.5 与 S1 无相互依赖，可在 S0 完成后并行；S2 依赖 S1 的材质能力，S3 依赖 S2 的角色管线，S4 依赖 S1–S3。 |
| **D5** | 贴图来源 | 第一阶段采用 **程序化生成**（`tools/gen_textures.py`，numpy + PIL，项目自有、无外部下载）。贴图只做明暗/粗糙度**调制**，不替代 manifest 决定的基础色与基准粗糙度。外部 CC0 贴图仅在特定触发条件下才考虑（见 §3.3.5）。 |
| **D6** | 资产与回退 | 保留现有资产与回退机制；所有新增/升级资产使用新文件或新目录，不原地覆盖旧资产；缺失时自动回退；每个新资产在 `Models/SOURCES.md` 登记来源与许可。 |

### 本计划明确不做（Non-Goals）

1. **不改变现有玩法、碰撞与伤害判定**：`SurvivalGame.h/.cpp` 零修改；动画只由现有阶段、计时器与已存在事件驱动。
2. **不修改 `Shaders/SharedTypes.h` 的共享结构布局与根签名**：不新增根参数、不改 5 参数顺序、不移除两个 bindless 标志。新能力全部走 `PerObjectCB::gMiscUint4/gMiscFloat4`、`PerPassCB` 已有槽位、`MaterialData` 已有贴图索引字段。
3. **不修改 `External/` 第三方代码**（仅调用已编译进 exe 的 WIC/DDS 纹理加载器）。
4. **第一阶段不新增渲染通道、不引入 SSAO、不引入真实 UV 路线、不引入外部贴图下载**。
5. **不做 HUD/菜单重设计**（除 F1 调试面板新增只读统计与调试开关）。
6. **不扩大固定渲染池容量**（`MaxEnemies = 6`、`MaxZombies = 3`、`MaxWardens = 3`、`MaxLiches = 2` 等保持不变）。
7. **不通过删减细节来降低面数**：任何减面/换模必须以游戏内轮廓、阴影、近距离三项对比验收为准。

---

## 1. 现状审查结论（已验证）

### 1.1 当前视觉系统具备的能力

| 能力 | 实现位置 | 说明 |
|---|---|---|
| HDR 离屏 + Bloom + 色调映射 | `Demos/C8_LitShapes/PostProcess.cpp`（`CreateOffscreenTargets` L22、`DrawPostProcessing` L303）、`Shaders/PostProcess.hlsl`（L36–132） | `R16G16B16A16_FLOAT` 场景目标；5 级 Bloom（软阈值预滤 → 盒式降采样 → 叠加升采样）；合成阶段做曝光、昼夜冷暖染色、ACES、暗角 |
| 方向光阴影 | `PostProcess.cpp::DrawShadowPass`（L258–301）、`Shaders/Common.hlsl::CalcShadowFactor`（L76–108） | 单张阴影图（2048/4096），跟随玩家的 80 m 正交视锥、纹素对齐防抖、3×3 PCF、深度偏移、无背面剔除 |
| GPU 蒙皮 | `Shaders/Common.hlsl::ApplySkinning`（L114–138）、`Pipeline.cpp::BuildShadersAndInputLayout`（L78–153） | `SKINNED` 宏变体，4 权重（3 显式 + 1 补差），骨骼矩阵来自根签名 `b2`；阴影通道有独立蒙皮 VS |
| 程序化表面细节 | `Shaders/BasicLit.hlsl`（L115–207） | 7 个表面族：10 地砖、11 泥土、12 石+苔、13 木、14 金属、15 骨、16 布；世界坐标噪声，F1 可一键关闭 |
| 无光照特效着色器 | `Shaders/GameFX.hlsl`（L7–273） | 13 种 FX（火球核/光晕/拖尾/蓄力/预警圈/眼睛/柔边/天空/刀光/护盾/新星/直线/咒圈），参数走 `PerObjectCB::gMiscUint4/gMiscFloat4` |
| 程序化天空与昼夜 | `GameFX.hlsl`（FX_SKY，L110–154）、`VisualSync.cpp::UpdateMainPassCB`（L175–367） | 渐变 + 日月圆盘 + 星空；120 s 昼夜循环，环境光/方向光/雾/曝光随昼夜与"净化度"插值 |
| 动态点光 | `VisualSync.cpp::UpdateMainPassCB`（L223–287） | 1 盏方向光 + 最多 7 盏点光（玩家魂灯 1 + 骷髅蓄力 ≤2 + 最近火球 4），`MaxLights = 16` |
| 逐帧常量与 GPU 计时 | `VisualSync.cpp::UpdatePerObjectCB`（L119–138）、`PostProcess.cpp::CreateGpuTimers/ReadGpuTimings`（L180–256） | 每个可见 `RenderItem` 每帧从 `GraphicsMemory` 分配常量；时间戳查询给出 GPU 帧耗时（F1 面板） |
| 画质档位 | `PostProcess.cpp::ApplyQualityPreset`（L153–178） | Low（无 Bloom/阴影）/ Medium（2K 阴影）/ High（4K 阴影），切换会 `FlushCommandQueue()` 后重建阴影图 |
| bindless 描述符与采样器 | `Common/DescriptorUtil.h/.cpp` | `CbvSrvUavHeap` 容量 16384、`SamplerHeap` 预置 7 个采样器（含阴影比较采样器）；根签名已开启 `CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED` 与 `SAMPLER_HEAP_DIRECTLY_INDEXED` |
| 模型加载（静态/蒙皮） | `Common/d3dUtil.cpp`（L260–441、L539–698） | manifest 色组模型、带 `SkinCount: 4` 的蒙皮顶点、`_rig.txt` 骨骼/逆绑定/片段；缺失自动回退 |
| 骨骼动画混合 | `Common/SkinnedData.cpp`（L152–262） | 骨骼局部空间加权混合 S/P/Q（四元数半球对齐），片段缺失回退 `Idle`/首个片段 |

### 1.2 硬限制（会直接约束升级方案）

1. **没有任何纹理路径**。`Material` 的 `AlbedoBindlessIndex / NormalBindlessIndex / GlossHeightAoBindlessIndex` 仅声明（`Common/d3dUtil.h` L226–228）；`UpdateMaterialBuffer`（`VisualSync.cpp` L149–173，L163–165）恒写 0；`BasicLit` 无任何纹理采样。仓库内**没有任何图片贴图资产**（仅有截图与 NuGet 图标）。
2. **着色器不读 UV/切线**。`mInputLayout` 声明了 `TEXCOORD/TANGENT`（`Pipeline.cpp` L138–144），但 `BasicLit` 的 `VertexIn` 只有 `POSITION/NORMAL`（`BasicLit.hlsl` L4–12）；静态模型 UV 是加载器按球面投影自动生成的占位值（`d3dUtil.cpp` L296–337）；蒙皮顶点 `SkinnedModelVertex` 仅 40 字节，无 UV/切线字段（`d3dUtil.h` L60–67）。
3. **光照是教材级 Blinn-Phong**，受光材质无自发光项：`LightingUtil.hlsl` L32–47；`BasicLit.hlsl` L210–232。当前发光靠"把色组挪到 FX 层用无光照着色器画"。
4. **无 MSAA、无屏幕空间效果**。交换链/深度缓冲 `SampleDesc.Count = 1`（`d3dApp.cpp` L260–262、L605）；主深度缓冲格式 `D24_UNORM_S8_UINT`（`d3dApp.h` L144）且只创建了 DSV、无 SRV（`d3dApp.cpp` L252–281）；`PerPassCB` 中 `gSceneDepthMapIndex / gSsaoAmbientMap0/1Index / gSsaoEnabled / gNormalMapsEnabled` 等均为 0（`SharedTypes.h` L80–145）。
5. **无剔除、无 LOD、几乎无实例化**。`DrawRenderItems` 只判断 `Visible`（`RenderPools.cpp` L41–57），不透明层每帧全量提交；阴影通道再全量画一遍；每个道具实例的每个色组都是独立 draw call（仅骷髅实例化）。
6. **单骨骼调色板**。`SkinnedCB` 是根签名 `b2` 上唯一的骨骼常量缓冲；`Draw()`（`LitShapesApp.cpp` L351–357）与 `DrawShadowPass()`（`PostProcess.cpp` L286–292）都只绑定 `mPlayerBonesCB` 后绘制整个 `Skinned` 层。多蒙皮演员必须先改为逐演员绑定（S3）。
7. **骨骼上限 96**（`SharedTypes.h` L216–219），索引上限 255（`d3dUtil.cpp` L585–590）。
8. **发光判定是启发式**：`IsGlowPart` 按"粗糙度 ≤0.32 + 最大通道 ≥0.55 + 饱和度 ≥0.5"猜测（`AppInternal.h` L54–70）；道具与玩家不走该判定（`SceneBuilder.cpp` L121–143）。
9. **材质语言不一致**：玩家 7 个色组一律套"拉丝金属"（`SceneBuilder.cpp` L112–118）；僵尸 `surface = 0`（无程序化细节）；道具统一 `surface = 12`（石），导致仪式柱符文/水晶也套上风化石+苔藓、灯笼火焰套成金属（`SceneBuilder.cpp` L121–143）。
10. **场景几乎没有暖色局部光**：只有玩家魂灯、骷髅蓄力、火球参与点光；灯笼、仪式柱水晶、墓卫符文都不投光。
11. **颜色有一次反向补偿**：Blender 用 `authored()` 做 `(c/1.15)^1.6`（`tools/blender_assets.py` L32–34），转换器用 `brighten()` 做 `c^(1/1.6)*1.15`（`tools/glb_to_model.py` L208–211）。**manifest 里存的是最终 in-game albedo**；新资产必须沿用该约定。
12. **转换器会合并/丢弃小组**：按颜色量化（1/20）合并色组；少于 8 个三角面的色组直接丢弃（`glb_to_model.py` L328–351）。
13. **动画片段名写死**：`CLIP_NAMES = ('Idle','Walk','Run','Attack','Cast','Hit')`，靠子串匹配（`glb_to_model.py` L29、L498–504）；`CUBICSPLINE` 只取中点（L517–518）。
14. **无 draw call / 可见项 / 三角面统计**（全仓库无相关计数成员），性能目前只能看 GPU ms 与标题栏 CPU 帧间隔。
15. **主窗口标题栏的 `mspf` 是帧间隔换算（CPU 侧），不是 GPU 时间**（`d3dApp.cpp` L694–702）；GPU 时间只看 F1 面板 `mGpuFrameMs`。

### 1.3 模型与动画盘点（实测）

| 资产 | 路径 | 色组 | 顶点 | 三角面 | 蒙皮 | 备注 |
|---|---|---|---|---|---|---|
| 玩家骑士（蒙皮） | `Models/player_skinned/` | 7 | 2,700 | 1,334 | ✅ | 22 骨（1 合成根 + 21），6 片段 |
| 玩家骑士（静态回退） | `Models/player/` | 7 | 2,700 | 1,334 | ❌ | 与蒙皮版同几何，色组顺序不同 |
| 僵尸 | `Models/zombie/` | 4 | 1,640 | 808 | ❌ | |
| 墓卫 | `Models/warden/` | 5 | 2,476 | 1,234 | ❌ | rune 走 FX 发光 |
| 巫妖 | `Models/lich/` | 5 | 2,060 | 1,024 | ❌ | rune/眼/法球走 FX 发光 |
| Boss | `Models/boss/` | 5 | 5,112 | 2,460 | ❌ | core 走 FX，按阶段换材质 |
| 道具 × 11 | `Models/props/<name>/` | 2–4 | 112–1,638 | 54–936 | ❌ | 墓碑 A/B、十字、树、墓室、栅栏、方尖碑、灯笼、石柱、断柱、仪式柱 |
| 骷髅 | `Models/skull.txt` | 1 | 31,076 | **60,339** | ❌ | 书例资源；敌人 + 装饰共用；32 实例上限 |
| 未使用文件 | `Models/car.txt`、`Models/*.m3d`、`Models/src/knight_vaporworks.glb` | — | — | — | — | 未被 `build_C8.bat` 拷贝，运行时不可达 |

**合计**：全部 manifest 资产 11,072 三角面；骷髅单模型 60,339 三角面（约 5.4 倍）。

**骷髅几何实测**：包围盒 `x[-3.096, 3.096] y[-0.058, 6.863] z[-3.825, 5.135]`，尺寸 6.19 × 6.92 × 8.96；包围盒中心 `(0, 3.402, 0.655)`；852 个重复位置、2,095 条开放边界边、无流形错误、法线全为单位长度、无退化三角形；游戏内缩放 `0.24`（敌人，约 1.66 m 高）与 `0.10–0.16`（装饰）。

**骑士 rig 实测**：22 骨；片段 Idle 2.0 s、Walk 1.0 s、Run 0.6 s、Attack 0.4 s、Cast 0.4 s、Hit 0.3 s。

### 1.4 各角色当前的实际动画方式

| 角色 | 方式 | 实现位置 |
|---|---|---|
| 骑士（蒙皮） | 骨骼动画（6 片段）；Idle/Walk/Run 按速度加权混合，Attack/Cast/Hit 按优先级一次性叠加 | `VisualSync.cpp::UpdateSkinnedPlayerVisuals`（L814–911）、`TriggerPlayerAction`（L913–941） |
| 骑士（静态回退） | 程序化：速度浮动 + 转身倾斜 + 整体挥砍旋转 | `VisualSync.cpp::UpdateKnightVisuals`（L768–812） |
| 幽灵（最终回退） | 10 个图元各自摆动 | `VisualSync.cpp::UpdatePlayerVisuals`（L663–766） |
| 骷髅 | 实例化静态网格：生成缩放、上下浮动、蓄力换材质、受击降透明度 | `RenderPools.cpp::BuildSkullInstances`（L88–142） |
| 僵尸 | 整体刚体：出土升降、浮动、摇摆、死亡下沉 | `ActorVisuals.cpp::UpdateZombieVisuals`（L61–211） |
| 墓卫 | 整体刚体：升降、浮动、蓄力/冲锋整体前倾 | `ActorVisuals.cpp::UpdateWardenVisuals`（L213–365） |
| 巫妖 | 整体刚体：悬浮高度 + 轻微摇摆 | `ActorVisuals.cpp::UpdateLichVisuals`（L367–487） |
| Boss | 整体刚体：升起、浮动、按状态前倾/后仰、核心换色 | `ActorVisuals.cpp::UpdateBossVisuals`（L489–683） |

所有敌人的"眼睛"是独立 FX 小球，挂在写死的局部坐标上（如墓卫 `ActorVisuals.cpp` L355–358）。

### 1.5 必须在设计中规避的已验证陷阱

| 编号 | 事实 | 影响与处理 |
|---|---|---|
| **T1** | 骷髅面朝 **-Z**（与其他模型相反） | 敌人朝向取负：`enemy.Yaw = atan2(-dx, -dz)`（`SurvivalGame.cpp` L1251、L3112）；蓄力光球在 `forward = (-sin yaw, -cos yaw) × 0.95 m`（`ActorVisuals.cpp` L34–40），即模型局部 -Z。原 `skull.txt` 的 Z 范围 `[-3.825, 5.135]`，-Z 延伸 ×0.24 ≈ 0.92 m 与光球 0.95 m 吻合。**新骷髅必须面朝 -Z**，否则会背对玩家开火。 |
| **T2** | bindless 索引 0 当前被 ImGui 占用 | `CbvSrvUavHeap::Init` 从 0 开始发放（`DescriptorUtil.cpp` L49–71），`InitImgui` 第一个取走索引 0（`d3dApp.cpp` L644）。若把 0 当"无贴图"哨兵，必须先保留索引 0。 |
| **T3** | `BasicLit` 不读 UV/TANGENT；蒙皮顶点无 UV | 三平面必须用**蒙皮前**的本地位置/法线（`BasicLit.hlsl` L43–48 在 `ApplySkinning` 之前可取），无需改顶点格式与输入布局。 |
| **T4** | `BasicLit` 的 `gMiscFloat4` 完全未使用；`gMiscUint4` 只用了 `.x/.y` | 发光标志/强度、贴图细节开关可安全放入 `gMiscUint4.z/.w` 与 `gMiscFloat4`，不改共享布局。注意 `RenderItem::FxParams` 默认 `{1,0,0,0}`，不能被误当作发光强度（需显式赋值）。 |
| **T5** | `SkinnedCB` 96 骨上限、单骨骼 CB 绑定 | 多蒙皮演员必须逐演员绑定 CB；每个角色骨架必须 ≤ 96 骨（索引 ≤ 255）。 |
| **T6** | 发光靠 `IsGlowPart` 启发式，道具/玩家不走该判定 | S1 起改为 manifest 显式 `emissive` 元数据；旧的启发式保留为缺省回退。 |
| **T7** | 颜色经过 `authored()` ↔ `brighten()` 反向补偿 | 新模型/新材质的基础色必须按同约定给出；贴图只做调制，不得改变整体色相与明度。 |
| **T8** | 转换器会合并同色组、丢弃 <8 三角面的色组 | 新模型不要让关键细节成为独立的小色组；关键色组三角面 ≥ 8。 |
| **T9** | `glb_to_model.py` 会在输出目录写入 `manifest.txt` 并删除 `prefix_*.txt` | 骷髅输出必须指向独立子目录（如 `Models/skull/`），不要直接输出到 `Models/` 根目录，避免污染根目录或误删无关文件。 |
| **T10** | 主深度缓冲 `D24_UNORM_S8_UINT` 且无 SRV | SSAO 若立项，需改为 typeless + 额外 SRV，并在 `OnResize` 重建（`d3dApp.cpp` L252–281、`LitShapesApp.cpp` L181–192；`mDepthStencilBuffer` 为 protected，可直接在派生类访问）。 |
| **T11** | 没有 draw call / 三角面统计 | S0 必须先补计数，否则无法量化"面数/绘制变化"。 |
| **T12** | 点光预算：当前 `1 dir + ≤7 point`，`MaxLights = 16` | 新增灯笼/仪式柱点光必须"取最近 N 盏"，不能全部同时点亮。 |
| **T13** | 资源同步只发生在 `build_C8.bat` | 新增 `Textures/`、`Models/skull/` 等目录必须同步加入拷贝清单；`bin/` 是构建产物，禁止手改。 |
| **T14** | 动画关键帧与片段名写死在 `blender_assets.py` | 新增片段要扩展 `CLIP_NAMES`；`run_asset` 目前对任意骨架都调用 `build_knight_actions`，S3 前需按资产选择动作集。 |
| **T15** | 眼睛/核心使用硬编码局部偏移 | 改为骨骼动画后，眼睛必须跟随头部骨骼（S3 设计为并入蒙皮发光色组）。 |
| **T16** | `UpdateImgui` 在 `Draw()` 起始被调用 | F1 面板读取的是**上一帧**的绘制统计（可接受，需在文档注明口径）。 |
| **T17** | 窗口标题栏 `mspf` 是 CPU 帧间隔 | 性能记录必须分开记录 GPU ms（F1）与 CPU 间隔（标题栏），且注明 VSync 开关状态。 |

---

## 2. 美术规范

目标：**Stylized Gothic Dark Fantasy** —— 低面数、强剪影、强明暗对比、冷环境光 + 暖局部光；不堆面数、不追写实。

### 2.1 色彩体系

| 角色 | 色相 | manifest 最终 albedo 值域 | 用途 |
|---|---|---|---|
| 环境冷色 | 蓝灰 / 青灰 | 0.10–0.35 | 石材、地面、远景、雾 |
| 环境暗部 | 近黑蓝 | 0.02–0.08 | 缝隙、洞口、深凹 |
| 暖色局部光 | 烛橙 / 琥珀 | 0.60–0.95（发光体 >1 由强度控制） | 灯笼、仪式火、墓卫符文 |
| 灵魂青 | 青 / 冰蓝 | 0.55–0.96（发光） | 玩家魂火、净化、仪式柱水晶 |
| 诅咒紫 | 紫 / 品红 | 0.45–0.95（发光） | 巫妖、咒圈 |
| 血绯 | 绯红 | 0.80–0.95（发光） | Boss 核心、Boss 火 |
| 骨 / 铁 / 布 | 去饱和 | 骨 0.50–0.60；铁 0.15–0.25；布 0.08–0.20 | 角色主体 |

规则：
- **地面最暗、角色最亮**：地面 albedo 压在 0.10–0.18，角色主体 0.20–0.55，保证俯视 18° 相机下剪影从雾与地面中跳出。
- **冷暖对比靠光源**：环境保持冷灰，所有暖色必须来自发光体 + 对应点光/地面光斑（S1、S4 逐步补齐）。
- **发光体显式标记**：新 manifest 用 `emissive` 元数据，不再依赖 `IsGlowPart` 猜测。
- **沿用颜色补偿约定**：Blender 侧用 `authored()` 反算，manifest 存最终值。

### 2.2 材质家族

| 家族 | ID | roughness 区间 | 程序化/贴图细节 | 状态 |
|---|---|---|---|---|
| 风化石 | 12 | 0.85–0.95 | fbm 斑驳 + 朝上表面苔藓 + `stone_detail` 调制 | 现有（S1 加贴图） |
| 木 | 13 | 0.92–0.96 | 沿高度木纹 + `wood_detail` | 现有 |
| 铁/钢 | 14 | 0.30–0.60 | 拉丝 + 掠射角磨损 + `metal_detail` | 现有 |
| 骨 | 15 | 0.75–0.85 | 细孔 + 泛黄 + `bone_detail` | 现有 |
| 布 | 16 | 0.88–0.96 | 编织纹 + `cloth_detail` | 现有 |
| 地砖 / 泥土 | 10 / 11 | 0.92–0.95 | 砖缝 / 碎石裂纹 | 现有（S4 减弱砖缝） |
| 锈铁 | 17 | 0.70–0.85 | 斑驳锈迹 + 边缘掉漆 | S4 新增 |
| 黑曜/仪式石 | 18 | 0.55–0.75 | 低频裂纹 + 微弱反光 | S4 新增（仪式柱可用） |
| 发光（材质元数据） | — | — | BasicLit 自发光项，不再强制移入 FX 层 | S1 新增 |
| 特效（无光照） | FX 层 | — | `GameFX.hlsl` 现有 13 种 | 现有 |

### 2.3 剪影规则

每个角色保留一个一眼可辨的识别特征：
- **骑士**：披风 + 头盔缨 + 圆盾；肩线加宽、腿短而稳，避免"玩具机器人"比例。
- **墓卫**：长戟 + 尖刺肩甲 + 冲锋前倾体态；3.6 m 高度不变。
- **巫妖**：悬浮 + 尖顶兜帽 + 法杖光环；下摆收尖。
- **Boss**：骨翼 + 王冠 + 胸腔核心；核心是全屏最亮点。
- **骷髅**：深眼窝 + 颧骨 + 齿列（单材质下靠几何凹陷与法线读暗）。
- 通用：头身比约 1:5.5；手脚放大 15–20%，保证 7 m 相机距离下可辨识。

### 2.4 面数预算

| 类别 | 现状 | 目标预算 |
|---|---|---|
| 玩家骑士 | 1,334 | 2,500–4,000 |
| 僵尸 | 808 | 1,500–2,500（S4 之后） |
| 墓卫 | 1,234 | 3,000–5,000 |
| 巫妖 | 1,024 | 2,500–4,000（S4 之后） |
| Boss | 2,460 | 8,000–14,000（S4 之后） |
| 道具 | 54–936 | 150–1,200 |
| 骷髅 | 60,339 | **2,000–4,000（S0.5）** |

预算不是硬性上限，但超出时必须在性能记录中说明收益与开销。

### 2.5 光照与氛围基调

- 环境：冷蓝灰（夜晚 `AmbientNight` 已偏冷）；雾随昼夜与净化度变化（`DayNightKeys`，`LitShapesApp.h` L441–468）。
- 局部：暖色点光（灯笼、仪式柱、墓卫符文）+ 青色灵魂光（玩家魂灯、仪式水晶、净化）。点光由"最近 N 盏"策略控制（≤ 4 盏新增）。
- 阴影：单方向光阴影（日/月），S4 做软化；不追求多光源实时阴影。
- 后处理：保留 HDR + 5 级 Bloom + ACES；仅当 S4 评估通过后才考虑 SSAO。

---

## 3. 资产、动画与纹理工作流

### 3.1 数据流

```
tools/blender_assets.py ──(生成)──> Models/src/blender/<asset>.glb（Blender 无头导出，Y-up，面朝 +Z 约定）
        │                                   │
        │（smoke: .screenshots/blender_<asset>.png）
        ▼                                   ▼
tools/glb_to_model.py ──> Models/<asset>/<prefix>_XX.txt + manifest.txt（+ <prefix>_rig.txt）
                               │
                               ▼
build_C8.bat ──(复制)──> bin/Models/... + bin/Shaders/... + bin/Textures/...
                               │
                               ▼
LitShapesApp::Initialize() ──> d3dUtil::Build*TxtModelGeometry* + 贴图加载 + 材质/渲染池构建 → 运行时渲染
```

约定：
- 生成脚本是唯一入口；`Models/` 下运行时文本模型为源资产，由 `build_C8.bat` 同步；**禁止手改 `bin/`**。
- 新增贴图目录 `Textures/` 为源目录，产物由 `tools/gen_textures.py` 生成，`build_C8.bat` 同步到 `bin/Textures/`。
- 旧流程（不传元数据）必须继续有效：旧 manifest 5 列、旧 GLB 无 skin、旧 rig 6 片段均照常工作。

### 3.2 建模工作流（Blender 程序化）

沿用 `tools/blender_assets.py` 的 `Builder`（L175）与 `ASSETS` 注册表（L1021–1038）。新增资产/升级时：
1. **几何**：盒/柱/球/圆环组合；新增倒角/斜切段数（S2 起用于骑士、墓卫），减少"积木感"；避免独立小色组（<8 三角面会被转换器丢弃）。
2. **材质**：`b.material(name, target_rgb, roughness)`；基础色按 §2.1 值域、通过 `authored()` 反算；关键细节挂到主色组而非独立小色组。
3. **朝向**：
   - 常规角色/道具：面朝 **+Z**（游戏 `XMMatrixRotationY(yaw)` + `Yaw = atan2(dx, dz)`）。
   - **骷髅**：面朝 **-Z**（见 T1；S0.5 在 `build_skull` 中显式建模朝向）。
4. **尺寸**：角色使用 `--height <米>` 归一化；骷髅使用 `--height 0` 保持原尺度（对齐原高模 6.19 × 6.92 × 8.96 单位）。
5. **输出目录**：`Models/<asset>/`（道具在 `Models/props/<name>/`）；骷髅输出到 `Models/skull/`（见 T9）。
6. **预览**：脚本自动渲染 `.screenshots/blender_<asset>.png`（Workbench，检查造型与色组）。
7. **构建同步**：新目录必须更新 `build_C8.bat` L29–41 的拷贝清单；模型半成品不进入 `bin/`。

命令：
```bat
:: 生成单个资产（本机 Blender 路径按 README 示例）
"C:\Program Files\Blender Foundation\Blender 5.1\blender.exe" --background --factory-startup ^
  --python tools/blender_assets.py -- --asset skull --out Models/src/blender --preview .screenshots

:: 转换为项目文本模型（骷髅示例）
python tools/glb_to_model.py Models/src/blender/skull.glb Models/skull --height 0 --prefix skull
```

### 3.3 动画工作流

1. **骨架**：以 `KNIGHT_BONES`（21 关节 + 合成根，`blender_assets.py` L472–494）为"人形骨架模板"；S2 起把动作关键帧辅助与骨架模板抽成可复用逻辑；S3 墓卫复用同拓扑 + 长戟骨。
2. **动作集**：每个资产显式声明动作表（片段名 → 长度帧 → 关键姿势），`run_asset` 按资产选择动作集（替代目前"所有骨架都调 `build_knight_actions`"的做法，L1105–1114）。
3. **片段命名**：扩展 `CLIP_NAMES`（`glb_to_model.py` L29）为：
   `Idle, Walk, Run, Attack, Cast, Hit, Dash, Block, Death, Spawn, Stalk, Windup, Charge, Recover`
   转换器按子串匹配归类（`Strafe|Dash` → `Dash` 等）；未知片段排在已知片段之后。
4. **时长对齐玩法常量**（不改玩法）：

| 角色 | 片段 | 对齐常量 | 值 |
|---|---|---|---|
| 骑士 | Attack | `MeleeWindupTime + MeleeActiveTime + MeleeRecoverTime` | 0.07 + 0.09 + 0.29 = 0.45 s 冷却，片段 0.40 s（现有对齐） |
| 骑士 | Dash | `DashDuration` | 0.22 s |
| 骑士 | Hit | `InvulnerableTime` / 受击反馈 | 0.30 s |
| 骑士 | Block | 持续循环 | ~0.6–0.8 s |
| 骑士 | Death | 结算/下沉 | ~0.9 s，末帧保持 |
| 墓卫 | Spawn | `WardenSpawnTime` | 0.8 s |
| 墓卫 | Windup | `WardenWindupTime` | 0.7 s |
| 墓卫 | Charge | `WardenChargeMaxTime` | 0.9 s |
| 墓卫 | Recover | `WardenRecoverTime` / `WardenWallRecoverTime` | 1.2 / 1.7 s |
| 墓卫 | Death | `actor.DeathTimer` | 1.0 s |

5. **原地动画**：位移与朝向由 `SurvivalGame` 驱动；动画 clip 不含根运动（与现有骑士一致）。
6. **事件驱动**：使用 `SurvivalGame` 已存在的 50 种事件（如 `DashStarted`、`BlockStarted`、`PlayerDied`、`WardenWindup`、`WardenCharge`、`WardenHit`、`WardenKilled`），**不向模拟层添加新事件**。
7. **多骨权重**：盔甲块保持刚性单骨；披风/链骨与关节连接段使用 2–3 骨加权（转换器 `pack_influences` 已支持 top-3 归一化，L354–365）。`Builder.emit()` 当前每顶点只写一个权重 1.0 的顶点组（L292–302），S2 起支持多骨权重。

### 3.4 纹理与材质工作流（D1/D5）

#### 3.4.1 三平面投影（BasicLit）

- 在 VS 中取**蒙皮前**的本地位置 `vin.PosL` 与本地法线 `vin.NormalL`，作为插值量传给 PS（新增着色器语义，不改输入布局与顶点格式）。
- PS 中计算三平面权重：`w = normalize(pow(abs(localNormal), k))`（k ≈ 4），分别采样 X/Y/Z 三个投影面并按权重混合。
- 采样器使用已预置的 `GetAnisoWrapSampler()`；贴图通过 `ResourceDescriptorHeap[matData.DiffuseMapIndex]` 读取。
- 投影尺度第一阶段用着色器常量（建议 1 张贴图 ≈ 2 m 世界尺度）；若后续需要 per-material 尺度，可借用 `MaterialData.MatTransform` 的缩放（已有字段，不改共享布局）。
- 贴图在本地空间采样，因此**蒙皮动画不会出现"贴图游泳"**，静态与蒙皮资产共用同一路径。

#### 3.4.2 调制贴图（不替代基础色）

单张 `R8G8B8A8_UNORM` 线性贴图（不启用 sRGB，避免二次 gamma；带 mipmap）：

| 通道 | 含义 | 调制公式 |
|---|---|---|
| R | 明度调制，均值 0.5（约 0.25–0.75） | `albedo.rgb *= lerp(1.0, R * 2.0, enableMask)` |
| G | 粗糙度偏移，0.5 为中性 | `roughness = saturate(roughness + (G - 0.5) * 0.30)` |
| B | 高度（为后续法线预留，S1 不用于法线） | — |
| A | 1 | — |

- 贴图只改变明暗/粗糙度细节，**不改变色组的整体色相与明度**；颜色与基准粗糙度仍由 manifest 决定。
- 贴图组合：`DiffuseMapIndex` 存调制贴图的 bindless 索引；`NormalMapIndex`、`GlossHeightAoMapIndex` 第一阶段保持 0（留给后续真实法线与 ORM）。
- 第一版贴图集（`tools/gen_textures.py` 生成，可平铺、512² 起步）：
  - `stone_detail.png`（石：fbm 斑驳 + 细裂纹）——S1 仪式柱石座/石鳍
  - `rune_detail.png`（刻痕：条带凹槽 + 局部磨损）——S1 符文色组
  - `crystal_detail.png`（晶体内裂：方向性细纹）——S1 水晶
  - `metal_detail.png`、`bone_detail.png`、`cloth_detail.png`、`wood_detail.png`——S2/S3 按需启用

#### 3.4.3 自发光（BasicLit）

- 在 `BasicLit` 的光照结果之后、雾之前加入：`litColor.rgb += diffuseAlbedo.rgb * emissiveStrength`（强度来自材质元数据）。
- 颜色参数传递（不改共享布局）：
  - `gMiscUint4.z` = 发光标志（0/1）
  - `gMiscFloat4.x` = 发光强度（`RenderItem::FxParams.x` 由 `AddRenderItem` 按材质写入；非发光材质写 0）
  - `gMiscUint4.w` = 贴图细节开关（F1 调试用，默认 1）
- 泛光由现有 Bloom 阈值（0.90）自然触发；发光色组保留在 Opaque 层，参与光照与雾，不再强制挪到 FX 层。

#### 3.4.4 材质元数据（manifest 可选列）

manifest 行格式（向后兼容，旧 5 列继续有效）：

```
<file> <r> <g> <b> <roughness> [surface=<id>] [emissive=<强度>] [tex=<贴图名>]
```

- 加载器 `istringstream` 逐列解析，缺列保持默认（`surface = -1` 走旧启发式，`emissive = 0`，`tex = ""`）。
- `TxtModelPart`（`d3dUtil.h` L51–56）新增 CPU 字段：`int SurfaceType = -1; float Emissive = 0.0f; std::string TextureSet;`（不涉及 GPU 共享布局）。
- 生成侧：`glb_to_model.py` 支持可选元数据来源（`--meta <json>` 或同名 `.meta.json`，按材质名/颜色匹配），写入 manifest 行尾；不提供时输出与现在完全一致。
- 兼容性：`SceneBuilder.cpp` 中现有 `surfaceTypeFor`/`IsGlowPart` 保留作为缺省回退；有元数据时优先元数据。

#### 3.4.5 贴图来源切换条件（何时考虑外部 CC0 贴图）

同时满足才切换：
1. 英雄资产（骑士/Boss）确实需要照片级细节，且风格评估确认不破坏整体块面语言；
2. 程序化贴图经过**两轮**实机截图迭代后仍明显"塑料/噪声感"；
3. 已完成许可、来源、版本登记，并单独评估过体积与同步成本。

### 3.5 验收与回退工作流（每个资产生效前必做）

1. Blender Workbench 预览图检查（造型/剪影/色组）。
2. 只读统计脚本核对：色组、顶点、三角面、包围盒、骨骼数、片段时长（是否超 96 骨、是否 <8 面小色组）。
3. **回退测试**：临时改名核心文件（manifest / rig / 贴图目录 / `skull_00.txt`），确认启动与画面走回退路径。
4. 构建 + `tools\run_selftest.bat` 9 组矩阵（3 难度 × 3 种子）。
5. 从 `bin/` 启动实机截图（同机位、同画质档），写入 `docs/PERF_LOG.md`。
6. 人工检查：轮廓、阴影、近距离表现、色相未漂移、无穿帮/开缝。

### 3.6 资产来源与许可记录

新建 `Models/SOURCES.md`（覆盖 `Models/` 与 `Textures/`），每个资产一行：

| 资产 | 路径 | 来源 | 生成工具/版本 | 许可 | 日期 | 备注 |
|---|---|---|---|---|---|---|

- S0 先把现有资产全部登记，如实注明：脚本生成的模型为**项目自有**；`skull.txt`、`car.txt`、`Models/*.m3d`、`Models/src/knight_vaporworks.glb` **在仓库内没有来源/许可记录**，且后三者未参与运行时加载。
- 新增资产（自有骷髅、程序化贴图等）登记为"脚本生成 / 项目自有"。
- 若引入任何外部资源，必须登记来源 URL、许可与版本/日期，并入库前人工复核。

---

## 4. 全局工程约束与不变量

| 约束 | 落地方式 |
|---|---|
| 不改玩法/碰撞/伤害 | `SurvivalGame.*` 零修改；每阶段结束 `tools\run_selftest.bat` 9/9 且退出码 0 |
| 不改共享结构与根签名 | `Shaders/SharedTypes.h` 零修改；根签名 5 参数与两个 `*_HEAP_DIRECTLY_INDEXED` 标志零修改；新参数只走 `gMiscUint4.z/.w`、`gMiscFloat4`、`MaterialData` 已有字段 |
| 不改第三方 | `External/` 零修改；只调用已编译进 exe 的 `WICTextureLoader` / `DDSTextureLoader` |
| 保留资产与回退 | 升级资产进新目录/新文件；旧文件不删不改；所有加载失败自动回退；不新增阻塞弹窗 |
| 资源生命周期 | 贴图与几何只在 `Initialize()` 的 `mUploadBatch->Begin/End` 窗口内上传；每帧常量仍走 `GraphicsMemory`，`Commit()` 保持在 `ExecuteCommandLists` 之后（`LitShapesApp.cpp` L424–429） |
| `WaitForFenceValue` 30 s 超时 | 不修改；`ApplyShadowMapSize` 的 `FlushCommandQueue` 保持原位（`PostProcess.cpp` L140–151） |
| 构建与验证 | 每次改动后 `build_C8.bat`（Debug x64）→ `cd bin` 启动 → 实机截图/F1 → `tools\run_selftest.bat` |
| 不手改产物 | `bin/`、`Demos/**/x64/`、`*.obj/.pdb/.exe` 不手改；新资源目录同步进 `build_C8.bat` |
| 性能可追溯 | 每阶段在 `docs/PERF_LOG.md` 追加记录；对比使用相同分辨率/画质/档位/场景条件 |
| 资产来源可追溯 | 所有新增/变更资产更新 `Models/SOURCES.md` |
| 文档同步 | 用户可见变化更新 `README.md`；流程/约定变化更新本文件或 `AGENTS.md`（按现有文档约定） |
| 不覆盖已有改动 | 每阶段开始先 `git status --short`；工作区有无关改动时保留，不 reset/checkout/清理 |

---

## 5. 阶段总览与依赖关系

```
S0（基线+计数）
 ├─> S0.5（自有骷髅）──────────┐
 └─> S1（三平面材质/贴图/发光）─┴─> S2（骑士模型/权重/动画）─> S3（墓卫+多蒙皮演员）─> S4（打磨 + SSAO 评估）
```

| 阶段 | 目标 | 依赖 | 改引擎代码 | 新增渲染通道 | 主要风险 |
|---|---|---|---|---|---|
| **S0** | 性能与画面基线、draw/三角面计数、来源登记骨架 | — | 是（仅调试统计） | 否 | 低 |
| **S0.5** | 项目自有骷髅（2–4k）替换默认骷髅 | S0 | 否（仅加载优先级） | 否 | 中（朝向/造型） |
| **S1** | 仪式柱：三平面 + 调制贴图 + 自发光 + 局部光 + 材质元数据 | S0 | 是（Shader + 材质数据 + 加载） | 否 | 中 |
| **S2** | 骑士：模型/权重/Dash·Block·Death 等动画 | S1 | 是（动画状态机） | 否 | 中 |
| **S3** | 墓卫骨骼动画 + 逐演员骨骼 CB（多蒙皮演员） | S2 | 是（结构性） | 否 | 中高 |
| **S4** | 场景/光照/阴影/特效打磨 + 剔除 + SSAO 评估 | S1–S3 | 是 | 仅评估通过后 | 中 |

> S0.5 与 S1 均只依赖 S0，可按任意先后或并行推进；每个阶段独立构建、独立自测、独立记录性能，不合并不验收。

---

## 6. S0 — 性能与画面基线

**目标**：把"当前是什么样"固化为可对比的数字与截图，并补上缺失的 draw call / 可见项 / 三角面计数；建立性能与资产来源记录机制。

**依赖**：无。

### 6.1 文件修改范围

| 文件 | 改动 |
|---|---|
| `Demos/C8_LitShapes/LitShapesApp.h` | 新增只读统计成员（本帧 draw 次数、可见项数、提交三角面数）与清零辅助 |
| `Demos/C8_LitShapes/RenderPools.cpp` | `DrawRenderItems`（L41–57）与 `DrawSkullInstances`（L59–86）累加统计；不改变绘制逻辑 |
| `Demos/C8_LitShapes/LitShapesApp.cpp` | `Draw()`（L273）起始处清零本帧统计（必须在 `DrawShadowPass()` 之前） |
| `Demos/C8_LitShapes/Hud.cpp` | F1 "Render (F1)" 区（L739–789）在 GPU timing 下方新增只读文本：场景 draw 数 / 可见项 / 三角面 |
| `docs/PERF_LOG.md` | **新建**：性能记录表与基线数据 |
| `Models/SOURCES.md` | **新建**：现有资产来源/许可登记骨架 |

**统计口径**（写入 F1 面板提示与 PERF_LOG 表头）：
- 场景 draw 计数 = 主通道 + 阴影通道的 `DrawIndexedInstanced` 调用次数（由 `DrawRenderItems`/`DrawSkullInstances` 自动覆盖）；不含后处理与 ImGui。
- 三角面 = Σ `IndexCount / 3`（实例化再乘实例数）；主通道与阴影通道分别计入，体现真实提交量。
- 骷髅实例：`DrawSkullInstances` 在 `mSkullInstances.empty()` 时提前返回，不计数。
- F1 显示的是**上一帧**统计（`UpdateImgui` 在 `Draw()` 起始调用，见 T16）。

### 6.2 实施步骤

1. 新建 `docs/PERF_LOG.md`、`Models/SOURCES.md`（先登记现有资产；`skull.txt` 等如实标注无记录）。
2. 加统计成员与累加逻辑；编译通过后启动确认 F1 显示。
3. 手工核对：例如某帧可见 Opaque 数量 + 1 次骷髅实例化 draw，与 F1 数字一致。
4. 采集基线（固定窗口默认 1280×720；记录实际分辨率）：
   - Medium（默认）：白天（开局约 5–10 s）、黄昏（daylight ≈ 0.5）、夜晚（daylight ≈ 0）；
   - Low / High：夜晚各一次；
   - 每行记录：阶段、日期、分辨率、画质档、VSync 状态、种子、daylight、敌人/僵尸/墓卫数量、GPU ms（F1）、CPU 帧间隔（标题栏 `mspf`）、draw 数、可见项、三角面、截图文件名。
   - 截图保存到 `.screenshots/s0_<quality>_<phase>.png`（该目录被 `.gitignore` 忽略，不提交）。
5. 运行 `tools\run_selftest.bat` 确认 9/9。

### 6.3 验收标准

1. `build_C8.bat` 成功；`tools\run_selftest.bat` 9 组全部通过（退出码 0）。
2. F1 面板出现统计行，且与手算一致；统计不改变任何画面像素（与改动前同机位截图对比无差异）。
3. `docs/PERF_LOG.md` 至少包含 5 组基线（Medium 昼/昏/夜 + Low 夜 + High 夜），每组有 GPU ms、CPU ms、draw、可见项、三角面、种子、daylight、截图名。
4. `Models/SOURCES.md` 覆盖全部现有 `Models/` 资产并如实标注来源状态。

### 6.4 回退方案

统计为纯只读调试代码，异常时移除计数成员、累加调用与 F1 文本即可；不触碰渲染状态、PSO、Shader。

### 6.5 风险

低。注意：计数累加放在绘制循环内，确保只做整数加法；截图/测量时记录 VSync 开关状态（建议测性能时关闭 VSync 并记录）。

### 6.6 性能记录

完成后在 `docs/PERF_LOG.md` 写入 S0 基线行，并作为后续所有阶段的对比基准。

---

## 7. S0.5 — 项目自有骷髅（第一优先级）

**目标**：用项目自有脚本新建哥特风骷髅（2,000–4,000 三角面、单材质、面朝 -Z），替换运行时默认骷髅；原 `Models/skull.txt` 原样保留作为回退。

**依赖**：S0（基线数字与截图）。

### 7.1 关键设计约束（已验证）

1. **朝向 -Z**（T1）：面部、眼窝、鼻腔、齿列必须位于局部 **-Z** 侧；面部最前端约 z ≈ -3.9（×0.24 ≈ 0.94 m，对齐蓄力光球 0.95 m）。若按常规资产朝 +Z 制作，骷髅会背对玩家开火。
2. **尺寸对齐**：原模型 6.19 × 6.92 × 8.96 单位（运行时约 1.49 × 1.66 × 2.15 m）；新模型按同量级建模，转换用 `--height 0`（不缩放），保证浮动高度、光球偏移、装饰缩放（0.10–0.16）继续成立。
3. **单材质**：实例化路径每个实例只用一个材质（`enemyBone` / `enemyCharge` / `decorBone`，`RenderPools.cpp` L92–133），所以骷髅只能有一个色组；单材质下眼窝/鼻腔靠**几何凹陷与法线朝向**读暗，不能依赖深色色组。
4. **输出格式**：转换器对单色组输出 `skull_00.txt`（`VertexCount / TriangleCount / VertexList (pos, normal) / TriangleList`），与 `BuildTxtModelGeometry`（`d3dUtil.cpp` L260–396，表头固定跳过 4 个 token，L276–278）完全兼容，**无需新增加载器类型**。
5. **输出目录**：`Models/skull/`（不要直接输出到 `Models/` 根，避免 T9 写 `manifest.txt` 与删除 `prefix_*.txt` 的副作用）。
6. **枢轴差异**：`bake_matrix` 会 X/Z 居中、min Y 归零；原模型 Z 中心偏移 0.655（运行时 0.157 m）。新模型居中后会有约 0.157 m 的视觉位移，这是更合理的旋转枢轴，但需在验收中确认观感与光球相对位置。
7. **面数**：2,000–4,000；可通过副本/破坏感轮廓保持辨识度（破损颅顶、不对称牙列、颧骨突出）。

### 7.2 文件修改范围

| 文件 | 改动 |
|---|---|
| `tools/blender_assets.py` | 新增 `build_skull(b)` 与 `ASSETS['skull'] = build_skull`（`ASSETS` 位于 L1021–1038）；面朝 -Z、单材质 `bone`、2–4k 三角面；使用 `authored()` 反算基础色 |
| `Models/src/blender/skull.glb`（生成） | Blender 无头导出 + `.screenshots/blender_skull.png` 预览 |
| `Models/skull/skull_00.txt`、`Models/skull/manifest.txt`（生成） | `glb_to_model.py Models/src/blender/skull.glb Models/skull --height 0 --prefix skull` |
| `Common/d3dUtil.cpp` | `BuildSkullGeometry`（L252–258）：优先加载 `Models/skull/skull_00.txt`，缺失则回退 `Models/skull.txt`；两者都缺失时才走现有提示行为（不新增阻塞弹窗） |
| `Demos/C8_LitShapes/LitShapesApp.cpp` | 无需改动（仍调用 `BuildSkullGeometry`，L90–93） |
| `build_C8.bat` | 在 L31 附近增加 `Models\skull\*.txt` → `bin\Models\skull\` 拷贝；保留 `skull.txt` 拷贝 |
| `Models/SOURCES.md` | 登记新骷髅：来源=脚本生成，许可=项目自有，工具/日期 |
| `README.md` | 同步"模型资产/骷髅"说明（如涉及） |

### 7.3 实施步骤

1. 在 `blender_assets.py` 实现 `build_skull`（先出 8k 左右的草稿验证造型与朝向，再压到 2–4k 预算；只在最终提交控制面数）。
2. Blender 无头生成 GLB 与预览图；检查朝向（正面/侧面/背面三视角；确认面部在 -Z）。
3. 用 `glb_to_model.py` 输出到 `Models/skull/`；检查产物仅 1 个色组、三角面在预算内、包围盒尺寸误差 ≤ 5%。
4. 更新 `BuildSkullGeometry` 与 `build_C8.bat`；构建并启动。
5. 采集游戏内对比截图（同机位、Medium、记录种子）：轮廓、阴影、近距离 2–3 m；与原高模对比再决定是否保留。
6. 性能记录与回退测试（见下）。
7. `tools\run_selftest.bat` 全绿。

### 7.4 验收标准

1. 三角面 2,000–4,000；单色组；包围盒尺寸与原模型误差 ≤ 5%；无退化三角形/NaN。
2. **朝向正确**：骷髅正面朝向玩家；蓄力光球位于口部/面部正前方（截图验证，非背后）。
3. **三项对比截图**（同机位、同画质、同种子/时刻）：① 0.24 缩放下的敌人轮廓；② 阴影形状；③ 相机拉近 2–3 m 的近距离表现。三项均不逊于原高模（可由你人工确认）才合并。
4. 性能：同一场景下三角面/帧与 GPU ms 前后对比写入 `docs/PERF_LOG.md`（预期 18 实例 × 2 通道从约 217 万面/帧降到约 11 万面/帧）。
5. 回退：临时改名 `bin\Models\skull\skull_00.txt`（或删除 `Models/skull` 的 `bin` 副本）→ 游戏正常启动并使用 `skull.txt` 高模；两者都不在时行为与现状一致。
6. `tools\run_selftest.bat` 9/9；构建成功。

### 7.5 回退方案

`BuildSkullGeometry` 的优先级为 `Models/skull/skull_00.txt` → `Models/skull.txt`。删除/改名新目录即完全回退；原 `skull.txt` 永不修改。

### 7.6 风险

- 中：单材质下眼窝不够"暗"会削弱骷髅辨识度——用几何凹陷 + 法线方向 + 预览/实机对比迭代。
- 中：朝向做反——验收项 2 强制检查；建模时在脚本注释中注明 -Z 约定。
- 低：装饰骷髅（0.10–0.16）与新敌人骷髅（0.24）共用同一几何，需同时检查两种缩放下的观感。

---

## 8. S1 — 仪式柱：三平面材质 + 贴图 + 自发光

**目标**：用最小的资产（仪式柱，4 色组 / 168 三角面）打通"三平面调制贴图 + 程序化细节 + BasicLit 自发光 + 局部点光 + manifest 材质元数据"的完整链路；不改顶点格式、蒙皮顶点结构、输入布局、共享布局与根签名。

**依赖**：S0（基线）。与 S0.5 无依赖。

### 8.1 技术设计

1. **保留 bindless 索引 0 作为"无贴图"哨兵**（T2）：
   - 当前 `InitImgui` 第一个取走索引 0（`d3dApp.cpp` L644）；`CbvSrvUavHeap::Init` 从 0 发放（`DescriptorUtil.cpp` L49–71）。
   - 在 `BuildCbvSrvUavDescriptorHeap()`（`Pipeline.cpp` L31–37）中，`Init` 之后、`InitImgui` 之前调用一次 `NextFreeIndex()` 并保留该索引（不释放、不写入 SRV），确保所有后续 SRV 索引 ≥ 1；`0` 表示"无贴图"。
2. **贴图加载与登记**：
   - 使用已编译进 exe 的 `CreateWICTextureFromFile(device, uploadBatch, szFileName, &texture, /*generateMips*/ true)`（`External/DirectXTK12/Inc/WICTextureLoader.h` L85–91），必须在 `Initialize()` 的 `mUploadBatch->Begin/End` 窗口内（`LitShapesApp.cpp` L83–141）。
   - 分配 bindless 索引：`CbvSrvUavHeap::Get().NextFreeIndex()` + `CreateSrv2d(...)`（与 `PostProcess.cpp` L66–68 的写法一致）。
   - 贴图文件缺失时返回索引 0（不失败、不弹窗），自动走无贴图回退。
   - 成员：`LitShapesApp.h` 新增 `std::unordered_map<std::string, TextureSrv> mTextureSets`（`TextureSrv { ComPtr<ID3D12Resource> Resource; uint32_t SrvIndex = 0; }`）与 `bool mTextureDetailEnabled = true`（F1 调试图与贴图开关）。
3. **材质元数据（manifest 可选列）**：
   - 扩展 `TxtModelPart`（`d3dUtil.h` L51–56）与两个 manifest 读取函数（`d3dUtil.cpp` L398–441、L647–698）：解析 `surface=`、`emissive=`、`tex=`；缺列保持默认。
   - `glb_to_model.py` 支持 `--meta <json>`（或自动读取同名 `.meta.json`）按材质名/颜色写入列；不传时输出与现在完全一致。
   - `SceneBuilder.cpp::BuildMaterials`（L22–181）：`addModelMaterials` 优先用 `part.SurfaceType`，其次旧 `surfaceTypeFor`；`emissive > 0` 时设置 `Material::EmissiveStrength` 并走 BasicLit 自发光（不再把发光件挪进 `FxOpaque`）；`tex` 非空时查 `mTextureSets` 填入 `MaterialData.DiffuseMapIndex`。
   - `AddRenderItem`（`RenderPools.cpp` L22–39）：对 BasicLit 材质把 `Mat->EmissiveStrength` 写入 `FxParams.x`（非发光为 0，避免默认 1.0 被误读，见 T4）。
   - `UpdatePerObjectCB`（`VisualSync.cpp` L119–138）：`gMiscUint4 = (FxType, proceduralToggle, emissiveFlag, textureDetailToggle)`；`gMiscFloat4 = ri->FxParams`。
   - `UpdateMaterialBuffer`（`VisualSync.cpp` L149–173）：把材质的贴图索引写入 `MaterialData.DiffuseMapIndex`（不再恒 0）；`NormalMapIndex`/`GlossHeightAoMapIndex` 保持 0。
4. **BasicLit Shader**（`BasicLit.hlsl`）：
   - VS：在 `ApplySkinning` 之前（L43–48）保存本地位置/法线并插值输出（新增着色器语义）；非蒙皮路径直接输出 `vin.PosL/vin.NormalL`。
   - PS：`if (gMiscUint4.w != 0 && matData.DiffuseMapIndex != 0)` 时做三平面采样：
     - `w = normalize(pow(abs(localNormal), 4.0))`；
     - 按 X/Y/Z 主投影采样（`ResourceDescriptorHeap[matData.DiffuseMapIndex]`，`GetAnisoWrapSampler()`），按权重混合；
     - `albedo.rgb *= R * 2.0`；`roughness = saturate(roughness + (G - 0.5) * 0.30)`。
   - 现有程序化家族（10–16）继续生效，与贴图叠加而非二选一。
   - 自发光：在光照结果之后、雾之前 `if (gMiscUint4.z != 0) litColor.rgb += diffuseAlbedo.rgb * gMiscFloat4.x;`（强度 > 1 可越过 Bloom 阈值 0.90）。
   - **三平面法线变换验证（不作为第一阶段渲染功能）**：用一张已知朝向的法线贴图（平面 = (0.5,0.5,1)，偏转 = 已知切线空间方向）配合临时调试编译开关/调试分支，确认世界空间法线方向与预期一致（X/Y/Z 三投影面、静态与蒙皮模型各测一次），截图存档后移除调试分支；不达标则第一阶段只启用 BaseColor + Roughness 调制。
5. **仪式柱资产与材质元数据**：
   - `blender_assets.py::build_ritual_pylon`：可选加倒角/细节（面数仍控制在 150–400），色组保持 4 个；生成配套 `.meta.json`：
     - `stone` / `stoneLight` → `surface=12 tex=stone_detail`（或黑曜 `18` 待 S4）；
     - `rune` → `surface=0 emissive=1.6 tex=rune_detail`；
     - `crystal` → `surface=0 emissive=2.2 tex=crystal_detail`；
   - 重新生成 `Models/props/ritual_pylon/`（旧文件先备份/由 git 保留），manifest 写入可选列。
6. **局部点光**：`UpdateMainPassCB`（`VisualSync.cpp` L175–367）在现有 7 盏点光基础上，加入"距玩家最近、且存活的最多 2 根仪式柱"点光（颜色取水晶青色、范围约 12 m、起始半径 1 m），并保证总数 ≤ `MaxLights`（当前 1 dir + ≤9 point）。
7. **F1 面板**：新增 `Texture Detail` 复选框（默认开，仅调试/对比用，不强制持久化），通过 `gMiscUint4.w` 控制；便于同帧 A/B。
8. **文档**：更新 `README.md` 中"当前没有纹理资产/无材质贴图加载路径"一节（L608–619）为新的三平面 + 调制贴图说明；更新 manifest 格式说明。

### 8.2 文件修改范围

| 文件 | 改动 |
|---|---|
| `tools/gen_textures.py`（新建） | 程序化生成可平铺调试贴图（R=明度调制、G=粗糙度偏移、B=高度）；S1 产出 `stone_detail.png`、`rune_detail.png`、`crystal_detail.png` |
| `Textures/`（新建源目录） | 贴图产物（S1 先放上述 3 张） |
| `tools/blender_assets.py` | `build_ritual_pylon` 增加倒角/细节与 `.meta.json` 生成（或元数据由独立小脚本/手工维护，二选一在实现时固定） |
| `tools/glb_to_model.py` | 可选 `--meta`/`.meta.json` 支持，输出 manifest 可选列；无 meta 时输出与现状一致 |
| `Models/props/ritual_pylon/*` | 重新生成带元数据的 manifest（旧版由 git 保留） |
| `Common/d3dUtil.h` | `TxtModelPart` 增加 `SurfaceType / Emissive / TextureSet`；声明贴图加载辅助（或放在 `LitShapesApp` 内，实现时二选一固定） |
| `Common/d3dUtil.cpp` | manifest 可选列解析；如放 Common 则含 `WICTextureLoader` 上传与 SRV 登记辅助 |
| `Demos/C8_LitShapes/Pipeline.cpp` | `BuildCbvSrvUavDescriptorHeap`（L31–37）保留 bindless 索引 0 |
| `Demos/C8_LitShapes/LitShapesApp.h` | 贴图集合成员、`mTextureDetailEnabled`、`Material::EmissiveStrength` 在 `Common/d3dUtil.h` 的 `Material` 中新增（CPU 字段，不影响共享布局） |
| `Demos/C8_LitShapes/LitShapesApp.cpp` | `Initialize()`（L83–160）在 upload batch 内加载 S1 贴图（按需，失败不阻塞） |
| `Demos/C8_LitShapes/SceneBuilder.cpp` | `BuildMaterials`（L22–181）用元数据替换/优先于 `surfaceTypeFor` 与 `IsGlowPart`；发光材质设置 `EmissiveStrength` 与贴图索引 |
| `Demos/C8_LitShapes/RenderPools.cpp` | `AddRenderItem`（L22–39）把发光强度写入 `FxParams.x`；发光件保留在 Opaque 层 |
| `Demos/C8_LitShapes/VisualSync.cpp` | `UpdatePerObjectCB` 写 `gMiscUint4.z/.w`（L119–138）；`UpdateMaterialBuffer` 写 `DiffuseMapIndex`（L149–173）；`UpdateMainPassCB` 加最近 2 根仪式柱点光（L175–367） |
| `Shaders/BasicLit.hlsl` | VS 输出本地位置/法线；PS 三平面调制采样；自发光项；保留原纯色+程序化路径 |
| `Demos/C8_LitShapes/Hud.cpp` | F1 Render 区新增 `Texture Detail` 复选框（可并入现有 Procedural Materials 附近，L779） |
| `build_C8.bat` | 增加 `Textures\*.png` → `bin\Textures\` 拷贝；若 `Models/props` 已有整目录 xcopy 则无需额外改动（L36） |
| `Models/SOURCES.md` | 登记 S1 贴图（脚本生成、项目自有）与仪式柱元数据 |
| `README.md` | 更新"无纹理资产"说明、manifest 可选列、三平面/自发光说明 |

### 8.3 实施步骤

1. `gen_textures.py` 生成 S1 贴图；目视检查可平铺性（四边无缝）与均值（R≈0.5、G≈0.5）。
2. 实现 bindless 索引 0 保留；实现贴图加载辅助与 `mTextureSets`；先做一个启动自检点（日志/调试文本显示已加载贴图数）。
3. 扩展 manifest 解析与 `TxtModelPart`；用仪式柱的带元数据 manifest 验证旧 manifest 仍兼容。
4. 更新 `BuildMaterials`/`AddRenderItem`/`UpdatePerObjectCB`/`UpdateMaterialBuffer`。
5. 改 `BasicLit`：先出入本地位置/法线并做纯色回归（应完全不变），再加三平面采样与自发光。
6. 三平面法线正确性临时调试验证并截图归档，然后关闭调试分支。
7. 更新仪式柱资产（可选倒角），重新生成 `Models/props/ritual_pylon/` 与 `bin` 副本。
8. 加仪式柱点光；实机白天/黄昏/夜晚截图；对比 S0 基线确认色相与亮度未漂移。
9. 构建、`tools\run_selftest.bat`、写入 `PERF_LOG.md`。

### 8.4 验收标准

1. **自发光**：夜晚仪式柱水晶与符文可辨认发光并触发 Bloom；白天不过曝；发光色组仍受雾影响（远处淡出）。
2. **三平面**：在柱面/斜面/平面上无明显拉伸与接缝；用带方向性图案的测试贴图确认三投影方向正确（不镜像、不旋转错位）。
3. **三平面法线变换**：临时测试图验证世界空间法线方向正确（静态与蒙皮各一次），截图归档；不达标则只保留 BaseColor + Roughness。
4. **回退**：
   - 删除/改名 `bin\Textures\*.png` → 启动正常，画面回退到纯色 + 程序化，无崩溃；
   - 旧 5 列 manifest（任选一个未升级道具）→ 行为与 S0 完全一致；
   - `Texture Detail` 关闭时与 S0 同机位截图无差异（允许极小差异仅来自仪式柱新增点光，如需要可将点光作为独立开关）。
5. **颜色稳定**：仪式柱石座/石鳍的整体色相与平均明度与 S0 基线一致（贴图只加细节）。
6. **局部光预算**：F1/性能面板不报错；总点光数 ≤ `MaxLights`；新增点光只在靠近存活仪式柱时生效。
7. `tools\run_selftest.bat` 9/9；构建成功。
8. `docs/PERF_LOG.md` 记录 S1 的 GPU ms、draw、三角面、贴图数量/分辨率；相对 S0 的 GPU ms 变化明确（Medium 档目标 ≤ +10%）。

### 8.5 回退方案

- 贴图缺失 → 索引 0 → 走纯色 + 程序化（与现状一致）。
- 元数据缺失 → 沿用 `surfaceTypeFor` / `IsGlowPart` 旧逻辑。
- `Texture Detail` 关闭 → 不采样调制图。
- 代码级回退：`BasicLit` 保持 `DiffuseMapIndex == 0 && gMiscUint4.z == 0` 时与改动前等价，可逐项关闭。

### 8.6 风险

- **中**：`BasicLit` 是所有受光物体的唯一着色器，改动面广——必须保证"无贴图、无发光"时走原路径，并用 S0 基线 screenshot diff 校验。
- **中**：三平面 1 张调制图 × 3 次采样/像素（可优化为先按主权重混合 UV 或提前采样），需在 Medium/High 档留意 GPU ms。
- **低-中**：`manifest` 可选列若被某个生成脚本覆盖丢失，会退回旧启发式；`.meta.json` 纳入生成链路并在 `SOURCES.md` 记录。
- **低**：仪式柱新点光可能改变 S0 夜晚氛围——若超出预期可先不加点光、只保留自发光，点光放到 S4 统一管理。

---

## 9. S2 — 骑士模型、蒙皮权重与动画升级

**目标**：把骑士从"低模刚性权重 + 6 片段"升级为"倒角模型 + 合理多骨加权 + 9 片段（含 Dash / Block / Death）"，并接入 S1 的材质能力；玩法时序保持不变。

**依赖**：S1（材质元数据 + 贴图 + 自发光）、S0（基线）。

### 9.1 文件修改范围

| 文件 | 改动 |
|---|---|
| `tools/blender_assets.py` | 1) `emit()`（L249–305）支持多骨权重（顶点组可写多个权重）；2) 新增 `_key_action` 类关键帧辅助，把动作表与骨架模板参数化（先服务骑士，为 S3 墓卫复用）；3) `build_knight`（L497–566）加倒角/更清晰剪影、披风链骨（2–3 根）、关节连接段；4) `build_knight_actions`（L619–737）新增 Dash（0.22 s）、Block（循环）、Death（约 0.9 s，末帧保持）；5) 输出 `.meta.json`（材质表面族/贴图/无发光） |
| `tools/glb_to_model.py` | `CLIP_NAMES`（L29）扩展为包含 `Dash, Block, Death` 及 S3 片段名；确认 top-3 权重打包（L354–365）在真实多权重输入下归一化正确 |
| `Models/player_skinned/`（重新生成） | 新模型 + 新 rig（22 骨 + 披风链骨，建议 ≤ 25 骨）；旧目录完整复制到 `Models/player_skinned_v1/` 归档（不参与构建拷贝，仅回退/对比） |
| `Models/player/`（静态回退） | 保持不动（如需保持与新版一致的剪影，可在 S2 末尾决定是否同步重导；默认不改） |
| `Demos/C8_LitShapes/LitShapesApp.h` | `PlayerAnimState` 扩展（Block 计时、Death 保持标志等，视实现最小化）；新增常量（动作优先级） |
| `Demos/C8_LitShapes/VisualSync.cpp` | `UpdateSkinnedPlayerVisuals`（L814–911）：新增 Block 持续层（按 `mGame.IsBlocking()` 淡入淡出，与移动层混合）、Death 末帧保持、Dash 一次性动作；`TriggerPlayerAction`（L913–941）优先级表扩展为 Death > Hit > Attack > Dash > Cast；`ResetPlayerAnimation`（L943–946）清零新增状态 |
| `Demos/C8_LitShapes/GameFlow.cpp` | 在已存在事件分支接入动画触发：`DashStarted`（L454–458）→ `TriggerPlayerAction("Dash")`；`BlockStarted`（L568–569）→ 可由 `IsBlocking()` 轮询/或信号启动；`PlayerDied`（L547–562）→ `TriggerPlayerAction("Death")`。**不改事件生成逻辑** |
| `Models/SOURCES.md` | 登记升级后的骑士资产（脚本生成、项目自有） |
| `README.md` | 更新骑士片段列表（6 → 9）、骨骼/面数、动作说明 |

### 9.2 设计要点

1. **权重策略**：
   - 盔甲板块保持刚性单骨（符合物理直觉，避免"橡皮"感）；
   - 披风/布条按链骨距离做 2–3 骨渐变权重；
   - 关节连接段（肩、肘、膝、腰）在相邻两骨之间按高度/距离做线性权重，消除关节开缝。
2. **剪影升级**：加宽肩甲、增加头盔缨/披风层次、加倒角；保持高度 1.8 m（`--height 1.8`）；三角面控制在 2,500–4,000。
3. **状态机**：
   - 基础层：Idle / Walk / Run（现有速度加权，不变）；
   - Block 持续层：`mGame.IsBlocking()` 为真时按 ~0.08 s 淡入，权重压过基础层（或被动作层覆盖），Block 时间按循环推进；
   - 一次性动作：Death（最高优先级、末帧保持、不被其他动作打断）、Hit、Attack、Dash、Cast（优先级递减）；沿用现有 0.06 s 淡入 / 0.12 s 淡出逻辑；Death 不淡出。
   - 保持"原地动画、模拟驱动位移/朝向"不变；`mSmoothPlayerYaw` 逻辑保留。
4. **时序对齐**：Attack 0.40 s（与近战 0.07 + 0.09 + 0.29 = 0.45 s 冷却对齐）；Dash 0.22 s = `DashDuration`；Hit 0.30 s。
5. **材质**：骑士 7 色组按 S1 元数据标记表面族/贴图：
   - `steel / steelDark / gold / blade` → `surface=14 tex=metal_detail`；
   - `cloth / leather` → `surface=16 tex=cloth_detail`；
   - `void` → `surface=0`（无细节）。
6. **骨骼上限**：22 + 2–3 链骨 ≤ 25 ≤ 96；顶点索引 ≤ 255。

### 9.3 实施步骤

1. `blender_assets.py`：先实现多骨权重导出并在 Blender 预览中确认顶点组；再改骑士模型（倒角/剪影/链骨）；最后新增 3 个片段。
2. 生成 GLB → 预览图检查 → 转换为 `Models/player_skinned/`（先备份旧目录到 `Models/player_skinned_v1/`）。
3. 检查 rig：骨骼数、片段名与时长、每顶点权重和是否为 1（统计脚本）。
4. 扩展 `CLIP_NAMES`；重新转换并确认 9 片段全部写出。
5. 改 `VisualSync.cpp` 状态机与 `GameFlow.cpp` 事件接入；构建运行，逐项触发动作验证（受击/攻击/施法/闪避/格挡/死亡）。
6. 回退测试 + `tools\run_selftest.bat` + 性能记录。

### 9.4 验收标准

1. 6 个关键动作可辨认：攻击、施法、受击、闪避、格挡（按住）、死亡；Attack 仍 0.40 s 且近战判定不变（selftest 验证）。
2. 关节处无明显开缝/穿插；披风在移动/转身时有跟随摆动（截图或录屏确认）。
3. 材质：骑士金属/布料使用 S1 调制贴图且整体色相不变；`Texture Detail` 关闭时与 S0 骑士一致（除几何/动作升级本身）。
4. 回退链完整：`player_rig.txt` 缺失 → 静态骑士；`Models/player/` 缺失 → 程序化幽灵。
5. `tools\run_selftest.bat` 9/9；构建成功。
6. `docs/PERF_LOG.md` 记录 S2 的 GPU ms、draw、三角面；面数在 2,500–4,000 范围内并说明收益。
7. 资源统计：色组 7、骨骼 ≤ 25、每色组三角面 ≥ 8（不被转换器丢弃）。

### 9.5 回退方案

- 旧版 `Models/player_skinned_v1/` 归档；若新版有不可接受问题，将新版目录移走并把 v1 内容放回（或 `git checkout -- Models/player_skinned`）。
- 运行时三级回退不变：蒙皮 → 静态 `Models/player/` → 幽灵。
- 代码回退：状态机新增分支以 `HasClip` 判定，旧 rig（6 片段）下自动跳过 Dash/Block/Death，不崩溃。

### 9.6 风险

- **中**：手写关键姿势的动作质量取决于作者；先做 Attack/Dash/Death 三个验证流程，再补其余。
- **中**：多骨权重若给盔甲块加权会造成"橡皮甲"——严格按"盔甲刚性、布料渐变、关节过渡"分工。
- **低**：新旧 rig 片段数不同——状态机必须按 `HasClip` 容错。

---

## 10. S3 — 墓卫骨骼动画与多蒙皮演员支持

**目标**：打通"任意数量蒙皮演员"的引擎能力（逐演员骨骼常量绑定），以墓卫为第一个受益者：新增 `Models/warden_skinned/`，7 个阶段动作，眼睛跟随头部；旧静态墓卫与简模回退保留。

**依赖**：S2（角色动画状态机模式、参数化动作脚本、多骨权重）。

### 10.1 核心结构性改动：逐演员骨骼 CB

当前：
- `Draw()`（`LitShapesApp.cpp` L351–357）与 `DrawShadowPass()`（`PostProcess.cpp` L286–292）都只绑定一次 `mPlayerBonesCB` 后绘制整个 `Skinned` 层。
- 新增方式（不改共享布局/根签名）：
  1. `RenderItem`（`LitShapesApp.h` L28–52）新增 CPU 侧成员：`DirectX::GraphicsResource MemHandleToBonesCB;` 与 `bool UsesBones = false;`。
  2. `DrawRenderItems`（`RenderPools.cpp` L41–57）：绘制每个 `ri` 前，若 `ri->UsesBones` 则 `SetGraphicsRootConstantBufferView(GFX_ROOT_ARG_BONES_CBV, ri->MemHandleToBonesCB.GpuAddress())`；主通道与阴影通道共用该函数，两处自动生效。
  3. 移除 `Draw()` 与 `DrawShadowPass()` 中一次性绑定 `mPlayerBonesCB` 的代码，改为在每帧计算完每个蒙皮演员的骨骼矩阵后，把当帧常量句柄写入该演员所有部件的 `MemHandleToBonesCB` 并置 `UsesBones = true`（玩家与墓卫统一）。
  4. 每演员每帧分配一个 `SkinnedCB`（96 × 64 B = 6 KB；玩家 1 + 墓卫 ≤3 = 4 个/帧，走现有 `mLinearAllocator->AllocateConstant`，随帧资源 fence 生命周期回收）。
- 注意：`SkinnedData::GetFinalTransforms` 输出的矩阵已转置为着色器乘法约定（`SkinnedData.cpp` L260），直接拷贝进 `SkinnedCB` 即可，不要重复转置。

### 10.2 墓卫资产

- `Models/warden_skinned/`（新建）：
  - 骨架：复用骑士拓扑（Root/Hips/Spine/Chest/Neck/Head/肩臂手/髋腿脚）+ 长戟骨（挂 `Hand.R`）+ 披风/后摆链骨 2–3 根；建议 ≤ 40 骨（≤ 96 上限）。
  - 动作（7 个，全部原地）：`Spawn` 0.8 s（对齐 `WardenSpawnTime`）、`Stalk` 循环 ~1.0 s、`Windup` 0.7 s（`WardenWindupTime`）、`Charge` 0.9 s（`WardenChargeMaxTime`）、`Recover` 1.2 s（`WardenRecoverTime`，撞墙 `WardenWallRecoverTime = 1.7 s` 时可停在末帧/回环）、`Hit` ~0.25 s、`Death` 1.0 s（`actor.DeathTimer = 1.0`）。
  - 材质色组：`armor`、`armorDark`、`cloth`（含视锥遮罩）、`rune`（发光）、`weapon`、`eyes`（发光，绑定 `Head` 骨）。带 S1 元数据（surface 14/16、emissive、贴图）。
  - 高度 3.6 m（现有 `Models/warden` 尺度）；三角面 3,000–5,000。
- 旧 `Models/warden/` 原样保留作为回退；`Models/warden_skinned/` 不覆盖任何现有文件。

### 10.3 文件修改范围

| 文件 | 改动 |
|---|---|
| `Demos/C8_LitShapes/LitShapesApp.h` | `RenderItem` 增加 `MemHandleToBonesCB / UsesBones`；`ModelActor` 或新增 `WardenAnim` 结构（每演员 clip/time/blend 状态）；成员：`SkinnedData mWardenSkin`、蒙皮墓卫部件与片段列表、`mUseSkinnedWarden`、`mWardenAnim` 数组、`mWardenBoneMats` 等 |
| `Demos/C8_LitShapes/LitShapesApp.cpp` | `Initialize()`（L74–179）加载 `Models/warden_skinned/`（`BuildSkinnedTxtModelGeometrySet`）；`Draw()`（L351–357）改为逐项绑定（经 `DrawRenderItems`） |
| `Demos/C8_LitShapes/PostProcess.cpp` | `DrawShadowPass()`（L286–292）移除一次性骨骼绑定；保留 skinned 层阴影绘制（由 `DrawRenderItems` 逐项绑定） |
| `Demos/C8_LitShapes/RenderPools.cpp` | `DrawRenderItems`（L41–57）逐项绑定骨骼 CB；`BuildWardens`（L192–245）优先创建蒙皮部件（`RenderLayer::Skinned`、`UsesBones=true`），缺少蒙皮资产时走现有静态模型/简模路径；发光部件（rune/eyes）走 BasicLit 自发光，不再额外创建独立眼睛 FX 小球（非蒙皮路径保留原逻辑） |
| `Demos/C8_LitShapes/ActorVisuals.cpp` | `UpdateWardenVisuals`（L213–365）：改为按 `WardenPhase` + `PhaseTimer` + `SpawnTimer` + `HitFlash`/事件驱动蒙皮动画状态机；计算每演员骨骼矩阵并分配 `SkinnedCB`；蓝色/橙色蓄力发光脉冲改为修改发光部件的 `FxParams.x`；保留根位移/转向平滑/出土/冲锋方向等现有行为；死亡仍下沉并播放 Death；眼睛不再使用硬编码局部坐标 |
| `Demos/C8_LitShapes/VisualSync.cpp` | 玩家蒙皮路径（L814–911）改为把本帧骨骼常量句柄写入各玩家部件的 `MemHandleToBonesCB` 并置 `UsesBones=true`；`UpdateMainPassCB` 不变 |
| `tools/blender_assets.py` | 新增 `WARDEN_BONES` 与 `build_warden_actions`（复用 S2 的参数化动作辅助）；`run_asset` 按资产选择动作集；`build_warden`（L834）输出 `.meta.json` |
| `tools/glb_to_model.py` | `CLIP_NAMES` 已含 S3 片段；无需其他改动 |
| `Models/warden_skinned/*`（生成） | 蒙皮墓卫 + `warden_rig.txt` + manifest（含元数据） |
| `build_C8.bat` | 增加 `Models\warden_skinned\*.txt` → `bin\Models\warden_skinned\` 拷贝（参照 player_skinned 的写法） |
| `Models/SOURCES.md` | 登记蒙皮墓卫（脚本生成、项目自有） |
| `README.md` | 更新墓卫资产/动画/回退说明与 `Models` 目录清单 |

### 10.4 实施步骤

1. **先做引擎能力**：改 `RenderItem`/`DrawRenderItems`，把玩家蒙皮改走逐项绑定，移除两处一次性绑定；不改资产，验证玩家动画/阴影与 S2 一致（回归）。
2. 加 `warden_skinned` 加载与回退链；确认旧静态墓卫仍正常（蒙皮资源缺失时）。
3. Blender：墓卫骨架 + 7 动作；生成 GLB/预览/转换；统计骨数/片段时长/权重。
4. `BuildWardens` 支持蒙皮路径；`UpdateWardenVisuals` 接状态机与逐演员骨骼 CB。
5. 验证三只墓卫同时在场、不同阶段、阴影与眼睛；回退三级测试。
6. `tools\run_selftest.bat`；性能记录。

### 10.5 验收标准

1. 3 只墓卫同屏可同时处于不同阶段并播放不同动作，互不串骨骼；阴影形状随动作正确变化。
2. 眼睛（发光色组）跟随头部骨骼，不再飘在体外；蓄力时发光增强。
3. 冲锋/蓄力的朝向与现有地面预警线（14.5 m）方向一致；未改变任何判定（selftest 验证）。
4. 三维回退链全部验证：`warden_skinned` 缺失 → 静态 `Models/warden/` → 盒/球简模。
5. 骨骼数 ≤ 96、索引 ≤ 255；蒙皮部件面数 3,000–5,000。
6. 玩家蒙皮在改动后与 S2 画面一致（回归通过）。
7. `tools\run_selftest.bat` 9/9；`docs/PERF_LOG.md` 记录 S3 的 GPU ms、draw、三角面。

### 10.6 回退方案

- 引擎：逐项绑定在 `UsesBones=false` 时与原行为等价，可逐演员关闭。
- 资产：`mUseSkinnedWarden` 为假时走现有 `BuildWardens` 静态/简模分支；删除 `Models/warden_skinned/` 即回退。
- 玩家：若逐项绑定引入回归，保留原路径（先只给墓卫启用逐项绑定，再切换玩家）——实现时通过"玩家/敌人分别开关"降低风险。

### 10.7 风险

- **中高**：唯一必须改渲染代码结构的阶段。缓解：先改绑定方式并用现有玩家做回归，再上墓卫内容；`DrawRenderItems` 改动保持最小。
- **中**：眼睛改为头部骨骼的发光色组后，发光脉冲需通过部件 `FxParams` 动画实现（与 Boss 核心相同的做法）。
- **低-中**：3 个墓卫各自 6 KB 骨骼常量，`GraphicsMemory` 分配量很小，但需确认每帧常量在 `Commit()` 之前提交（现有生命周期不变）。
- **低**：阴影通道 `skinned` PSO 与 `shadow_skinned` VS 已支持 4 权重蒙皮，无需改 Shader 结构。

---

## 11. S4 — 场景、光照、阴影、特效打磨与 SSAO 评估

**目标**：把 S1–S3 验证过的能力铺开到场景；补齐暖冷光对比、材质一致性、阴影质量、环境特效与基础剔除；用数据评估 SSAO 是否值得加入。

**依赖**：S1、S2、S3。

### 11.1 A. 必做项（不新增渲染通道）

| 方向 | 文件 | 具体内容 |
|---|---|---|
| 局部暖光 | `VisualSync.cpp::UpdateMainPassCB`（L175–367） | 灯笼（6 盏）与仪式柱加入点光候选池：按距玩家距离选取最近 ≤4 盏；总点光数 ≤ `MaxLights`（1 dir + ≤11 point）；夜间权重更高，白天自动减弱/关闭 |
| 阴影软化 | `Shaders/Common.hlsl::CalcShadowFactor`（L76–108） | 3×3 换为 5×5 或旋转采样 PCF；保持深度偏移与纹素对齐；Medium/High 可区分核大小，Low 仍关闭阴影 |
| 材质家族补齐 | `BasicLit.hlsl`、`SceneBuilder.cpp`、各 manifest/`.meta.json` | 新增表面族 17 锈铁、18 黑曜；修正不一致：玩家布/皮不再套金属；僵尸补 skin/rag/bone 表面族；仪式柱水晶不再套苔藓；灯笼火焰改为自发光 + 暖色点光；栅栏用锈铁 |
| 地面观感 | `BasicLit.hlsl`（L134–158 地面分支） | 减弱砖缝对比、加不规则性，去掉"调试网格"感；保持 WorldXZ 程序化、无额外贴图依赖 |
| 环境特效 | `GameFX.hlsl`、`ActorVisuals.cpp`/`VisualSync.cpp` | 新增 1–2 个不喧宾夺主的 FX：仪式柱/灯笼下方柔和地面光斑（加法混合 quad）、魂火余烬（复用现有 trail 池或新增受控粒子）；参数走 `gMiscUint4/gMiscFloat4`，不新增通道 |
| 基础剔除 | `RenderPools.cpp::DrawRenderItems`、`SceneBuilder.cpp` | 利用 `SubmeshGeometry::Bounds`（`MeshUtil.h`）做 CPU 距离/视锥剔除（静态道具与远景先做），阴影通道同样生效；实例化（道具）作为可选后续，不纳入 S4 必做 |
| 贴图/材质扩展 | `tools/gen_textures.py`、`Textures/` | 产出 `metal_detail / bone_detail / cloth_detail / wood_detail` 并在骑士/墓卫/僵尸/道具启用的元数据中引用 |

### 11.2 B. SSAO 评估（只评估，不默认实现）

**已在源码验证的前置条件**：
- 主深度缓冲为 `D24_UNORM_S8_UINT`（`d3dApp.h` L144），仅创建 DSV、无 SRV（`d3dApp.cpp` L252–281）；`mDepthStencilBuffer` 为 protected，可在 `LitShapesApp` 访问。
- `PerPassCB` 已有 `gSceneDepthMapIndex`、`gSsaoAmbientMap0Index`、`gSsaoAmbientMap1Index`、`gSsaoEnabled` 槽位（`SharedTypes.h` L118–134），**不需要改 cBuffer 布局**。
- `OnResize` 会重建离屏目标（`LitShapesApp.cpp` L181–192），深度 SRV 需同步重建。
- 若实现，需要：深度资源改 typeless（或 `D32_FLOAT`）+ 额外 SRV；新增 AO 渲染目标（1 个）+ 1–2 个 PSO + 1 个着色器（如 `Shaders/Ssao.hlsl`，新文件需同步 `build_C8.bat` 与 `.vcxproj` 复制项）+ 合成阶段应用；Low 档关闭。

**评估交付物**（先做，不写实现）：
1. 在现有 S0–S3 基线上估算：深度 SRV + AO pass（半分辨率）+ 合成采样总计新增 GPU ms（以现有 GPU 时间戳或临时计时初测）。
2. 对比截图（同机位、Medium、夜/日各一组）：AO 开启前后在石缝、柱脚、盔甲层叠、地面接触处的立体感差异；检查是否出现光晕、噪点、透明骷髅叠加异常。
3. 结论报告：写清收益、代价、画质档归属、风险，提交你拍板。

**go / no-go 门槛（全部满足才进入实现）**：
1. Medium 档下 AO 通道开销 ≤ 当前帧 GPU 时间的 15%。
2. 收益可量化且肉眼可辨（接触阴影/层叠立体感提升，无明显噪点/光晕）。
3. Low 档可完全关闭且无残留（与当前 Low 一致）。
4. 不破坏现有绘制顺序与半透明骷髅/FX 叠加正确性（天空 → 不透明 → 蒙皮 → 实例 → FX → 后处理）。
5. 不修改共享布局、根签名、第三方代码。

### 11.3 文件修改范围（必做项）

| 文件 | 改动 |
|---|---|
| `Demos/C8_LitShapes/VisualSync.cpp` | 最近 N 盏灯笼/仪式柱点光选择（L223–287） |
| `Shaders/Common.hlsl` | 阴影 PCF 核升级（L76–108） |
| `Shaders/BasicLit.hlsl` | 新增表面族 17/18；地面砖缝减弱；修正细节分配逻辑（配合元数据） |
| `Shaders/GameFX.hlsl` | 新增地面光斑/余烬 FX 分支（仅用现有 FxParams 通道） |
| `Demos/C8_LitShapes/SceneBuilder.cpp` | 材质家族与道具元数据更新；灯笼火焰发光；地面/场景参数微调 |
| `Demos/C8_LitShapes/RenderPools.cpp` | `DrawRenderItems` 加入基于 `SubmeshGeometry::Bounds` 的 CPU 距离/视锥剔除（`RenderItem` 可缓存 bounds 引用/中心） |
| `tools/gen_textures.py`、`Textures/` | 新增 `metal_detail / bone_detail / cloth_detail / wood_detail` |
| `Models/` 各 `manifest.txt`/`.meta.json` | 补全表面族/发光/贴图元数据（骑士兵/墓卫/僵尸/灯笼/栅栏等） |
| `Models/SOURCES.md`、`README.md` | 同步新增贴图/材质说明与画质/性能说明 |
| （SSAO 评估通过后才追加）`Common/d3dApp.cpp`、`Demos/C8_LitShapes/LitShapesApp.cpp`、`PostProcess.cpp`、`Pipeline.cpp`、`Shaders/Ssao.hlsl` | 深度 SRV、AO pass、PSO、合成应用、`OnResize` 重建、`build_C8.bat` 拷贝 |

### 11.4 实施步骤（必做项）

1. 局部暖光：先只加灯笼点光与仪式柱点光（最近 N 选择），实机夜/昼对比，避免全场景过亮。
2. 材质/元数据统一：补齐全部模型元数据，逐项对比修正前后的材质语言（尤其玩家布/皮、僵尸、灯笼、仪式柱）。
3. 阴影软化 + 地面砖缝减弱；对比 Low/Medium/High。
4. 环境 FX 与剔除；记录 draw/三角面下降。
5. SSAO 评估（只做测量与截图报告，不改实现）。
6. 构建、`tools\run_selftest.bat`、`PERF_LOG.md`。

### 11.5 验收标准

1. 冷环境 + 暖局部光在同一机位成立：夜晚灯笼/仪式柱/墓卫符文附近有可读暖光，不淹没冷色环境；与 S0 基线对比截图存档。
2. 三档画质均可用；Medium 档 GPU ms 相对 S0 ≤ +30% 记录在案；High 同样记录。
3. 材质语言一致：玩家披风/皮具为布/皮细节、僵尸有表面细节、仪式柱水晶为晶体、灯笼火焰发光、栅栏锈铁。
4. 阴影：无可见条纹/闪烁；低档关闭正常。
5. 剔除不导致道具/阴影缺失（对比剔除前后同机位截图一致）。
6. `tools\run_selftest.bat` 9/9；构建成功。
7. SSAO 评估报告已提交（结论可为 no-go，则零代码改动）。
8. 所有回退测试通过。

### 11.6 回退方案

- 打磨项均为参数/着色器分支，可逐项关闭（阴影核、材质族、FX 开关、剔除距离阈值）。
- SSAO 若评估通过并实现：以 `gSsaoEnabled` + 画质档控制，Low 强制关闭；出现回归可整体关闭 AO pass 回到无 AO 路径。

### 11.7 风险

- **中**：新增点光可能使夜晚过亮/过暖，破坏冷环境基调——用"最近 N + 夜间权重 + 距离衰减"控制，并固定截图对比。
- **中**：`BasicLit` 再次改动面广——保持纯色/无贴图路径等价，逐项开关。
- **中**：SSAO 涉及 `d3dApp.cpp` 深度资源格式与 `OnResize` 重建——必须通过 go/no-go 再动，且只改必要部分。
- **低**：CPU 剔除逻辑写错导致物体消失——用基线与逐层截图验证；剔除默认只作用于远景/静态道具。

---

## 12. 跨阶段机制

### 12.1 性能记录协议（`docs/PERF_LOG.md`）

字段固定：

| 阶段 | 日期 | 分辨率 | 画质 | VSync | 种子 | daylight | 敌情（骷髅/僵尸/墓卫/巫妖） | GPU ms（F1） | CPU 间隔 ms（标题栏） | 场景 draw | 可见项 | 三角面/帧 | 截图 | 结论/备注 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|

测量规则：
- 固定窗口默认尺寸（1280×720，记录实际分辨率）；固定难度 Standard；记录种子与 daylight。
- **GPU ms** 取 F1 `mGpuFrameMs`（平滑值），同一场景连续采样 3 次取中位数；**CPU 间隔**取标题栏 `mspf`，两者不可混用。
- 画质档至少记录 Medium 对比；Low/High 在 S0 建立基线后，于涉及全局 Shader/光照阶段（S1、S4）复测。
- 每阶段至少记录：基线对比行 + 新场景行；截图放 `.screenshots/`（不提交），文件名为 `s<阶段>_<画质>_<时段>_<说明>.png`，并在表中记录文件名。
- 每行结论写清"相对上一阶段的变化原因"。

### 12.2 资产来源记录（`Models/SOURCES.md`）

- 覆盖 `Models/` 与 `Textures/` 全部文件/目录；新资产在加入的同一阶段登记。
- 字段：资产 / 路径 / 来源 / 生成工具与版本 / 许可 / 日期 / 备注。
- 现有未知来源资产（`skull.txt`、`car.txt`、`*.m3d`、`knight_vaporworks.glb`）在 S0 如实登记"仓库内无来源/许可记录"，并注明运行时不使用后三者。

### 12.3 回退矩阵（每阶段必须验证）

| 缺失/异常 | 期望行为 | 验证方式 |
|---|---|---|
| `Models/skull/`（新骷髅） | 回退 `Models/skull.txt` | 改名/删除 bin 副本后启动 |
| `Textures/`（S1 贴图） | 索引 0 → 纯色 + 程序化 | 改名 bin 副本后启动 |
| manifest 可选列（元数据） | 旧启发式 / 默认材质 | 用旧 5 列 manifest 启动 |
| `Models/player_skinned/player_rig.txt` | 静态骑士 → 幽灵 | 改名后启动 |
| `Models/warden_skinned/` | 静态 `Models/warden/` → 盒/球简模 | 改名后启动 |
| `Texture Detail` 关闭（F1） | 不采样调制贴图，其余行为不变 | 同机位截图对比 |
| 新片段缺失（旧 rig） | 状态机按 `HasClip` 跳过 | 用旧 rig 启动 |

### 12.4 构建与验证命令

```bat
:: 构建 Debug|x64 并同步 Shader/模型
build_C8.bat

:: 从 bin 启动游戏
cd bin
LitShapes_debug64.exe

:: 完整无头回归（3 难度 × 3 种子）
tools\run_selftest.bat

:: 单组无头回归
cd bin
LitShapes_debug64.exe --selftest --seed=20261209 --seconds=180 --preset=1
```

说明：资源路径相对 `bin/`；必须从 `bin/` 启动；`build_C8.bat` 中 VS 路径按本机安装位置调整，调整属环境差异，不混入功能提交。

### 12.5 每阶段交付清单（DoD）

每个阶段结束前必须提供：
1. 本阶段改动文件清单（对应本计划 §6–§11 的范围；如超出范围需说明原因）。
2. `build_C8.bat` 构建结果（成功/失败与关键输出）。
3. `tools\run_selftest.bat` 结果（9 组通过，退出码 0）。
4. 实机截图（`.screenshots/`，含回退测试截图）。
5. `docs/PERF_LOG.md` 新增记录（GPU ms / draw / 可见项 / 三角面 / 截图名）。
6. 回退测试结果（按 §12.3 对应行）。
7. `Models/SOURCES.md` 更新（如有资产变更）。
8. `git diff --check` 通过（无空白错误）。

---

## 13. 风险登记与 go/no-go 门槛

| 编号 | 风险 | 等级 | 影响阶段 | 缓解措施 |
|---|---|---|---|---|
| R1 | 骷髅朝向做反（-Z 约定） | 中 | S0.5 | 脚本注释 + 验收强制检查正面/光球相对位置 |
| R2 | 单材质骷髅眼窝发灰、辨识度不足 | 中 | S0.5 | 几何凹陷 + 多轮预览/实机对比；不达标不合并 |
| R3 | `BasicLit` 改动影响所有受光物体 | 中 | S1、S4 | 保底走原路径；F1 开关 + S0 截图 diff 校验 |
| R4 | bindless 索引 0 哨兵被占用 | 中 | S1 | 在 `InitImgui` 之前保留索引 0；启动自检确认贴图索引 ≥1 |
| R5 | manifest 元数据被生成脚本覆盖丢失 | 低-中 | S1–S4 | `.meta.json` 纳入生成链路；`SOURCES.md` 记录；旧启发式兜底 |
| R6 | 三平面采样增加 GPU 开销 | 中 | S1、S2、S4 | 先 BaseColor+Roughness 单图；记录 GPU ms；必要时降分辨率/简化采样 |
| R7 | 三平面法线变换错误（后续上法线贴图时爆发） | 中 | S1 | S1 即用测试图验证并归档，不达标不上 Normal Map |
| R8 | 骑士动作/权重质量不达标 | 中 | S2 | 盔甲刚性/布料渐变分工；先做 3 个关键动作验证流程 |
| R9 | 逐演员骨骼 CB 改动引入玩家回归 | 中高 | S3 | 分两步：先改绑定并回归玩家，再切墓卫；保留玩家旧路径开关 |
| R10 | 墓卫眼睛/发光件脱离头部 | 中 | S3 | 眼睛并入头部骨骼发光色组；截图/远景检查 |
| R11 | 新增点光导致夜晚过亮/超预算 | 中 | S1、S4 | 最近 N 选择 + 夜间权重 + 距离衰减；记录点光数量 |
| R12 | SSAO 收益不足或超预算 | 中 | S4 | 先评估后实现；go/no-go 门槛；Low 档关闭 |
| R13 | 深度 SRV 改动影响阴影/后处理 | 中 | S4（SSAO） | 仅在评估通过后实施；D24 typeless + `OnResize` 重建；逐项对比 |
| R14 | CPU 剔除误删可见物体/阴影 | 低-中 | S4 | 仅远景/静态道具；同机位截图对比 |
| R15 | 外部资产/来源记录缺失 | 低 | 全流程 | `Models/SOURCES.md` 强制登记；第一阶段只用项目自有生成资产 |
| R16 | 新增资源目录未同步到 `bin/` | 低 | S0.5、S1、S3 | 每阶段更新 `build_C8.bat` 并验证从 `bin/` 启动 |

**SSAO go/no-go 门槛**：见 §11.2（性能 ≤15%、收益可辨、Low 可关、不影响绘制顺序、不动共享布局/根签名/第三方）。评估结论为 no-go 时，S4 不产生任何 SSAO 相关代码。

---

## 14. 附录

### 附录 A：三类清单

**A-1 需要制作的美术资产（人工/脚本创作，按阶段）**

| 阶段 | 资产 | 说明 |
|---|---|---|
| S0.5 | 哥特骷髅 `Models/skull/skull_00.txt` | 项目自有、2–4k 面、单材质、面朝 -Z |
| S1 | `Textures/stone_detail.png`、`rune_detail.png`、`crystal_detail.png` | 调制贴图（程序化生成） |
| S1 | 仪式柱细节/倒角 + 元数据 | 可选倒角，色组保持 4 个 |
| S2 | 骑士 neo 模型 + 新 rig（9 片段、多骨权重、披风链骨） | 2,500–4,000 面 |
| S2 | `Textures/metal_detail.png`、`cloth_detail.png` | 程序化调制贴图（S2 起用） |
| S3 | 墓卫蒙皮模型 + rig（7 片段、长戟骨、眼睛发光色组） | 3,000–5,000 面、≤40 骨 |
| S3 | `Textures/bone_detail.png`（按需） | 用于骨类色组 |
| S4 | `Textures/wood_detail.png`、材质元数据补齐 | 道具/敌人材质统一 |

**A-2 需要新增的代码功能**

| 阶段 | 功能 | 主要位置 |
|---|---|---|
| S0 | 帧统计（draw/可见项/三角面）+ F1 只读显示 | `LitShapesApp.h/.cpp`、`RenderPools.cpp`、`Hud.cpp` |
| S0.5 | `BuildSkullGeometry` 低模优先 + 回退 | `d3dUtil.cpp` |
| S1 | bindless 索引 0 保留 | `Pipeline.cpp` |
| S1 | 贴图加载（WIC + bindless SRV 登记） | `d3dUtil.*` 或 `LitShapesApp.*` |
| S1 | manifest 可选列解析 + `TxtModelPart` 扩展 | `d3dUtil.h/.cpp`、`glb_to_model.py` |
| S1 | `BasicLit` 三平面采样 + 自发光 + 本地位置插值 | `BasicLit.hlsl` |
| S1 | 材质元数据 → `Material`/`MaterialData` 映射、发光写入 `FxParams` | `SceneBuilder.cpp`、`RenderPools.cpp`、`VisualSync.cpp` |
| S1 | 仪式柱局部点光（最近 N） | `VisualSync.cpp` |
| S1 | F1 `Texture Detail` 调试开关 | `Hud.cpp`、`LitShapesApp.h` |
| S2 | 多骨权重导出 | `blender_assets.py` |
| S2 | 动作表参数化 + Dash/Block/Death | `blender_assets.py`、`glb_to_model.py` |
| S2 | 玩家动画状态机扩展（Block 层、Death 保持、Dash） | `VisualSync.cpp`、`GameFlow.cpp` |
| S3 | **逐演员骨骼 CB 绑定** | `LitShapesApp.h`、`RenderPools.cpp`、`LitShapesApp.cpp`、`PostProcess.cpp`、`VisualSync.cpp` |
| S3 | 墓卫加载/回退链、蒙皮渲染池、阶段动画状态机 | `LitShapesApp.cpp`、`RenderPools.cpp`、`ActorVisuals.cpp` |
| S4 | 最近 N 灯笼/仪式柱点光、阴影 PCF 升级 | `VisualSync.cpp`、`Common.hlsl` |
| S4 | 表面族 17/18、材质统一、地面观感 | `BasicLit.hlsl`、`SceneBuilder.cpp` |
| S4 | 环境 FX（光斑/余烬） | `GameFX.hlsl`、`ActorVisuals.cpp`/`VisualSync.cpp` |
| S4 | CPU 距离/视锥剔除 | `RenderPools.cpp` |
| S4 | SSAO 评估（报告）；通过后才实现深度 SRV + AO pass | `d3dApp.cpp`、`LitShapesApp.cpp`、`PostProcess.cpp`、`Pipeline.cpp`、新 Shader |

**A-3 现有系统已支持、可直接利用的能力**

- 通用蒙皮加载路径（任意带 skin 的 GLB 均可走 `BuildSkinnedTxtModelGeometrySet`）。
- 骨骼局部空间多片段混合、片段缺失自动回退（`SkinnedData`）。
- 3 套 FrameResource + 逐帧 `GraphicsMemory` 常量分配 + GPU 时间戳计时。
- bindless 描述符堆（16384 槽）、7 个预置采样器（含 Aniso Wrap 与阴影比较采样器）。
- `WICTextureLoader` / `DDSTextureLoader` 已编译进 exe；`ResourceUploadBatch` 上传与 `GenerateMips` 可用。
- `MaterialData` 已有 `DiffuseMapIndex / NormalMapIndex / GlossHeightAoMapIndex` 字段；`PerPassCB` 有未用 uint 槽位；`PerObjectCB::gMiscUint4/gMiscFloat4` 可传逐对象参数。
- 5 参数根签名 + 两个 bindless 标志，足以支撑 S1–S4（SSAO 也不需要改根签名）。
- 程序化天空、昼夜、雾、HDR/Bloom/ACES、3 档画质、阴影调试图、F1 实时调参。
- 全部模型的"缺失即回退"机制（manifest / rig 缺失 → 简模）。
- 50 种模拟事件与完整的阶段/计时接口（动画驱动无需改 `SurvivalGame`）。
- `SubmeshGeometry::Bounds` 已在加载器计算（`MeshUtil.h`、`d3dUtil.cpp` L343–345、L597–599），可直接用于 CPU 剔除。

### 附录 B：关键文件与行号索引（计划编写时已验证）

| 主题 | 文件与位置 |
|---|---|
| 根签名 5 参数与 bindless 标志 | `Demos/C8_LitShapes/Pipeline.cpp` L39–76 |
| 输入布局（含 TEXCOORD/TANGENT） | `Pipeline.cpp` L138–152 |
| PSO 构建（含 shadow_skinned / FX） | `Pipeline.cpp` L155–320 |
| 描述符堆构建（索引 0 问题） | `Pipeline.cpp` L31–37、`Common/DescriptorUtil.cpp` L49–71、`Common/d3dApp.cpp` L642–644 |
| 主/阴影通道绘制顺序与骨骼绑定 | `LitShapesApp.cpp` L273–439（L351–357）、`PostProcess.cpp` L258–301（L286–292） |
| 逐帧常量与材质缓冲 | `VisualSync.cpp` L119–173、L175–367 |
| 玩家蒙皮状态机 | `VisualSync.cpp` L814–946 |
| 骷髅实例化 | `RenderPools.cpp` L59–142 |
| 墓卫视觉同步（含硬编码眼睛） | `ActorVisuals.cpp` L213–365（L349–363） |
| 模型材质/表面族/发光判定 | `SceneBuilder.cpp` L22–181（L112–168）、`AppInternal.h` L54–94 |
| 静态/蒙皮加载器 | `Common/d3dUtil.cpp` L252–441、L445–698；`Common/d3dUtil.h` L51–67、L156–187 |
| 材质与贴图索引字段 | `Common/d3dUtil.h` L217–250；`Shaders/SharedTypes.h` L148–165 |
| 共享 cBuffer 布局 | `Shaders/SharedTypes.h` L47–66（PerObject）、L80–145（PerPass）、L216–219（Skinned）、L358–368（InstanceData） |
| 光照与蒙皮函数 | `Shaders/LightingUtil.hlsl` L32–47；`Shaders/Common.hlsl` L76–138；`Shaders/BasicLit.hlsl` L4–252 |
| 后处理与合成 | `PostProcess.cpp` L22–88、L303–417；`Shaders/PostProcess.hlsl` L36–132 |
| 深度缓冲创建与格式 | `Common/d3dApp.cpp` L252–281；`Common/d3dApp.h` L143–145 |
| 标题栏 CPU 帧间隔 | `Common/d3dApp.cpp` L694–702 |
| F1 Render 面板 | `Demos/C8_LitShapes/Hud.cpp` L739–789 |
| Blender 脚本骨架/动作/资产表 | `tools/blender_assets.py` L175–305、L472–737、L834–945、L1021–1038、L1105–1140 |
| GLB 转换器（片段名/合并/权重/写文件） | `tools/glb_to_model.py` L29、L328–365、L368–388、L494–593、L596–676 |
| 骷髅朝向与蓄力光球 | `SurvivalGame.cpp` L1251、L3112；`ActorVisuals.cpp` L34–40 |
| 近战/闪避/墓卫/Boss 时序常量 | `SurvivalGame.h` L515–537、L577–588、L638–648 |
| 资源同步清单 | `build_C8.bat` L29–41 |

### 附录 C：动画片段 ↔ 玩法常量对齐表

| 角色 | 片段 | 时长/循环 | 对齐常量（`SurvivalGame.h`） | 触发方式 |
|---|---|---|---|---|
| 骑士 | Idle | 2.0 s 循环 | — | 速度加权 |
| 骑士 | Walk | 1.0 s 循环 | `PlayerSpeed` 比例 | 速度加权 |
| 骑士 | Run | 0.6 s 循环 | `PlayerSpeed` 比例 | 速度加权 |
| 骑士 | Attack | 0.40 s | 近战 0.07 + 0.09 + 0.29 = 0.45 s | `MeleeSwung` 事件 |
| 骑士 | Cast | 0.40 s | — | `BoltFired` 事件 |
| 骑士 | Hit | 0.30 s | `InvulnerableTime = 1.05 s` | `PlayerHit` 事件 |
| 骑士 | Dash（S2 新增） | 0.22 s | `DashDuration = 0.22 s` | `DashStarted` 事件 |
| 骑士 | Block（S2 新增） | ~0.6–0.8 s 循环 | 按住 `Q`/中键期间 | `mGame.IsBlocking()` 轮询淡入/淡出 |
| 骑士 | Death（S2 新增） | ~0.9 s，末帧保持 | 结算 | `PlayerDied` 事件 |
| 墓卫 | Spawn（S3） | 0.8 s | `WardenSpawnTime = 0.8 s` | `WardenPhase::Spawning` |
| 墓卫 | Stalk（S3） | 循环 ~1.0 s | `WardenStalkSpeed` | `WardenPhase::Stalk` |
| 墓卫 | Windup（S3） | 0.7 s | `WardenWindupTime = 0.7 s` | `WardenPhase::Windup` |
| 墓卫 | Charge（S3） | 0.9 s | `WardenChargeMaxTime = 0.9 s` | `WardenPhase::Charge` |
| 墓卫 | Recover（S3） | 1.2 s（墙撞 1.7 s） | `WardenRecoverTime / WardenWallRecoverTime` | `WardenPhase::Recover` |
| 墓卫 | Hit（S3） | ~0.25 s | `HitFlash` | `WardenHit` 事件/受击闪白 |
| 墓卫 | Death（S3） | 1.0 s | `actor.DeathTimer = 1.0` | `WardenKilled` 事件 |

### 附录 D：变更影响面汇总（文件 × 阶段）

| 文件/目录 | S0 | S0.5 | S1 | S2 | S3 | S4 |
|---|---|---|---|---|---|---|
| `tools/blender_assets.py` | | ● | ● | ● | ● | |
| `tools/glb_to_model.py` | | | ● | ● | ● | |
| `tools/gen_textures.py`、`Textures/` | | | ● | ● | ● | ● |
| `Models/skull/`、`Models/src/blender/skull.glb` | | ● | | | | |
| `Models/player_skinned/`、`Models/player_skinned_v1/` | | | | ● | | |
| `Models/warden_skinned/` | | | | | ● | |
| `Models/props/ritual_pylon/`、各模型 manifest/meta | | | ● | ● | ● | ● |
| `Common/d3dUtil.h/.cpp` | | ● | ● | | | |
| `Shaders/BasicLit.hlsl` | | | ● | | | ● |
| `Shaders/Common.hlsl` | | | | | | ● |
| `Shaders/GameFX.hlsl` | | | | | | ● |
| `Shaders/SharedTypes.h` | 不改 | 不改 | 不改 | 不改 | 不改 | 不改 |
| `Demos/.../Pipeline.cpp` | | | ● | | | ●* |
| `Demos/.../PostProcess.cpp` | | | | | ● | ●* |
| `Demos/.../LitShapesApp.h/.cpp` | ● | | ● | | ● | ●* |
| `Demos/.../RenderPools.cpp` | ● | | ● | | ● | ● |
| `Demos/.../VisualSync.cpp` | | | ● | ● | ● | ● |
| `Demos/.../ActorVisuals.cpp` | | | | | ● | ● |
| `Demos/.../SceneBuilder.cpp` | | | ● | | | ● |
| `Demos/.../GameFlow.cpp` | | | | ● | | |
| `Demos/.../Hud.cpp` | ● | | ● | | | |
| `Common/d3dApp.cpp` | | | | | | ●* |
| `build_C8.bat` | | ● | ● | ● | ● | ●* |
| `Models/SOURCES.md` | ● | ● | ● | ● | ● | ● |
| `docs/PERF_LOG.md` | ● | ● | ● | ● | ● | ● |
| `README.md` | | | ● | ● | ● | ● |

> `●` = 计划内修改；`●*` = 仅 SSAO 评估通过后才修改；`不改` = 硬约束。

---

## 15. 下一步

计划已闭环。按 D4 顺序执行，建议从 **S0** 开始（基线、计数、来源登记），完成后提交交付清单（§12.5）并确认，再进入 **S0.5**（项目自有骷髅）与 **S1**（三平面材质管线，可与 S0.5 并行）。每个阶段独立交付、独立验证、独立记录性能；任一阶段未通过验收不进入下一阶段。
