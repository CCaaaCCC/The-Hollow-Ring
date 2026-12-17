# AGENTS.md
> AI 编程助手与人类开发者的共同开发规范，由 pi-init 生成，请结合实际修订。

## 1. 项目概述

The Hollow Ring 是一个 Windows x64 DirectX 12 动作生存游戏原型。当前可执行游戏位于 `Demos/C8_LitShapes/`：`SurvivalGame` 实现独立于图形 API 的固定步长模拟，`LitShapesApp` 负责窗口、D3D12 渲染、ImGui、输入和音效。

核心技术栈：C++17、Win32、Direct3D 12 / Agility SDK、HLSL（运行时由 DXC 编译）、DirectXTK12、Dear ImGui、XAudio2；构建使用 Visual Studio / MSBuild。当前美术资源由 Python 工具 `tools/gothic_assets.py`（numpy，无需 Blender）与 `tools/gen_textures.py` 生成；旧 Blender 管线（`tools/blender_assets.py` + `tools/glb_to_model.py`）仅用于维护旧回退资产。仓库当前没有 CI、独立 lint/format 流程或外部测试框架；无头回归由游戏可执行文件自身提供。

## 2. 快速命令

以下命令均从仓库根目录执行，除非代码块中明确先切换到 `bin`。

### 依赖还原

首次克隆或缺少 Agility SDK 包时，还原项目 NuGet 依赖：

```bat
nuget restore Demos\C8_LitShapes\LitShapes.sln
```

项目配置要求 Visual Studio 2026 / `v145` 和 Windows SDK；运行游戏的 GPU 需要支持 `D3D_FEATURE_LEVEL_12_2`。当前没有 WARP 回退。DirectXTK12、Dear ImGui、DXC 源码/二进制位于 `External/`，不要重复安装或随意替换。

若本机使用 Visual Studio 2022，可按需切换工具集：

```powershell
powershell -ExecutionPolicy Bypass -File fix_toolset.ps1 -Toolset v143
```

⚠️ 该脚本会改写 `Demos/**/*.vcxproj` 中的工具集，并复制 DXC DLL 到 `bin/`；运行前确认这是本机需要的变更，并检查 `git diff`。

### 构建

```bat
build_C8.bat
```

该脚本构建 `Debug|x64`，并把 Shader、模型（含 V2/蒙皮/回退目录）、贴图（`Textures/`）、DXC 与 Agility SDK 运行时文件放到 `bin/`。脚本中的 Visual Studio 安装路径默认为 `C:\Program Files\Microsoft Visual Studio\18\Community`；本机安装位置不同，需调整 `build_C8.bat` 的 `VS` 变量。

Release 没有独立批处理；可在 Visual Studio 中选择 `Release|x64`，或从仓库根目录调用项目已使用的 MSBuild：

```bat
set "VS=C:\Program Files\Microsoft Visual Studio\18\Community"
"%VS%\MSBuild\Current\Bin\MSBuild.exe" Demos\C8_LitShapes\LitShapes.sln -p:Configuration=Release -p:Platform=x64 -m
```

直接调用 MSBuild 时，留意它可能不会像 `build_C8.bat` 一样复制全部运行资源。

### 启动

资源路径相对于当前工作目录，必须从 `bin/` 启动：

```bat
cd bin
LitShapes_debug64.exe
```

### 测试

运行完整无头回归矩阵（3 个难度 × 3 个种子）：

```bat
tools\run_selftest.bat
```

运行单组参数：

```bat
cd bin
LitShapes_debug64.exe --selftest --seed=20261209 --seconds=180 --preset=1
```

`preset`：`0` Relaxed、`1` Standard、`2` Nightmare。自测不创建窗口或 D3D12 设备；结果写入 `bin/selftest_result.txt`，退出码 `0` 表示通过。回归包含确定性、格挡/弹反、输入锁存、精英敌人、商店/Boss 阶段（含 Boss 插值快照与 BossIntro 清空玩家弹体）、近战/共鸣/法阵/商店符印/守卫原型（G1–G4）与阈值检查。

### Lint 与格式化

当前仓库没有配置 clang-format、clang-tidy 或其他 lint/格式化工具，也没有对应脚本。不要自行引入全仓格式化改动；遵循第 4 节的现有代码风格。

## 3. 目录结构说明

| 路径 | 职责与入口 |
|---|---|
| `Common/` | D3D12 应用框架、窗口/设备管理、描述符、几何生成、模型解析、计时、上传缓冲等公共基础设施。`d3dApp.h/.cpp` 是应用框架入口。 |
| `Demos/C8_LitShapes/` | 当前游戏项目。`LitShapes.sln` / `LitShapes.vcxproj` 是构建入口；`LitShapesApp.cpp` 中的 `WinMain` 创建并运行应用，`LitShapesApp.h` 声明主类。 |
| `Demos/C8_LitShapes/SurvivalGame.h/.cpp` | CPU-only 游戏状态与模拟：固定 1/120 秒步长、战斗、敌人、碰撞、仪式柱、商店、Boss 和无头测试接口。不要在这里引入 D3D12、ImGui 或音频依赖。 |
| `Demos/C8_LitShapes/SurvivalGameTests.cpp/.h` | CPU-only 无头回归入口与定向用例；不要依赖渲染层或创建 D3D12 设备。 |
| `Demos/C8_LitShapes/AppInternal.h` | 拆分后的渲染层内部辅助函数和常量。 |
| `Demos/C8_LitShapes/Pipeline.cpp`、`PostProcess.cpp` | D3D12 根签名、Shader/PSO、帧资源、HDR、Bloom、阴影与 GPU 计时。 |
| `Demos/C8_LitShapes/SceneBuilder.cpp`、`RenderPools.cpp` | 材质、场景/碰撞体和固定渲染池的构建。 |
| `Demos/C8_LitShapes/VisualSync.cpp`、`ActorVisuals.cpp` | 输入、相机、常量缓冲更新，以及玩家/敌人/投射物/特效的可视同步。 |
| `Demos/C8_LitShapes/Hud.cpp`、`GameFlow.cpp` | ImGui/HUD/商店/调试面板，以及开局、暂停、热键、事件、设置和成绩存取。 |
| `Demos/C8_LitShapes/FrameResource.h/.cpp`、`ProceduralAudio.h/.cpp` | 每帧 GPU 资源管理；XAudio2 程序化音效。 |
| `Shaders/` | HLSL、`SharedTypes.h` 以及光照/特效/后处理 Shader。Shader 在运行时由 DXC 编译。 |
| `Models/` | 文本模型与生成资产：新管线 V2 目录（`skull/`、`player_skinned_v2/`、`warden_skinned/`、`zombie_v2/`、`lich_v2/`、`boss_v2/`、`props/*_v2/`）运行时优先，旧目录作为回退；来源与许可登记见 `Models/SOURCES.md`；构建同步到 `bin/Models/`。 |
| `Textures/` | 程序化调制贴图源目录（`tools/gen_textures.py` 产物，`*_detail.png`）；运行时由 `build_C8.bat` 同步到 `bin/Textures/`，`BasicLit.hlsl` 三平面采样使用（缺失时自动回退无贴图）。 |
| `External/` | DirectXTK12、Dear ImGui 和 DXC 第三方依赖。 |
| `tools/` | `run_selftest.bat` 无头回归脚本；`gothic_assets.py`（+ `gothic_core.py` / `gothic_models.py`）新资产管线；`gen_textures.py` 调制贴图；`model_stats.py` 只读校验；`gothic_preview.py` 软件光栅预览；`blender_assets.py` / `glb_to_model.py` 旧 Blender 管线。 |
| `bin/` | 本地运行目录：可执行文件、Shader/模型副本、DLL、设置和成绩文件；属于忽略的构建/运行产物。 |
| `.trae/documents/` | 历史设计/需求资料（部分结论已被后续实现取代），不是当前开发规范。 |
| `docs/` | 当前记录：`PERF_LOG.md`（性能/画面与回退记录）、`SSAO_EVALUATION.md`（SSAO 评估，结论 no-go）。 |
| `docs/archive/` | 历史审查、计划与评审记录：`PROJECT_AUDIT_2026-12-10.md`、`REVIEW_REPORT_2026-11-20.md`、`NEXT_STEPS_PLAN_v6_2026-12-10.md`、`GAMEPLAY_DESIGN_REVIEW_2026-12-16.md`、`GAMEPLAY_OPTIMIZATION_PLAN_2026-12-16.md`、`VISUAL_OVERHAUL_PLAN_2026-12-17.md`；仅用于追溯，不作为当前实现依据。 |
| `README.md` | 面向玩家与开发者的玩法、操作、构建、架构与调参说明；与 `AGENTS.md` 同为当前权威文档。 |

`CODEBUDDY.md` 曾包含与本文件相同用途的开发指导，内容已迁移到 `AGENTS.md` 并删除旧文件。`README.md` 是玩家和项目使用说明，不与本文件重复，不应删除。

### 文档优先级与阅读顺序

1. **代码本身**是最终事实来源；文档与代码冲突时先核对源码，再修正文档。
2. `README.md`：玩法规则、操作、构建、运行架构、调参和测试说明。
3. `AGENTS.md`（本文件）：AI/开发规范、禁止规则、验证流程与目录职责。
4. `Models/SOURCES.md`（资产来源/许可与回退说明）、`docs/PERF_LOG.md`、`docs/SSAO_EVALUATION.md`：当前资产、性能画面与 SSAO 评估记录。
5. `docs/archive/` 与 `.trae/documents/`：历史审查、计划和设计记录，只用于追溯决策；其中过时数值、旧流程或“待办”不代表当前状态。

## 4. 代码风格与规范

- **C++ 标准**：项目 `.vcxproj` 指定 C++17。遵循相邻代码的缩进、括号和命名方式；主游戏代码通常使用 4 空格缩进、PascalCase 类型/成员函数、`m` 前缀私有成员（如 `mAccumulator`），常量使用 PascalCase（如 `FixedDt`、`BossMaxHealth`）。
- **文件组织**：保持 `LitShapesApp` 的现有分文件职责；新增成员函数放入职责匹配的 `.cpp`，必要时将共用内部 helper 放入 `AppInternal.h`。避免把已拆分的所有功能重新塞回 `LitShapesApp.cpp`。
- **逻辑分层**：游戏规则写在 `SurvivalGame`，渲染/输入/音频在 `LitShapesApp`。游戏模拟使用固定时间步和种子随机数；保持同种子、同输入可复现。边沿触发输入通过 `Advance()` 锁存，确保无模拟步的渲染帧不会吞掉按键/点击。
- **D3D12 资源与错误处理**：COM 对象使用 `ComPtr`；HRESULT 使用 `ThrowIfFailed`；遵循现有 fence、命令队列和资源生命周期管理。`WaitForFenceValue()` 对 GPU fence 等待设 30 秒上限，设备丢失/挂起时应明确报错，不能恢复为无限等待。`gNumFrameResources` 在 `LitShapesApp.cpp` 只定义一次。每帧对象常量从 `GraphicsMemory` 分配，须保证资源存活至 `Draw()` 提交/`Commit()`；不要绕过现有帧资源 fence 生命周期。运行时资源使用相对 `bin/` 的路径。
- **应用初始化与 ImGui**：保持 `D3DApp::Initialize()`、上传批次、根签名/描述符堆、ImGui、Shader/场景/帧资源/PSO 的现有初始化顺序，并等待上传批次完成后使用资源。覆盖 `UpdateImgui()` 时先调用 `D3DApp::UpdateImgui(gt)`。直接索引 `ResourceDescriptorHeap` / `SamplerDescriptorHeap` 依赖根签名的两个 `*_HEAP_DIRECTLY_INDEXED` 标志，不可随意移除。
- **C++/HLSL 布局**：`Shaders/SharedTypes.h` 是共享结构布局来源。改动 cbuffer/结构字段时，必须同步检查 C++ 与 HLSL、根签名参数/寄存器映射和上传对齐；不允许只改其中一端。根签名枚举与创建顺序保持一致。
- **矩阵约定**：项目按现有的行主序 CPU 数据与 HLSL `mul(vector, matrix)` 约定上传；检查每条新增路径是否恰好转置一次，不要重复转置或遗漏。
- **Shader**：修改 `Shaders/` 源文件，不直接把 `bin/Shaders/` 副本当作源码。新 Shader 需由 `build_C8.bat` 同步，或添加到 `LitShapes.vcxproj` 的 `CopyFileToFolders` 项。
- **贴图与材质元数据**：`Textures/` 为源目录，由 `build_C8.bat` 同步到 `bin/Textures/`；bindless 索引 0 保留给“无贴图”哨兵，不能分配给其他资源；manifest 可选列 `surface=` / `emissive=` / `tex=` 的解析与用法见第 7 节。
- **渲染池**：场景通常在初始化阶段建立固定 `RenderItem` 池，运行时更新可见性和矩阵；遵循现有模式，避免在每帧反复创建 GPU/渲染资源。
- **文档**：用户可见玩法、按键、依赖和构建操作更新 `README.md`；开发约定、测试流程、目录职责与文档索引更新本文件；性能/画面与回退记录更新 `docs/PERF_LOG.md`；资产来源/许可与回退说明更新 `Models/SOURCES.md`；已完成的历史计划/评审不得继续作为当前规范，移入 `docs/archive/` 并在顶部维护状态横幅；`docs/archive/` 与 `.trae/documents/` 为历史资料，不随功能改动重写。

## 5. 禁止规则（NEVER Rules）

- 🚫 禁止手动修改构建/运行产物：`bin/`、`Demos/**/x64/`、`Demos/**/Debug/`、`Demos/**/Release/`、`.vs/`、`HLSL PDB/`、生成的 `.obj/.pdb/.exe/.dll` 等。需要改行为时改源码，再通过构建/复制步骤生成。
- 🚫 禁止把 NuGet 还原产物 `Demos/C8_LitShapes/packages/` 纳入版本库。仓库没有单独的锁文件；不得为无关改动修改 `packages.config` 或其他依赖清单，只有依赖确实新增/升级时才更新并还原。
- 🚫 未经明确授权，不要修改 `External/` 中的第三方代码、许可证或上游资料；确需补丁时保持范围最小并注明来源。
- 🚫 禁止在源码、Shader、脚本、提交或文档中硬编码 API Key、密码、访问令牌等敏感信息。
- 🚫 禁止跳过构建和相关回归测试后宣称修改已验证。只做文档修改时可说明未运行构建；渲染/输入改动还应尽量做图形窗口验收。
- 🚫 禁止只改 C++ 或只改 HLSL 的共享布局、根签名/绑定映射；任何一侧的更改都要检查另一侧。
- 🚫 禁止从仓库根目录直接运行游戏来“修复”资源路径。必须从 `bin/` 启动；不要用绝对路径掩盖相对路径约定错误。
- 🚫 禁止在未搜索调用点、构建引用和文档来源前删除旧模型、公共 API、第三方源码或历史设计文档。审计报告中的“候选清理项”不代表已批准删除。
- 🚫 禁止随意改写 `fix_toolset.ps1` 修改的项目工具集结果；运行后检查 `git diff`，避免把个人 VS 环境变更混入功能改动。
- 🚫 禁止覆盖或丢弃开始任务前已有的未提交工作区改动；修改前先查看 `git status --short`，只改本任务需要的文件。

## 6. Git 工作流

仓库未定义强制分支命名、提交格式或 PR 模板。建议按任务使用短期分支，例如 `fix/input-latch`、`feat/boss-visuals`、`docs/agents-guide`；提交信息推荐 Conventional Commits，如 `fix(input): latch edge-triggered actions` 或 `docs: replace CODEBUDDY guide with AGENTS`。

- 开始工作先执行 `git status --short`，识别并保留已有改动；不要对用户已有改动执行 reset、checkout、清理或批量格式化。
- 保持提交聚焦，功能代码、生成模型与文档更新尽量分开；提交前检查 `git diff --check`、构建和相关测试。
- PR/交付说明应列出行为变化、验证命令与结果；视觉变化附截图或录屏，说明截图是否来自实机运行。
- 不要提交 `bin/` 运行副本、个人 `settings.txt`/`best_score.txt`、`.screenshots/` 本地截图或 NuGet 还原目录；模型和 Shader 应提交到相应源目录。

## 7. 常见任务指南

### 添加依赖

优先复用 `External/`、Windows SDK 和现有 NuGet 依赖，避免无必要的新依赖。新增/升级 Agility SDK 时同步检查 `Demos/C8_LitShapes/packages.config`、`.vcxproj` 中的 props/targets 与 `build_C8.bat` 中的运行时 DLL 路径；执行 NuGet 还原、构建和运行时检查。不要提交还原后的 `packages/` 目录。

### 添加或修改测试

无头测试的对外入口是 `Demos/C8_LitShapes/SurvivalGameTests.h/.cpp` 的 `RunSurvivalGameSelfTest()`，内部实现为 `RunSelfTest()`；它只依赖 CPU 模拟与 Win32 控制台输出，不创建窗口或 D3D12 设备。定向用例按职责添加为 `Run...Test()`，将断言加入自测退出条件和结果输出，并同步更新 `tools/run_selftest.bat` 的输出检查及 `README.md` 的测试表。可先运行单个参数组合：

```bat
cd bin
LitShapes_debug64.exe --selftest --seed=424242 --seconds=180 --preset=1
```

回归通过后再运行 `tools\run_selftest.bat` 的 9 组完整矩阵。涉及画面、Bloom、模型、鼠标/键盘交互的无头测试不足以证明视觉/输入体验正确，需从 `bin/` 启动窗口人工验收。

### 调试游戏或 D3D12

1. 运行 `build_C8.bat`，从 `bin/` 启动 `LitShapes_debug64.exe`。
2. 游戏中按 `F1` 查看运行状态、调参、渲染设置、GPU 时间与上一帧场景统计（Draws/Visible/Triangles/Textures）；Debug 构建会启用 D3D12 调试层。
3. 缺 Shader/模型/贴图时先检查当前工作目录是否为 `bin/`，再检查 `bin/Shaders/`、`bin/Models/`、`bin/Textures/`、`bin/D3D12/` 与 DXC DLL。
4. Shader 在启动时编译；编译或绑定错误应同时核对 HLSL 源文件、根签名、共享结构和运行时复制结果。
5. 手工截图可存到被忽略的 `.screenshots/`；提交视觉证据时将图片作为 PR 附件，不要把本机截图目录加入版本控制。

### 修改模型资源

模型源资产/生成脚本位于 `tools/` 与 `Models/`。**首选新管线**：`python tools/gothic_assets.py --asset <name|all>`
（numpy 直出文本模型 / manifest / rig，不依赖 Blender；`--list` 可查看资产名与输出目录，如 `warden` →
`Models/warden_skinned`、`knight` → `Models/player_skinned_v2`、`ritual_pylon` → `Models/props/ritual_pylon_v2`），随后用 `python tools/model_stats.py <dir>`
做只读校验、用 `python tools/gothic_preview.py <dir> --cull` 预览（`--cull` 与游戏主通道
`D3D12_CULL_MODE_BACK` 一致，可直接暴露绕序问题）。旧管线（`blender_assets.py` → `glb_to_model.py`）
仅用于维护旧回退资产；需要 Blender 时可使用 README 中的旧流程。贴图由 `python tools/gen_textures.py` 生成到 `Textures/`。

生成的文本模型属于项目运行时源资产，放在 `Models/<asset>/`，随后构建同步到 `bin/Models/`。
同步检查 manifest、顶点/三角形计数、发光材质组和模型回退路径；不要仅手改 `bin/Models/`。

约定与陷阱：

- 新增/升级资产使用**新目录或新文件**，不原地覆盖旧资产（回退靠"缺失即回退"）；
- manifest 可选列 `surface=` / `emissive=` / `tex=` 由新管线写出，运行时由 `Common/d3dUtil.cpp` 解析（`surface` 缺省回退旧启发式；`emissive` → BasicLit 自发光；`tex` 对应 `Textures/<name>.png`）；旧 5 列 manifest 继续兼容；
- 三角形绕序必须是**右手系外向**（与 `Common/MeshGen.cpp`、`Models/skull.txt` 一致）；
  现有旧 Blender 管线资产文件仍带镜像绕序（仅作为回退路径，回退时内外翻转）；`tools/glb_to_model.py::apply_bake` 已补上 X 镜像时的三角形绕序翻转，后续重新生成旧资产会自动修正；
- 角色面朝 +Z，骷髅面朝 -Z；运行时硬编码的 FX 眼睛/光球偏移不可随意改动模型锚点；
- 新增贴图或模型目录后必须同步 `build_C8.bat` 的拷贝清单；新增或变更资产同步登记 `Models/SOURCES.md`。

### 修改玩法或操作

先定位 `SurvivalGame::Step()`、对应 `Update...()`/`Try...()` 与输入事件，再检查 `LitShapesApp` 的事件处理、HUD 和可视反馈。改动后至少运行相关单测/无头回归；影响平衡、按键或渲染的变化还要实际游玩确认，并同步更新 `README.md` 的规则/按键说明。
