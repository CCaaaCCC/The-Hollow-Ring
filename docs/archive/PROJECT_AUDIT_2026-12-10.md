# The Hollow Ring 项目审查报告（当前工作区）

> 审查日期：2026-12-10  
> 审查基线：当前工作区（包含未提交的 `LitShapesApp` 分文件重构与近期玩法改动）  
> 范围：`Demos/C8_LitShapes/`、被项目编译的 `Common/`、在用 `Shaders/`、相关构建/回归脚本与项目文档。  
> 说明：本轮仅移除了确认无引用的计时成员和 ImGui Demo 编译项，并同步更新本报告及当时的开发指南（原 `CODEBUDDY.md`，现已由 `AGENTS.md` 取代）中的构建说明；没有删除第三方源码、历史文档或旧模型资产，也没有覆盖已有的工作区改动。  
>
> 修订：本版根据代码复核修正了 BOSS-04 的可见性描述，补充 BOSS-03/GAME-02 的实现细节与风险，并将“修复优先级建议”展开为可执行的分阶段顺序。
>
> **历史文档（已归档，2026-12-16；原根目录 `PROJECT_AUDIT.md`）**：本文记录 2026-12-10 的审查基线与当时问题清单，其中多项问题已在后续代码中处理；当前实现与规范请以 [README.md](../../README.md) 和 [AGENTS.md](../../AGENTS.md) 为准。

## 后续处理状态（2026-12-16 代码复核）

以下结论基于当前源码静态核对，未在本次文档整理中重新构建或实机验证：

- **已处理**：BOSS-01（`Step()` 快照 Boss `PrevX/PrevZ`）、BOSS-02（模拟与渲染共用 `BossRiseTime`）、BOSS-03（Blender 模型仅保留眼窝，眼部亮点由 C++ 独立发光球绘制）、BOSS-04（`Boss` 默认值统一为 `BossMaxHealth`）、BOSS-05（登场粒子与闪光/震动参数已下调）、GAME-02（`SanitizeTuning()` / `ClampTuning()` 并在 F1 面板调用）、GAME-03（`BeginBossIntro()` 清空玩家弹体与碎片，`SpawnBoss()` 再次清空弹体）、QA-01 的无头部分（`M6M7TEST` 含 `interp` / `clear` 子断言）。
- **仍需保留关注**：GAME-01（难度与“绕圈跑”平衡风险，当前按设计保留）；死代码/文档清理候选（`BasicColor.hlsl`、旧 `.m3d` 资产、`LoadM3d`/`LoadSimpleModelGeometry` 等）尚未删除。
- **仍需人工确认**：DOC-01 中 Boss 战实机截图证据、BOSS-03/BOSS-05 的最终视觉观感，无法仅凭代码复核确认。

## 总结

- **构建通过**：`Debug|x64` MSBuild 成功。
- **无头回归通过**：`tools/run_selftest.bat` 的 3 档 × 3 种子全部通过（9/9）；`DETERMINISM`、`BLOCKTEST`、`M5TEST`、`M6M7TEST`、`THRESHOLDS` 均为 PASS。
- **首要问题是 Boss 渲染插值状态不完整**：Boss 的上一帧坐标没有在模拟步开始时更新，但渲染仍按上一帧/当前帧插值。60 Hz 下 `alpha` 通常接近 0，Boss 可能被画在原点附近而不是真实位置；高刷新率下则会从原点向当前位置扫动。模型与小地图标记会明显不一致，严重度高于普通“拖后/虚影”。
- 本轮**没有重新启动图形窗口进行实机战斗/录屏**。无头测试不覆盖画面、Bloom、Boss 模型位置或特效可读性，因此不能把回归通过等同于 Boss 视觉问题已解决。

## 发现的问题

### BOSS-01｜高｜Boss 的渲染插值使用了陈旧的上一帧坐标

**位置**：`Demos/C8_LitShapes/SurvivalGame.cpp` 的 `Step()`（约 624 行）、`SpawnBoss()`（约 1915 行）、`GetBossRender()`（约 4216 行）；渲染使用见 `Demos/C8_LitShapes/ActorVisuals.cpp` 的 `UpdateBossVisuals()`。

`Step()` 开始时会保存玩家、骷髅、僵尸、墓卫和巫妖的 `PrevX/PrevZ`，却没有保存 Boss 的位置。`SpawnBoss()` 只在出生时把 `PrevX/PrevZ` 设为 0；而 `GetBossRender()` 每帧仍计算 `Prev + (Current - Prev) * alpha`。Boss 离开中心移动后，渲染位置便不再是固定步长模拟中的上一位置与当前位置之间，而是错误地从原点向当前坐标插值。

实际表现比“轻微拖后”更严重：在 60 Hz 下 `mAccumulator` 常在整步后接近 0，Boss 会被画在 `Prev`（原点）附近；在 120/144 Hz 或更高帧率下，模型则会每个模拟步从原点向当前位置扫动一次。HUD 小地图使用未插值的 `boss.X/Z`（`Hud.cpp` 约 214–219 行），因此模型与小地图标记会明显错位。这是当前最优先的渲染缺陷。

**修复建议**：在 `Step()` 的位置快照区，对活动中的 Boss 同样执行：

```cpp
if (mBoss.Active)
{
    mBoss.PrevX = mBoss.X;
    mBoss.PrevZ = mBoss.Z;
}
```

保留 `SpawnBoss()` 对初始位置的初始化。`SpawnBoss()` 在本步快照之后调用，因此不会覆盖出生初始化。不要在渲染同步函数里更新 `PrevX/PrevZ`，它们应对应固定模拟步。

**实现注意**：Boss 的 `PrevX/PrevZ` 只被 `GetBossRender()` 使用；修复后应同时检查攻击预警线（`mBossTelegraph`）和小地图，因为前者使用插值坐标、后者使用原始坐标。

**验收建议**：新增 Boss 移动插值回归用例。可在无头模式下用 `GetBoss()` 取得原始 `Prev/Current`，用 `Advance(dt)`（`dt < FixedDt`）控制 `alpha`，断言 `GetBossRender()` 的 X/Z 落在本固定步的 `[Prev, Current]` 区间内；再分别在 60 Hz、144 Hz 下让 Boss 连续移动，核对模型与小地图位置一致。实机中沿用同一镜头拍摄 Boss 移动前后画面。

### BOSS-02｜中｜Boss 尚未完全升起就开始移动

**位置**：`SurvivalGame.cpp` 的 `UpdateBoss()`（约 2064 行）；`ActorVisuals.cpp` 的 `UpdateBossVisuals()`（约 618 行）。

模拟只在 `SpawnTimer < 0.9s` 时等待；渲染升起动画却按 `SpawnTimer / 1.2s` 计算。到 0.9 秒时，视觉偏移仍约为 **-0.53 米**（`-3.4 × (1 - smoothstep(0.75))`），Boss 仍有部分处于地面以下，但模拟已经开始移动/转向。这个时间窗会让模型像从地里滑出或突然错位。

**修复建议**：把升起时长提取为同一个常量（例如 `BossRiseTime = 0.9f`），模拟完全升起前不移动、不执行技能；或者把视觉动画改为与现有 0.9 秒等待时长一致。推荐先改视觉效果（`spawnT / 1.2f` → 与模拟门限一致），改动最小；若选择延长模拟等待，则需同步 `SpawnTimer` 门限和视觉常量。两处不要分别保留 `0.9` 和 `1.2` 两个隐含时长。

**补充**：`Boss.AttackTimer` 初始为 1.6 秒，技能本来就在升起后才会触发；本条主要影响移动/转向的视觉同步，不涉及技能提前释放。

### BOSS-03｜中｜模型路径重复绘制发光眼部

**位置**：`tools/blender_assets.py` 的 `build_boss()`（约 975/978/1006 行）；`RenderPools.cpp` 的 `BuildBoss()`（约 301–356 行）；`ActorVisuals.cpp` 的 `UpdateBossVisuals()`（约 641–652 行）。

Boss 模型的 `core` 色组确实包含胸腔核心、胸口小核心和两颗眼盒；`BuildBoss()` 在加载模型后又无条件创建两颗更大的独立发光眼球，`UpdateBossVisuals()` 总是将它们显示出来。两组眼部位置不同：模型眼盒约在 `y=4.00`、`x=±0.15`，额外眼球约在 `y=3.82`、`x=±0.24`，且都使用高亮材质。几何重复成立，但是否形成明显“双重眼睛”需要近景截图确认；默认 Bloom 会放大高亮区域。该项主要影响模型路径，原始模型缺失时的程序化回退仍需要独立眼睛。

**修复建议**：先截 Boss 近景（Bloom 开/关各一张）确认重叠程度，再二选一：

1. 使用模型内建眼部时隐藏额外眼球；
2. 从 Blender 的 `core` 色组移除眼盒、只保留额外眼球，并重新导出 `Models/boss/*.txt`。

不要直接假设内建眼睛更合适：模型内建眼盒只有约 `0.07×0.06×0.03`，额外眼球更大、更显眼；隐藏额外眼球可能让 Boss 看起来没有眼睛。

**实现风险**：若只是把额外眼球的 `Visible` 设为 `false`，对象仍存在，不会崩溃；但若选择“模型路径不创建、仅在回退路径创建”，不能只把创建代码移进 `else` 分支；`UpdateBossVisuals()` 目前无条件解引用 `mBossActor.Eyes[e]`，必须加空指针/标志判断（例如 `mBossHasSeparateEyes`），否则模型路径会崩溃。

### BOSS-04｜低｜Boss 默认 HP/注释与 BossMaxHealth 不一致（玩家不可见）

**位置**：`SurvivalGame.h` 的 `Boss` 默认值和注释（约 305–319 行）；`BossMaxHealth`（约 553 行）；`Hud.cpp` 的 Boss 血条条件（约 108–128 行）。

`Boss` 结构体默认 `Health/MaxHealth = 30`，结构体注释也写着“30 HP”；实际出生时 `SpawnBoss()` 会将两者设为 `BossMaxHealth = 24`。这是真实的代码/文档不一致，但**不会造成玩家可见的 30→24 跳变**：`Hud.cpp` 只用 `ImGui::ProgressBar(ratio, ..., "")` 绘制血条，没有数字 overlay；BossIntro 阶段默认对象是 30/30（ratio 1.0），出生后是 24/24（ratio 仍为 1.0），画面相同。

**修复建议**：让默认值、注释和 `BossMaxHealth` 使用同一个来源。实现时把常量放到 `Boss` 结构体之前，或用命名空间常量，避免重复字面量。若希望登场阶段不显示满血条，可以额外把血条条件收紧为 `Boss.Active`；这是可选的 UX 调整，不是修复本不一致的必要条件。

### BOSS-05｜中（需实机确认）｜登场特效可能压过 Boss 轮廓

**位置**：`GameFlow.cpp` 的 `BossIntro` / `BossSpawned` 事件处理（约 696–708 行）；`Hud.cpp` 的全屏闪光；`PostProcess.cpp` 的 Bloom 设置。

Boss 登场时产生 40 个粒子，同时触发 0.5 秒全屏红色闪光、1 秒强度 0.70 的镜头震动；`BossIntro` 另有一轮紫色闪光/震动。默认 Bloom 开启，核心与眼睛属于高亮材质。这些效果可能令 Boss 第一次出现时过亮、抖动或轮廓难辨，是“看不清”的潜在放大因素，但需实际画面验证。

**修复建议**：先按 BOSS-01/03 修正位置和重复高亮；再将 Boss 登场粒子数量、闪光持续时间/透明度及镜头震动作为独立参数调低，并做 Bloom 开/关对照。不要把它描述成已确认的“时间残影”：当前合成链没有 TAA、历史帧缓存或运动模糊；Bloom 是当前帧的空间扩散，能造成光晕，但不会累积上一帧画面。

### GAME-01｜中｜持续移动可能仍能轻易规避骷髅火球（平衡风险，尚未实机确认）

**位置**：`SurvivalGame.cpp` 的 `DifficultyAt()`（约 759–850 行）与 `TryStartAttack()`（约 2693–2696 行）；相关说明见 `REVIEW_REPORT.md` 的历史 P1/P2 与 `NEXT_STEPS_PLAN.md` 的 D12。

攻击开始时一次性锁定玩家位置，并只按 0.25–0.55 秒（随难度变化）的提前量预测；之后要经过约 0.68–0.95 秒蓄力，再加上 8–15 米距离的火球飞行时间。火球是直线飞行、没有范围伤害或追踪。对于持续移动的玩家，预测时间可能明显短于实际命中延迟，存在“绕圈跑即可让大多数火球落空”的风险。该风险在旧审查中已提出，项目计划也明确选择暂不改现有难度曲线；本轮未将它当作实机确认的缺陷。

另一个仍待试玩确认的节奏风险是阶段跳变：45 秒档从 4→5 只骷髅、1→2 同时蓄力、1→2 僵尸；75 秒档再到 6 只骷髅、3 只僵尸。这里的 45/75 秒是 `tierTime`，会受预设 `timeScale` 影响（Relaxed ×1.35，Nightmare ×0.80）；例如 45 秒档在 Relaxed 约 60.75 秒、Nightmare 约 36 秒，75 秒档分别约 101.25 秒和 60 秒。描述时应注明。这个问题也在旧审查的 P2 中提出，`NEXT_STEPS_PLAN.md` 的 D12 选择暂不改原曲线。

**修复建议**：先用固定输入记录命中率（站立、直线跑、绕圈、冲刺），再调整提前量/散布/弹道或加入小范围落点压力。对阶段节奏则补充 45–75 秒过渡档或分段渐进加压。每次调整保持可闪避，并跑三档回归；不要仅凭无头 Bot 通关率判定玩家难度。现有 `RunHeadless(autoPlay=true)` 的 Bot 不能替代这组固定输入，建议单独加一个脚本化输入/命中率统计入口；这是中等工作量，不应阻塞 Boss 视觉修复。

### GAME-02｜低｜F1 调参允许设置互相矛盾的上下限

**位置**：`Hud.cpp` 的 `Gameplay Tuning`（约 564–573 行）；对应判断在 `SurvivalGame.cpp` 的 `UpdateAttacks()` / `IsAttackAngleValid()`；`SurvivalGame.h` 的 `MutableTuning()` / `SetTuning()`（约 604–605 行）。

攻击距离下限和上限、方位角下限和上限分别由独立滑块控制。例如 `AttackBandMin > AttackBandMax` 会使所有距离都被过滤；`AttackBearingMinDegrees > AttackBearingMaxDegrees` 会让并发攻击角度约束拒绝全部候选。默认值正常，问题仅在用户通过 F1 调参或调用公开 `SetTuning()` 时触发。

`SpawnPlayerClearance` 与 `SpawnHardFloor` 不是一对 min/max：`SpawnHardFloor` 是最终强制下限，调低它会放宽安全底线，属于调参策略而不是逻辑矛盾。建议把它从“上下限矛盾”中拆出来，单独描述为“安全底线可被调低”。

**修复建议**：改为成对控件，或在编辑完成后强制 `Max >= Min + epsilon`；对安全底线采用单向约束/明确警告。**不能只给 `SetTuning()` 加校验**：F1 面板通过 `MutableTuning()` 直接改字段，会绕过 `SetTuning()`。必须同时做以下之一：

- 在 UI 滑块编辑完成后 clamp；或
- 收回 `MutableTuning()` 的可变访问，改为受控 setter；或
- 两者都做。

### GAME-03｜低｜Boss 转场未清空玩家弹体与碎片

**位置**：`SurvivalGame.cpp` 的 `BeginBossIntro()`（约 1875–1905 行）。

转场注释称“清场”，实际清除了敌人、法阵和敌方火球，但没有清空 `mBolts` 与 `mPickups`；BossIntro 期间模拟仍会更新玩家弹体和碎片。玩家发射的旧弹体可能延续到 Boss 出生后命中，旧碎片也可能在登场期间被拾取。这是否为设计意图不明确。

注意窗口：`BossIntroTime = 1.5s`，`BoltLifetime = 1.6s`。转场开始前发射的弹体，只有在最后约 0.1 秒内发射的才能存活到 Boss 出生；但玩家在 1.5 秒转场期间仍可继续朝中心射击，这些弹体年龄都小于 1.5 秒，能存活到 Boss 出生，因此“预射中心”仍可造成免费伤害。`UpdateBolts()` 确实包含 Boss 碰撞分支。

**修复建议**：若目标是公平、干净的 Boss 开场，在 `BeginBossIntro()` 明确清理仍存活的玩家弹体，并决定保留/清理碎片；若允许保留玩家优势，则在规则说明中明确，并增加对应回归用例。清理时重置 `Active` 标志而不是只清坐标，渲染池会读取 `Active`。

### DOC-01｜低｜项目文档与当前 Boss 流程不完全一致

- 审查基线中的旧开发指南 `CODEBUDDY.md` 概览曾称“摧毁所有仪式柱即 `RunState::Victory`”；当前流程实际是全柱摧毁 → `BossIntro` → `BossFight`，击败 Boss 才 Victory。该历史问题已随开发指南迁移修正；当前开发规范见 `AGENTS.md`，README 的流程描述正确。
- `SurvivalGame.h` 中 Boss 注释/默认 HP 仍为 30，而实际为 24（玩家不可见，见 BOSS-04）；`Fireball::OwnerKind` 注释只列 0=骷髅、1=巫妖，代码还使用 2=Boss；`GamePhase` 注释仍称 Boss 阶段“保留给 M7”。
- `NEXT_STEPS_PLAN.md` 将 `m7_boss.png` 记为 Boss 战实机验收图；当前本地该图显示启动菜单，未清楚展示 Boss 战血条/阶段，不能证明 Boss 战可读性。

**修复建议**：统一更新概览和注释；用一张明确处于 `BossFight`、可看到血条/阶段且无菜单遮挡的截图替换/补充验收证据。

### QA-01｜中｜现有回归没有覆盖 Boss 的移动渲染与视觉可读性

`M6M7TEST` 能验证商店冻结/恢复、Boss 阶段变化和胜利路径，但 Boss 伤害通过 `DamageTestBoss()` 注入；它不验证 Boss 实际移动、`PrevX/PrevZ` 插值、Boss 模型/眼睛重叠、运行时 Shader 与后处理效果。当前 9/9 无头回归全绿，不能发现本报告中的渲染问题。

**修复建议**：保留无头状态机测试，另加一个 Boss 插值用例和手动图形验收清单：Boss 出生完成、持续移动、阶段切换、Bloom 开/关、Boss 与小地图位置一致。每项保存干净的战斗截图或短录屏。

### CLEANUP-01｜低｜未使用的 GPU 计时成员（已处理）

**位置**：`Demos/C8_LitShapes/LitShapesApp.h`。

`mGpuTimingPending[FrameResourceCount]` 只有声明，没有读写；计时实际由 QueryHeap、Readback 缓冲和 `mGpuFrameMs` 完成。本轮已删除这个成员，没有改变计时逻辑。

## 死代码与废弃文档（瘦身清单）

### 已完成的低风险清理

- **GPU 计时死字段**：已删除 `LitShapesApp::mGpuTimingPending`；它从未参与计时。
- **ImGui Demo 编译项**：已从 `LitShapes.vcxproj` 与 `.vcxproj.filters` 移除 `External/imgui/imgui_demo.cpp`。游戏没有调用 `ImGui::ShowDemoWindow()` / Metrics Demo；只是不再编译该演示 TU，第三方源码仍保留原样。

### 当前 Demo 的闲置代码/资源候选

| 候选 | 当前证据 | 建议 |
|---|---|---|
| `Shaders/BasicColor.hlsl` | 活跃管线没有 `CompileShader` 或 HLSL include 引用它；项目仅把它作为运行资源复制，`build_C8.bat` 还会通配复制全部 `.hlsl` | 若仓库只维护当前 C8 游戏，可从 `.vcxproj` 的 CopyFileToFolders 移除；要真正不进入 `bin`，还需改 `build_C8.bat` 的通配或删除源文件。是否删除源文件取决于是否保留书本示例/后续 Demo 模板 |
| `d3dUtil::CreateRandomTexture()`、`CalcGaussWeights()` | 当前游戏代码没有调用者 | 如果 `Common/` 定位为本游戏专用，可删掉函数及声明；若它仍是可复用书本框架则保留并标注“未被 C8 使用” |
| `d3dUtil::LoadSimpleModelGeometry()` 与 `Common/LoadM3d.*` | 当前游戏走文本模型/蒙皮文本模型加载；没有调用 `LoadSimpleModelGeometry()`。M3D 加载器只被这个未调用的工具入口使用 | 可作为一组裁剪，不能只删 `LoadM3d.*` 而留下悬空 API；若要保留通用 M3D 样例，则整组保留 |
| `Models/car.txt`、`Models/soldier.m3d`、`Models/orbBase.m3d`、`Models/column*.m3d` | 当前源代码未引用，`build_C8.bat` 也不复制这些文件；合计约 6.37 MB（约 6.07 MiB） | 作为旧章节资产候选；确认不再维护其它章节 Demo 后可删除，能直接减少仓库体积 |
| DirectXTK12 大量 `.cpp` | `.vcxproj` 直接编译整套 DirectXTK12，但 C8 只直接使用少数基础设施；其它效果/模型/字体模块很可能只增加编译时间 | 先依据完整链接依赖与 Release/Debug 构建验证缩减 `ClCompile` 清单；不要直接删 `External/` 源文件 |

### 过期/历史文档候选

| 文档 | 现状 | 建议 |
|---|---|---|
| `NEXT_STEPS_PLAN.md`（约 110 KB） | 标题仍叫“下一步计划”，但开头写明 M0–M10 全部完成；全文保留大量旧版规格、阶段状态和历史执行记录，部分段落互相矛盾 | 迁入 `docs/archive/NEXT_STEPS_PLAN_v6.md`，根目录只留一页当前状态/归档链接；若仍要追踪未做事项，仅维护 Q6/Q8/Q9 |
| `REVIEW_REPORT.md`（约 12 KB） | 2026-11-20 的历史审查；含已修复问题、旧行号和当时决策，不是当前问题清单 | 迁入 `docs/archive/REVIEW_REPORT_2026-11-20.md`，并注明当前问题以 `PROJECT_AUDIT.md` 为准 |
| `.trae/documents/*.md`（4 份） | 早期阶段需求/实施方案，已落地到当前代码；文档有旧文件行号、旧数值和过期状态，代码/构建无引用 | 若要保留需求来源，整体归档到 `docs/archive/design-notes/`；若无追溯需求可删除。归档前确认团队不再把 `.trae/documents` 当作工作流输入 |

### 不要误删的“看起来像死代码”

- `Common/Random.*` **仍在用**：`MathHelper::RandF()` 依赖 `Random`，视觉粒子在 `VisualSync.cpp` 使用它。
- `Common/SkinnedData.*` **仍在用**：当前骑士的骨骼/动画路径依赖 `SkinnedData`。
- `Models/player/` 是骨骼模型失败时的静态骑士回退；`Models/src/knight_vaporworks.glb` 在 README 中作为旧模型参考明确保留。
- NuGet 包中的 README、`External/` 的许可证与上游文档属于依赖/许可资料，不应按废弃项目文档删除。

> 本轮没有移动或删除历史文档、旧模型和 M3D 通用加载 API，以保留版本历史与可能的复用价值；上表是已核查的裁剪候选，不代表这些内容已从仓库移除。

## 执行顺序与验收（建议）

> 原则：先修可验证的模拟/渲染缺陷，再做主观视觉调优，最后做平衡实验和仓库清理；每一步单独构建并跑 `tools/run_selftest.bat`，不要把 BOSS-01 和清理项混在同一提交。

### 阶段 0：基线确认（已完成）

- 构建 `Debug|x64`；跑 9/9 回归。当前基线通过，可作为对照。
- 保留一次失败基线：在修复 BOSS-01 前，用插值用例复现 Boss 从原点扫动的错误，便于确认测试有效。

### 阶段 1：BOSS-01 + QA-01（阻塞项，先做）

1. 在 `Step()` 快照区加 Boss 的 `PrevX/PrevZ` 快照（带 `if (mBoss.Active)`）。
2. 在 `RunShopBossTest()` 或新用例中加入插值断言：用 `GetBoss()` 取原始 `Prev/Current`，用 `Advance(dt < FixedDt)` 控制 `alpha`，断言 `GetBossRender()` 的 X/Z 落在 `[Prev, Current]` 内；覆盖 60 Hz 与高刷新率两种 `alpha`。
3. 实机：Boss 持续移动 + 小地图对照；Bloom 开关各截一张。

**验收**：新增用例在修复前失败、修复后通过；Boss 模型不再从原点扫动；模型与小地图位置一致。

**风险**：低；唯一注意点是 `SpawnBoss()` 在快照之后调用，不要覆盖出生初始化。

### 阶段 2：BOSS-02 + BOSS-03（视觉正确性）

1. **BOSS-02**：把 `0.9` 和 `1.2` 统一为一个常量；推荐先把视觉 `/1.2f` 改成与模拟一致的 `0.9f`，改动最小。技能计时不受影响（`AttackTimer` 初始 1.6s）。
2. **BOSS-03**：先截近景（Bloom 开/关）确认双重眼睛；再决定隐藏额外眼球或从 Blender 移除内建眼盒。若只是隐藏，保留对象并设 `Visible = false`；若不创建额外眼球（仅在回退路径创建），给 `UpdateBossVisuals()` 加 `mBossActor.Eyes[e]` 的空指针/标志保护。

**验收**：Boss 在 0.9s 时已完全升起；近景无双重亮点；Bloom 开/关都不刺眼。

**风险**：BOSS-03 若改 Blender 资产，需要重新导出并重新构建；比只改 C++ 多一步。

### 阶段 3：BOSS-04 + DOC-01（低风险清理）

1. **BOSS-04**：统一 `Boss` 默认 HP、注释和 `BossMaxHealth`（建议把常量前置或用命名空间常量）。
2. **DOC-01**：统一 README 与开发指南中的胜利流程描述（开发规范现由 `AGENTS.md` 维护）；更新 `SurvivalGame.h` 的 `OwnerKind`、`GamePhase` 注释；补一张真正的 `BossFight` 截图替换/补充 `m7_boss.png`。

**验收**：文档不再自相矛盾；Boss 血条/阶段截图可读；构建和回归仍通过。

**注意**：BOSS-04 当前不是玩家可见 bug，不要把它排在 BOSS-01 之前。

### 阶段 4：BOSS-05（实机视觉调优）

1. 先关闭 Bloom 做对照，再逐项降低 `BossSpawned` 的粒子数、红闪时长/透明度、镜头震动（当前 40 粒子、0.5s、1.0s/0.70）。
2. 用固定镜头记录 `BossIntro → BossSpawned → BossFight` 三段。

**验收**：闪光结束后 0.5s 内 Boss 轮廓可辨；无整帧过曝；眼睛不双重；Bloom 开/关都不影响可读性。

**风险**：主观项，必须实机；不要用降低全场景曝光来掩盖。

### 阶段 5：GAME-02 + GAME-03（交互/转场规则）

1. **GAME-02**：成对滑块或编辑后 clamp；同时在 UI 路径和 `SetTuning()` 路径校验，不能只改后者。`SpawnHardFloor` 单独做单向约束/警告。
2. **GAME-03**：先定设计意图；若清场，则在 `BeginBossIntro()` 重置 `mBolts`/`mPickups` 的 `Active`；若保留玩家优势，写进规则并加回归。

**验收**：F1 无法再产生 `min > max`；Boss 开场没有“预射中心”的免费伤害（或规则明确允许）。

**风险**：低；GAME-03 是设计决策，不要默认清空。

### 阶段 6：GAME-01（平衡实验，独立排期）

1. 增加脚本化输入/命中率统计（站立、直线跑、绕圈、冲刺）；现有 `autoPlay` Bot 不能替代。
2. 按命中率调整 `AimLead`/散布/弹道或落点压力；每次保持可闪避，并跑三档回归。
3. 阶段节奏按 `tierTime`（注意预设 `timeScale`）评估 45–75 秒过渡。

**验收**：四种输入下的命中率/受伤分布有数据；调整后三档通关率不崩；不凭 Bot 通关率判定玩家难度。

**风险**：中等工作量，且没有现成固定输入工具；不要阻塞阶段 1–4。

### 阶段 7：死代码与文档清理（单独提交）

1. 先做无引用确认（`BasicColor.hlsl`、`CreateRandomTexture`、`CalcGaussWeights`、`LoadSimpleModelGeometry`+`LoadM3d`、旧模型）。
2. `BasicColor.hlsl` 若只从 `.vcxproj` 移除，`build_C8.bat` 仍会复制；要同时改通配或删源文件。
3. 文档归档后更新 README/CODEBUDDY 的链接；`m7_boss.png` 的替换放在阶段 3。
4. DirectXTK12 缩减必须做 Debug/Release 链接验证，不要直接删 `External/` 源文件。

**验收**：构建通过、回归 9/9、`bin` 不再包含废弃资源；文档链接有效。

**风险**：低到中；与游戏逻辑解耦，适合单独 PR。

### 建议的提交切分

- 提交 1：BOSS-01 + QA-01 回归。
- 提交 2：BOSS-02 + BOSS-03（含截图/资产变更说明）。
- 提交 3：BOSS-04 + DOC-01。
- 提交 4：BOSS-05 调参 + 实机截图。
- 提交 5：GAME-02 + GAME-03。
- 提交 6：GAME-01 实验（可独立分支）。
- 提交 7：死代码/文档清理。

## 本轮验证记录与限制

- 构建命令：`MSBuild Demos\C8_LitShapes\LitShapes.sln -p:Configuration=Debug -p:Platform=x64 -m -v:m -nologo` —— **通过**。
- 回归命令：`tools/run_selftest.bat` —— **9/9 通过**；每例的五类断言均 PASS。
- 未进行本轮交互式 Boss 战、运行时画面录制、不同 Bloom 设置对照，也未验证 1080p 性能；因此 BOSS-05、GAME-01 属于需要实机确认的视觉/平衡风险。BOSS-01/02 可由代码路径和数值直接确认；BOSS-03 的几何重复已确认，但双重眼睛的视觉影响仍需近景截图；BOSS-04 已确认为代码/注释不一致，但玩家不可见（见该条修正）。
