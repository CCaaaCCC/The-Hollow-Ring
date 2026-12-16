# The Hollow Ring 下一步优化计划

> **历史文档（已归档，2026-12-16；原根目录 `NEXT_STEPS_PLAN.md`）**：本文为 v6（2026-12-10）执行计划与记录，M0–M10 已完成；文中“模型待提交”“提交并打 tag”等状态已被后续 git 提交取代。当前实现与规范请以 [README.md](../../README.md) 和 [AGENTS.md](../../AGENTS.md) 为准。

> 版本：v6（2026-12-10，M0-1/M9-1/M9-2/M9-3/M10-1/M10-2 收尾 — 本计划全部任务已执行）
> 范围：`Demos/C8_LitShapes/`（游戏）、`Common/`（框架，允许新增模块）、`Shaders/`、`tools/`、`Models/`、构建脚本
> 性质：可执行任务级计划。每个任务给出改动位置、做法、验收标准、依赖与风险。
>
> **v6 更新说明**：补齐 v5 遗留的五项（M0-1 GPU 计时、M9-1 拆分、M9-2 数值集中、M9-3 分数阈值、M10-1 画质档、M10-2 专属音效）。执行记录见 **0.5 章**。至此第 4–13 章的任务全部完成，仅剩第 14 章「待确认事项」中的 Q2/Q4/Q5 已在 M6/M7 落地、Q6（Gamepad）/Q8（CI）/Q9（依赖）按默认值保持不做。
>
> **v5 更新说明**：M6（魂火碎片 + 破柱商店）与 M7（终局 Boss）已执行完毕；M9-3 补齐商店/Boss 断言与批量脚本；M10-1（设置持久化）与 M10-3（P6/P7/P9）完成；M8-5 美术章节与模型接入完成。执行记录见 **0.4 章**。
> - ✅ 完成：全部任务（M0-1 ~ M10-4）；模型源文件已随 `version 2` 提交入库
> - ⏳ 未开始：无。仅「提交当前工作区并打 `post-M7` tag」需人工执行
>
> **v4 更新说明**：M5（新敌人：墓卫、巫妖 + AI 改进）已执行完毕，并通过构建、无头自测（三档 × 三种子）、定向精英测试与实机截图验证；M8-5 的 README 美术章节也已补齐。执行记录见 **0.3 章**。
>
> **v3 更新说明**：M0–M4 与 M8-4 已执行并通过构建、无头自测与实机截图验证；执行进度、验证记录、偏差与剩余工作见 **0.2 章**。v2 的逐任务规格保留，作为未完成项（M5–M7、M9、M10）的执行依据。
> **v2 修订说明**：基于对代码库的逐条事实核查，修正了 3 处会导致构建失败或返工的错误、4 处计划内部矛盾，并补齐了验收可证伪性与版本控制约束。主要改动：
> - M0-2 删除清单修正（`Random.*` / `LoadM3d.*` / `SkinnedData.*` 实为活模块；`PsoLib.*` 延后至 M3-1 之后删除）
> - M0-1 新增 GPU 计时方法与构建失败模式验证
> - M0-3 autoPlay AI 补「寻路攻击仪式柱」分支（否则 M6/M7 回归网为空）
> - M1-2 插值从「本轮不做」改为推荐实现（144Hz 抖动是必然而非偶然）
> - M6-2 商店状态由 `RunState::Choosing` 改为 `GamePhase::Choosing`，与 M7-1 统一
> - M5-1 / M5-4 / M9-3 明确 `StateHash` 行为等价断言的适用边界
> - 新增全局约束 8（版本控制）、9（验收可证伪）与风险 R13–R16

---

## 0. 已确认的需求与决策

本计划基于与需求方逐轮确认的结论编制，未确认事项集中列在第 14 章。

| # | 议题 | 确认结论 |
|---|---|---|
| D1 | 随机种子作用范围 | **仅玩法随机**：种子决定敌人出生点、瞄准散布、补员顺序、守卫波次、**仪式柱落位**；墓园道具布局保持固定（不重建碰撞体与 RenderItem 池） |
| D2 | 种子使用策略 | **每局随机种子 + 可同种子重开**；种子显示在 HUD 与结算界面 |
| D3 | 最佳成绩 | **重置**（新规则下分数构成彻底改变，旧记录作废） |
| D4 | Bloom | **HDR 离屏链 + Bloom + 色调映射**（当前直出 R8G8B8A8，无后处理） |
| D5 | 阴影 | **单张方向光阴影贴图 + PCF**（太阳/月亮），不上 CSM |
| D6 | 性能预算 | **1080p / 60fps 中端卡**：阴影贴图 2048，Bloom 半分辨率起步 5 级降采样 |
| D7 | 新敌人 | **墓卫（冲锋近战）**、**巫妖/术士（区域控制）** |
| D8 | Boss | **破完所有仪式柱后的终局 Boss**，击败后才 Victory |
| D9 | 玩家新机制 | **格挡 / 火球弹反**、**魂火大招 / 终结技** |
| D10 | 掉落与成长 | **掉落货币 + 破柱购买强化**（击杀掉魂火碎片；破柱时进入三选一购买） |
| D11 | 敌人 AI | 纳入本轮（绕障、侧翼、远程保持距离、僵尸围堵），但**不得改变现有骷髅/僵尸数值** |
| D12 | 难度曲线 | **保留现有曲线，仅插入新内容**（不动 `DifficultyAt()` 现有分档数值，不在本轮修 P1「绕圈跑无解」/ P2「后期陡峭」） |
| D13 | 美术投入 | **程序化材质细节**（不引入纹理管线）+ **新增 Blender 程序化模型**（墓卫、巫妖、Boss）— **三个模型已生成，见 M8-1/2/3** |
| D14 | 文档粒度 | 可执行任务级 |
| D15 | 工程边界 | **允许**在 `Common/` 新增模块、**允许**清理死代码、**允许**新增第三方依赖 |
| D16 | 新敌人/Boss 外观 | 新增 Blender 程序化模型（沿用 `tools/blender_assets.py` + `tools/glb_to_model.py` 流程）— **已生成** |

### 明确不做（本轮排除）

- 不引入纹理贴图管线（`TextureLib` / `SamplerHeap` 采样贴图 / `MaterialData` 贴图字段保持未接线）
- 不做级联阴影（CSM）、SSAO、体积雾
- 不做 Gamepad 支持（列入第 14 章待定）
- 不重做难度曲线与瞄准提前量（保留现状，插入新内容）
- 不做网络排行榜

---

## 0.1 已完成工作（2026-12-04）

新敌人与 Boss 的美术资源已生成完毕，M5-2 / M5-3 / M7-3 的模型前置条件已满足。

| 资产 | 目录 | 色组数 | 三角面 | 尺寸（宽 × 高 × 深，米） |
|---|---|---:|---:|---|
| 墓卫 `warden` | `Models/warden/` | 5 | 1234 | 2.26 × 3.66 × 1.19 |
| 巫妖 `lich` | `Models/lich/` | 5 | 1024 | 1.34 × 2.66 × 1.29 |
| Boss `boss` | `Models/boss/` | 5 | 2484 | 3.82 × 4.63 × 1.62 |

- 建模函数：`tools/blender_assets.py` 的 `build_warden()` / `build_lich()` / `build_boss()`，已注册进 `ASSETS`（`--asset all` 与 `--asset <name>` 均可用）
- GLB 原件：`Models/src/blender/{warden,lich,boss}.glb`
- 预览图：`.screenshots/blender_{warden,lich,boss}.png`（该目录被 `.gitignore` 忽略）
- 运行时副本：`bin/Models/{warden,lich,boss}/`（`/bin/` 被 `.gitignore` 忽略，由 `build_C8.bat` 复制）
- `build_C8.bat` 已新增三个目录的复制步骤
- **渲染层尚未接入**：`LitShapesApp` 仍未加载这三个模型，属 M5-2 / M5-3 / M7-3 的工作

详见第 11 章 M8-1 / M8-2 / M8-3。

---

## 0.2 执行进度总览（2026-12-10）

### 0.2.1 里程碑状态

| 里程碑 | 状态 | 说明 |
|---|---|---|
| M0 | ✅ 完成 | M0-1 的 GPU 计时（timestamp query）与基线已建立（见 0.5） |
| M1 | ✅ 已完成 | 种子、固定步长 + 渲染插值、仪式柱换位、种子 UI、成绩 v2 |
| M2 | ✅ 已完成 | HDR 离屏 + 5 级 Bloom + ACES 色调映射 |
| M3 | ✅ 已完成 | 2048 方向光阴影 + PCF + 纹素对齐 + 范围保护 |
| M4 | ✅ 已完成 | 格挡/完美格挡/弹反 + 魂火槽/新星 |
| M8 | ✅ 完成 | M8-1/2/3/4 完成；M8-5 的 README 美术章节已补齐（模型源文件仍待提交） |
| M5 | ✅ 已完成 | 墓卫/巫妖/AI 全部接入；定向精英测试与实机截图通过 |
| M6 | ✅ 已完成 | 碎片掉落/磁吸/拾取 + 破柱三选一商店（模拟冻结、种子化选项） |
| M7 | ✅ 已完成 | 破柱后 BossIntro/BossFight；24 HP 三阶段技能；击败才 Victory |
| M9 | ✅ 完成 | M9-1 拆分（6050 → 788 行为主的 10 个 TU）、M9-2 `Tuning`/`PropTuning`/`DayNightKeys`、M9-3 `THRESHOLDS` 断言 |
| M10 | ✅ 完成 | 设置持久化、Low/Medium/High（含 4096 阴影）、P6/P7/P9、专属音效、文档同步 |

### 0.2.2 任务级清单

| 任务 | 状态 | 实际结果 / 遗留 |
|---|---|---|
| M0-1 | ✅ 完成 | Debug 构建、实机启动、无调试层弹窗已验证；timestamp query 计时 + F1 读数 + 基线毫秒数（0.5.1 / 0.5.2） |
| M0-2 | ✅ 完成 | 删除 Camera/ShaderLib/MaterialLib/TextureLib/Prepass 与 27 个未编译 HLSL；`PsoLib.*` 因依赖 ShaderLib 一并删除（偏差，见 0.2.4） |
| M0-3 | ✅ 完成 | `RunHeadless` + 输入型 autoPlay（含寻路破柱）+ `StateHash`；额外加入正面/侧面弹反定向用例 |
| M0-4 | ✅ 完成 | 在用 shader 全部进入 vcxproj `CopyFileToFolders`；`build_C8.bat` 对 NuGet DLL 缺失显式报错 |
| M1-1 | ✅ 完成 | `SetSeed/GetSeed`，`ResetRun` 开头重播种；玩法随机保持单点 `RandomRange` |
| M1-2 | ✅ 完成 | 1/120s 固定步长 + 累加器；事件在 `Advance` 开头清空；Player/Enemy/Zombie 补 `PrevX/PrevZ` 并实现渲染插值 |
| M1-3 | ✅ 完成 | `GeneratePylonSpots(seed)` + `RepositionPylons`，缓存局部矩阵并重写模型/焦痕；墓园与碰撞体不动 |
| M1-4 | ✅ 完成 | HUD/暂停/结算显示 `SEED`；`T` 同种子重开，`R`/`SPACE` 新种子 |
| M1-5 | ✅ 完成 | 视觉粒子保持非种子随机（确认边界，无代码改动） |
| M1-6 | ✅ 完成 | `best_score.txt` 首行 `v2`；旧格式读取即清零并重写 |
| M2-1 | ✅ 完成 | `R16G16B16A16_FLOAT` 场景目标 + RTV/DSV 扩容 + 场景 PSO 全部切 HDR 格式 |
| M2-2 | ✅ 完成 | 半分辨率 5 级 Bloom（prefilter/downsample/additive upsample）+ ACES 合成；同时绑定 SamplerHeap |
| M2-3 | ✅ 完成 | F1 渲染面板：Bloom 开关/强度/阈值、曝光、阴影开关、阴影图视图、程序化材质开关 |
| M3-1 | ✅ 完成 | 2048² D32 阴影图 + `ShadowDepth.hlsl` 三变体（普通/SKINNED/DRAW_INSTANCED），depth-only PSO |
| M3-2 | ✅ 完成 | 光锥跟随玩家、纹素对齐、passCount=2；`gViewProj` 给阴影 pass，`gShadowTransform` 含 NDC→UV 变换 |
| M3-3 | ✅ 完成 | BasicLit 输出 `ShadowPosH`，PCF 采样 + UV/Z 范围保护；点光不受影响 |
| M4-1 | ✅ 完成 | Q/鼠标中键按住格挡，正面 ±60°、1.9m 判定；完美格挡 0.18s；弹反 1.3 倍速可击杀发射者 |
| M4-2 | ✅ 完成 | 魂火槽（骷髅 0.16/僵尸 0.28/完美格挡 0.34/破柱 0.5）+ E 键 9m 新星（2 伤害、清弹、0.6s 无敌） |
| M5-1 | ✅ 完成 | `Warden` / `Lich` / `HexZone` 池、`EnemyKind`、`Difficulty.WardenCount/LichCount`、哈希与统计扩展；未做 `ActorBase` 抽取（偏差见 0.3.3） |
| M5-2 | ✅ 完成 | 墓卫：Stalk→Windup→Charge→Recover；预警条 `FX_LINE`；撞墙长硬直；+80 分 |
| M5-3 | ✅ 完成 | 巫妖：保持 13–20 m、诅咒法阵（预警 1.4s / 持续 4s）、鬼火弹（复用火球池 + `OwnerKind`）；+100 分 |
| M5-4 | ✅ 完成 | 绕障转向、侧翼编队、6 m 内后撤、僵尸分道接近；未改 `DifficultyAt()` 既有数值 |
| M6-1 | ✅ 完成 | `Pickup` 池（24）、击杀掉落 1/2/4/5、5.5m 磁吸 / 1.4m 收集 / 12s 超时；HUD `SHARDS` |
| M6-2 | ✅ 完成 | `GamePhase::Choosing` 冻结、7 类强化、种子化三选项、1/2/3 购买 + Space 继续；`M6M7TEST` 断言冻结与恢复 |
| M7-1 | ✅ 完成 | 全柱摧毁 → `BossIntro`（1.5s 清场 + 回 1 血）→ `BossFight`；普通补员停止 |
| M7-2 | ✅ 完成 | 24 HP 三阶段：环射/三连发/召唤/法阵/冲锋/新星；阶段变色与预警 |
| M7-3 | ✅ 完成 | Boss 模型/核心/眼睛、血条、小地图图标、死亡下沉；`m7_boss.png` 实机确认 |
| M8-1/2/3 | ✅ 完成 | 2026-12-04 已生成并转换 |
| M8-4 | ✅ 完成 | 石材/木材/金属/骨/布料程序化 fbm 细节；`Material::SurfaceType` 自动打标；F1 可关闭 |
| M8-5 | ✅ 完成 | 资产注册、批处理、README 美术章节完成；`Models/{warden,lich,boss}` 与 `Models/src/blender/*.glb` 已随提交入库 |
| M9-1 | ✅ 完成 | 6050 → 788 行；`AppInternal.h` + `Pipeline`/`PostProcess`/`SceneBuilder`/`RenderPools`/`VisualSync`/`ActorVisuals`/`Hud`/`GameFlow` 八个 TU；拆分前后 `StateHash` 逐位一致 |
| M9-2 | ✅ 完成 | `SurvivalGame::Tuning`、`LitShapesApp::PropTuning` / `DayNightKeys`；F1 可实时调（PropTuning 为构建期）|
| M9-4 | ✅ 免做 | `Event` 现有 `Type/EnemyIndex/X/Z` 已够用；`ProcessGameEvents()` 已拆到 `GameFlow.cpp` 并按事件分支组织，无需改结构 |
| M9-3 | ✅ 完成 | `M5TEST`/`M6M7TEST` + 三档 × 三种子矩阵 + `tools/run_selftest.bat`；`THRESHOLDS` 按档位写死分数/时间/破柱/Boss 上下界 |
| M10-1 | ✅ 完成 | `settings.txt` 持久化（灵敏度/Y 反转/Bloom/阴影/材质/画质档/阴影尺寸）；Low/Medium/High 三档，High 为 4096 阴影（运行时重建） |
| M10-2 | ✅ 完成 | 新机制均有视觉 + 镜头反馈；新增墓卫/巫妖/Boss/拾取专属程序化音色，效果 voice 8 → 12 |
| M10-3 | ✅ 完成 | P6 充能音改为 `ExitLoop` 收尾；P7 出生点 11m 硬下限；P9 结算粒子继续消散 |
| M10-4 | ✅ 完成 | README/CODEBUDDY 已同步 M5–M7 操作、商店、Boss、设置、自测与已知限制 |

### 0.2.3 验证记录（2026-12-10）

构建：`MSBuild Demos\C8_LitShapes\LitShapes.sln -p:Configuration=Debug -p:Platform=x64` 通过；所有新增/修改 shader 用 `External\dxc\bin\x64\dxc.exe` 预编译通过；实机启动无 `HR Failed` 对话框。

无头自测命令：

```bat
cd bin
LitShapes_debug64.exe --selftest --seed=20261209 --preset=0
LitShapes_debug64.exe --selftest --seed=20261209 --preset=1
LitShapes_debug64.exe --selftest --seed=20261209 --preset=2
```

| 档位 | 结果 | 击杀 | 破柱 | 受击 | 大招 | 通关 | StateHash 两次一致 | 弹反用例 |
|---|---|---:|---:|---:|---:|---|---|---|
| RELAXED | 32.3s 胜利 | 12 | 4/4 | 0 | 2 | 是 | PASS | PASS |
| STANDARD | 43.7s 胜利 | 19 | 5/5 | 1 | 4 | 是 | PASS | PASS |
| NIGHTMARE | 55.3s 阵亡 | 27 | 5/6 | 3 | 7 | 否 | PASS | PASS |

截图验证（`.screenshots/`，不入库）：`m2_check.png`（Bloom/色调映射）、`m3_shadow_fixed.png`（阴影方向与长度）、`m4_shield.png`（格挡护盾与 HUD）、`m8_materials.png`（材质细节）、`m5_enemies2.png`（墓卫/巫妖/法阵/冲锋预警）。

M5 完成后（2026-12-10）的三档 × 三种子矩阵（`--selftest`，seed = 20261209 / 424242 / 777）：

| 档位 | 胜利/局数 | 墓卫击杀 | 巫妖击杀 | 时间范围 | DETERMINISM | BLOCKTEST | M5TEST |
|---|---|---|---:|---:|---|---|---|
| RELAXED | 3/3 | 0 | 0 | 32.3s | PASS | PASS | PASS |
| STANDARD | 3/3 | 1–2 | 0 | 43.0–43.5s | PASS | PASS | PASS |
| NIGHTMARE | 2/3 | 0–2 | 0–3 | 37.0–58.8s | PASS | PASS | PASS |

- `M5TEST` 是新增的定向精英用例：强制放置墓卫（5 m）与巫妖（15 m），断言墓卫必须触发 `WardenWindup` + `WardenCharge` + 至少 1 次 `PlayerHit`，巫妖必须触发 `HexSpawned` + `LichBoltFired`。
- 巫妖在 STANDARD 的 bot 对局中不出现，是因为 bot 约 43 秒速通、仍在 45 秒的巫妖档位之前；定向用例覆盖其行为，人类对局会在 45 秒后遇到。
- NIGHTMARE 的 liches=3 来自 2 只上限 + 4 秒精英补员延迟内的再次击杀。



### 0.2.4 执行中的偏差与需要记住的坑

1. **`PsoLib.*` 提前删除**：它 `#include "ShaderLib.h"`，保留 PsoLib 就必须保留 ShaderLib，与 M0-2 目标冲突。阴影 PSO 的 depth-only 写法已直接实现，无功能影响。
2. **Bindless 根签名标志**：使用 `ResourceDescriptorHeap` / `SamplerDescriptorHeap` 的 PSO 必须在根签名上设置 `CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED` 与 `SAMPLER_HEAP_DIRECTLY_INDEXED`，否则 `CreateGraphicsPipelineState` 返回 `E_INVALIDARG`。
3. **阴影矩阵必须含 NDC→UV 变换**：阴影 pass 的 `gViewProj` 保持纯裁剪矩阵；主 pass 的 `gShadowTransform = lightViewProj * scaleBias`（x: 0.5x+0.5，y: -0.5y+0.5），否则会出现大面积错误遮蔽。
4. **HDR 二次伽马**：场景原本按直接显示值编写，合成阶段只做 ACES 肩部压缩，不再额外 `pow(1/2.2)`，否则整体泛白。
5. **实例化绘制的对象 CB**：`DrawSkullInstances` 现在分配有效的 PerObjectCB（SurfaceType=15），不再把根 CBV 置 0，避免程序化材质读取到无效常量。
6. **GPU 计时缺失**：当前 `fps` 标题与帧时间不能作为 GPU 耗时证据；M2/M3 的 60fps 验收尚未按 D6 实测。

### 0.2.5 剩余工作与建议顺序

1. ~~**M5**~~、~~**M6**~~、~~**M7**~~ → ✅ 已完成（见 0.3 / 0.4）。
2. **M9-1**：拆分 `LitShapesApp.cpp`（建议在 M7 稳定后做，分小步 + 每步自测）。
3. **M9-2**：`SurvivalGame::Tuning`、`PropTuning`、`DayNightKeys` 数值集中与 F1 暴露。
4. **M9-3 剩余**：按 M7 定稿回填分数上下界等显式阈值。
5. **M10-1 剩余**：Low/Medium/High 画质档与 4096 阴影；**M0-1 GPU 计时**（timestamp query 或 PIX/Nsight 基线）一并完成。
6. **M10-2 剩余**：墓卫/巫妖/Boss 专属程序化音效。
7. **M8-5 剩余**：`Models/{warden,lich,boss}` 与 GLB 源文件仍需提交版本库。
8. 建议现在提交当前工作区并打 tag `post-M7`（当前工作区尚未提交，见全局约束 8）。

---

## 0.3 M5 执行记录（2026-12-10）

### 0.3.1 实际完成内容

| 任务 | 实际实现 |
|---|---|
| M5-1 | `SurvivalGame` 新增 `EnemyKind`、`Warden`、`Lich`、`HexZone` 结构；`MaxWardens=3`、`MaxLiches=2`、`MaxHexes=4`；`Difficulty.WardenCount/LichCount`；`UpdateWardens/UpdateLiches/UpdateHexes`；`StateHash` 与 `SimStats` 覆盖新实体 |
| M5-2 | 墓卫状态机 `Spawning→Stalk→Windup→Charge→Recover`；冲锋预警条（新增 `FX_LINE`）；撞墙/撞柱提前结束并长硬直；1 点伤害 + 强击退；+80 分；`WardenWindup/Charge/Hit/Killed/Spawned` 事件 |
| M5-3 | 巫妖保持 13–20 m；每 4.5 s 投放诅咒法阵（1.4 s 预警 / 4 s 生效 / 半径 3.2 m / 移速 ×0.55 / 禁冲刺）；每 9 s 发射慢速鬼火弹（7 m/s，可弹反）；+100 分；`FX_HEX` 法阵特效 |
| M5-4 | 骷髅：前进方向侧翼编队（玩家移动 >2 m/s 时）、玩家逼近 6 m 内后撤、前方 1.6 m 探测绕障转向；僵尸：按接近距离分配 ±0.55 rad 分道；墓卫/巫妖同样使用绕障转向 |
| 渲染 | 加载 `Models/warden`、`Models/lich`；`ModelActor` 池；按颜色阈值识别发光组（不硬编码序号）；金属/布料/骨/木自动选材质细节；法阵、冲锋预警、绿色鬼火材质；HUD/小地图/调试面板新增条目 |
| 回归 | 新增 `M5TEST` 定向用例；`--selftest` 输出新增 `wardens=` / `liches=` |

### 0.3.2 验证记录

- 构建：`MSBuild Demos\C8_LitShapes\LitShapes.sln -p:Configuration=Debug -p:Platform=x64` 通过；`GameFX.hlsl` 用 `External\dxc\bin\x64\dxc.exe -I . -E VS/PS -T vs_6_6/ps_6_6` 编译通过。
- 无头矩阵：三档 × 三种子全部 `DETERMINISM PASS` / `BLOCKTEST PASS` / `M5TEST PASS`（数据见 0.2.3）。
- 实机：`m5_enemies2.png` 确认墓卫模型（橙色符文）、巫妖模型（绿色眼窝/法阵）、诅咒法阵与冲锋预警条显示正常；无 `HR Failed` 弹窗。
- 行为等价说明：M5-1 扩展了 `StateHash` 覆盖范围，因此 hash 与 M0–M4 基线不可逐位比较；对照基线统计（RELAXED 32.3s / STANDARD 43.7s / NIGHTMARE 55.3s）与三档 L1 指标（击杀/破柱/分数量级）无异常回归。

### 0.3.3 偏差与决策

1. **未抽取 `ActorBase`**：`Enemy`/`Zombie` 字段保持不变，新增独立的 `Warden`/`Lich` 结构。理由：M1-2 已分别补齐 `PrevX/PrevZ`，抽取公共基类只带来组织收益，却会扩大 M5-1 的回归面；M9-1 拆文件时再统一。
2. **精英补员使用独立计时器**：`mEliteReinforceTimer` 与骷髅/僵尸的 `mReinforceTimer` 分离。否则持续击杀骷髅会让 `mReinforceTimer` 永远为正，墓卫/巫妖永远不生成（实现中发现并修复）。
3. **墓卫提前到 20 s 档位**：计划建议 45 s 起，但无头 bot 约 43 s 就通关，45 s 的内容在标准局中不可见。按 M5-1「最终数值需实机调」把墓卫放到 tier 2（20 s），巫妖仍在 45 s；未改动任何骷髅/僵尸数值。
4. **鬼火弹复用火球池**：新增 `Fireball::OwnerKind`（0=骷髅，1=巫妖），而不是独立池。弹反、掩体拦截、寿命与视觉拖尾全部复用；`CountSkullFireballs()` 保证鬼火弹不占用骷髅的 `MaxActiveFireballs` 名额。
5. **音效暂复用**：墓卫蓄力/冲锋/巫妖施法暂用现有僵尸/冲刺/石柱音效，专属音效留给 M10-2。
6. **`mHexSlow` 参与哈希**：法阵减速与禁冲刺是玩法状态，必须进入复现断言。

### 0.3.4 下一步

1. ~~**M6**（掉落 + 商店）~~ → ✅ 已完成。
2. ~~**M7**（Boss）~~ → ✅ 已完成。
3. ~~**M9-3**：`M5TEST`/`M6M7TEST` + 三档多种子矩阵 + `tools/run_selftest.bat`~~ → ✅ 已完成（分数阈值待回填）。
4. **提交与 tag**：先提交当前工作区并打 `post-M7`（全局约束 8）。

---

## 0.4 M6 / M7 / M9-3 / M10 执行记录（2026-12-10）

### 0.4.1 实际完成内容

| 任务 | 实际实现 |
|---|---|
| M6-1 | `Pickup` 池 24 槽；骷髅/僵尸/墓卫/巫妖分别掉 1/2/4/5 碎片；5.5 m 磁吸、1.4 m 收集、12 s 超时闪烁；HUD `SHARDS` |
| M6-2 | 非最终仪式柱摧毁 → `GamePhase::Choosing` 冻结（时间/昼夜/补员全停）；7 类强化、种子化 3 选项、价格 3+2×等级；`1/2/3` 购买、`Space` 继续；鼠标自动解锁 |
| M7-1 | 全柱摧毁 → `BossIntro` 1.5 s（清场 + 回 1 血 + 胜利奖励 +1000）→ 中心升起 Boss → `BossFight`；普通补员停止 |
| M7-2 | Boss 24 HP、三阶段（24–16 / 16–8 / 8–0）；技能轮转：环射 6/8/10、三连发、召唤 2 僵尸、诅咒法阵、冲锋（预警条）、新星（1.2 s 蓄力 / 7 m） |
| M7-3 | Boss 模型 + 阶段核心变色（红/紫/蓝白）、眼睛、血条、小地图图标、死亡下沉；`m7_boss.png` 实机确认 |
| M9-3 | `M5TEST`（墓卫蓄力冲锋命中、巫妖法阵 + 鬼火）与 `M6M7TEST`（商店冻结/恢复、Boss 阶段与胜利）；`tools/run_selftest.bat` 跑 3 档 × 3 种子 |
| M10-1 | `bin/settings.txt` v1：鼠标灵敏度、Y 轴反转、Bloom/阴影/材质开关与强度、曝光；F1 与暂停菜单可改，退出/编辑时保存 |
| M10-3 | P6 充能音用 `ExitLoop` 收尾不再硬切；P7 出生点增加 11 m 硬下限；P9 结算后粒子继续消散 |
| M10-4 | README/CODEBUDDY 同步 M5–M7 操作、规则、HUD、设置、已知限制与美术章节 |

### 0.4.2 最终无头矩阵（`tools/run_selftest.bat`，seed = 20261209 / 424242 / 777）

| 档位 | 胜利 | Boss 击杀 | 时间范围 | DETERMINISM / BLOCKTEST / M5TEST / M6M7TEST |
|---|---:|---:|---|---|
| RELAXED | 3/3 | 3 | 64.5–66.5 s | 全 PASS |
| STANDARD | 2/3 | 2 | 74.3–74.5 s（失败局 74.4 s） | 全 PASS |
| NIGHTMARE | 2/3 | 2 | 78.7–83.5 s（含 1 局 20 s 早亡） | 全 PASS |

- Boss 初版 30 HP / 8–12 发环射在 bot 下三档全部阵亡；按 M7-2「建议初值需实机调」下调为 24 HP、6–10 发环射、技能间隔 2.8–2.2 s，三档恢复可通关。
- 实机截图：`m5_enemies2.png`（墓卫/巫妖/法阵/预警）、`m6_shop.png`（破柱商店）、`m7_boss.png`（Boss 与阶段核心）。

### 0.4.3 偏差与明确未做

1. **Boss 数值调整**：30 HP → 24 HP、环射 8/10/12 → 6/8/10、技能间隔 2.6/2.2/1.8 → 2.8/2.5/2.2；理由见上。
2. **商店事件时序**：`UpgradeOffered` 与破柱事件同帧送达 `ProcessGameEvents()`；玩家点击购买发生在 UI 线程，事件会在下一次 `Advance` 开头被清空，因此购买音效由 UI 直接播放，不依赖事件队列。
3. **M10-1 画质档**：只提供 Bloom/阴影/材质开关与持久化，没有 Low/Medium/High 与 4096 阴影（阴影资源仍固定 2048）。
4. **M10-2 音效**：墓卫/巫妖/Boss 仍复用现有程序化音效，专属音色未做。
5. **M9-1/M9-2 未做**：`LitShapesApp.cpp` 已约 5.9k 行、`SurvivalGame.cpp` 约 4.4k 行；拆分与 `Tuning` 结构集中化留待后续专项，避免在功能刚稳定时引入大范围回归。

### 0.4.4 下一步

1. ~~**M9-1 拆分**~~ → ✅ 见 0.5。
2. ~~**M9-2 数值集中**~~ → ✅ 见 0.5。
3. ~~**M0-1 GPU 计时**~~ → ✅ 见 0.5。
4. ~~**M10-1 画质档**~~ → ✅ 见 0.5。
5. **提交与 tag**：提交当前工作区并打 `post-M7`（仍需人工执行，见全局约束 8）。

---

## 0.5 收尾执行记录（2026-12-10，v6）

### 0.5.1 实际完成内容

| 任务 | 实际实现 |
|---|---|
| M0-1 | `PostProcess.cpp` 的 `CreateGpuTimers/ReadGpuTimings`：`QUERY_HEAP_TYPE_TIMESTAMP`（每 FrameResource 一对时间戳）+ READBACK 缓冲；`Draw()` 起止各记一次并 `ResolveQueryData`，`Update()` 在该槽 fence 完成后读取并做 0.85/0.15 指数平滑；F1 渲染面板显示 `GPU frame  x.xxx ms`。基线：1280×760 下 Medium（2048 阴影）≈0.54 ms、High（4096 阴影）≈0.59 ms |
| M9-1 | `LitShapesApp.cpp` 6050 行 → 788 行；新增 `AppInternal.h` + `Pipeline.cpp`(331) / `PostProcess.cpp`(416) / `SceneBuilder.cpp`(719) / `RenderPools.cpp`(560) / `VisualSync.cpp`(940) / `ActorVisuals.cpp`(887) / `Hud.cpp`(611) / `GameFlow.cpp`(971)；`UpdateChargeVisuals` 的悬空声明（从未定义）一并删除；vcxproj 与 `.vcxproj.filters` 同步 |
| M9-2 | `SurvivalGame::Tuning`（编队半径/漂移/摆动、侧翼分道、后撤半径、攻击距离带、方位夹角、瞄准散布、出生点半径/间距/硬下限、僵尸摆动、墓卫交战带）替换 `SurvivalGame.cpp` 内联字面量；`LitShapesApp::PropTuning`（每类道具碰撞半径）与 `DayNightKeys`（环境光/方向光/雾/曝光端点与黄昏权重）替换 `LitShapesApp.cpp` 内联值；F1「Gameplay Tuning」分组可实时调并 `Reset Tuning` |
| M9-3 | `RunSelfTest()` 新增 `THRESHOLDS` 断言与按档位的 `bounds` 表（Relaxed 4000–12000/≥40 s/破柱≥3/Boss≥1；Standard 3500–12000/≥30 s/破柱≥3；Nightmare 1000–14000/≥10 s/破柱≥1），`run_selftest.bat` 同步抓取该行 |
| M10-1 | `QualityPreset` Low/Medium/High：Low 关 Bloom + 关阴影、Medium 2K 阴影、High 4K 阴影；`ApplyShadowMapSize()` 先 `FlushCommandQueue()` 再重建阴影图/DSV/SRV；`settings.txt` 增加 `quality`/`shadowSize`；F1 与暂停菜单均可切换 |
| M10-2 | 新增程序化音色：墓卫护甲摩擦（再用于预警）、铁板坍塌；巫妖上扬涌音、幽魂啸叫（鬼火）；Boss 次低频咆哮（Intro/Spawn/Defeated）、阶段推进音；碎片拾取双音铃声。一次性效果 voice 8 → 12；`WardenWindup/WardenKilled/LichSpawned/LichCast/LichBoltFired/PickupCollected/BossIntro/BossSpawned/BossPhaseChanged/BossDefeated` 全部改用自己的音色 |

### 0.5.2 验证记录

- 构建：`MSBuild Demos\C8_LitShapes\LitShapes.sln -p:Configuration=Debug -p:Platform=x64` 通过，无警告。
- 拆分等价性：拆分前后 3 档 × seed 20261209 的 `StateHash` 逐位相同（833014036445758667 / 9204612552110991366 / 18259748356729424008），`score` 与 `time` 也完全一致 → M9-1/M9-2 为纯重构。
- `M9-2 等价性`：Tuning 重构前后（git stash 对照构建）同一组种子的 `StateHash` 同样逐位相同。
- 无头矩阵：`tools/run_selftest.bat` 9/9 全绿，五项断言（DETERMINISM / BLOCKTEST / M5TEST / M6M7TEST / THRESHOLDS）全部 PASS，实际数值与 0.4.2 表一致。

| 档位 | 胜利 | 分数范围 | 时间范围 | THRESHOLDS |
|---|---:|---|---|---|
| RELAXED | 3/3 | 6074–6115 | 64.5–66.5 s | PASS |
| STANDARD | 2/3 | 5104–7283 | 74.3–74.5 s | PASS |
| NIGHTMARE | 2/3 | 1730–8214 | 20.0–83.5 s | PASS |

- 实机：`.screenshots/m9_f1_panel.png`（F1 面板：Quality=High、Shadow Map 4096×4096、GPU frame 0.585 ms）、`.screenshots/m9_gpu_medium.png`（Medium / 2048 / 0.537 ms）、`.screenshots/m9_quality_high.png`（4K 阴影正常渲染，无调试层弹窗）。

### 0.5.3 偏差与遗留

1. **GPU 基线分辨率受限**：本机桌面仅能开出 1280×760 窗口，1080p/60fps（D6）仍需在目标分辨率上用同一行读数复核；方法已就绪。
2. **PropTuning 只影响构建期**：道具碰撞半径在 `BuildArena()/BuildGraveyard()` 时写入 `mStaticColliders` 并 `SetStaticColliders()` 一次，F1 只显示不热更（热更需要重建场景与碰撞体）。`SurvivalGame::Tuning` 则是每步读取，可实时调。
3. **ActorVisuals.cpp 仍 887 行**：`UpdateWardenVisuals/UpdateLichVisuals/UpdateBossVisuals` 各自含大量模型 + 特效装配，进一步按 actor 拆分收益递减，本轮停在「按职责分层」。
4. **提交与 tag 仍需人工执行**（全局约束 8）。

---

## 1. 现状基线（计划所依赖的事实）

### 1.1 代码规模与分层

> 行数为 M9-1 拆分后（2026-12-10）的现状；拆分前的单文件版本（5941 行）已不存在。

| 文件 | 行数 | 职责 |
|---|---:|---|
| `LitShapesApp.cpp` | 788 | 入口、`Initialize`、`Update`、`Draw`、`--selftest` |
| `GameFlow.cpp` | 971 | 开局/重开/暂停/热键/事件分派/设置与成绩读写 |
| `VisualSync.cpp` | 940 | 相机、输入、CB 上传、玩家与天空同步、拖尾粒子 |
| `ActorVisuals.cpp` | 887 | 敌人/投射物/仪式柱/特效可视同步 |
| `SceneBuilder.cpp` | 719 | 材质、竞技场、墓园、天穹、仪式柱、模型实例与碰撞体 |
| `Hud.cpp` | 611 | ImGui 菜单/HUD/小地图/商店/Boss 血条/F1 面板 |
| `RenderPools.cpp` | 560 | 渲染池构建、绘制辅助 |
| `PostProcess.cpp` | 416 | HDR/Bloom/合成、阴影贴图、画质档、GPU 计时 |
| `Pipeline.cpp` | 331 | 根签名、PSO、Shader、FrameResource、描述符堆 |
| `AppInternal.h` | 171 | 拆分后共享的内部助手 |
| `Demos/C8_LitShapes/SurvivalGame.cpp` | 4437 | 纯 CPU 模拟：状态机、难度、玩家、骷髅/僵尸/墓卫/巫妖/Boss、掉落与商店、碰撞、计分 |
| `Demos/C8_LitShapes/ProceduralAudio.cpp` | 805 | XAudio2 程序化音效（含墓卫/巫妖/Boss/拾取专属音色） |
| `Shaders/SharedTypes.h` | 421 | C++/HLSL 共享结构唯一来源 |
| `Shaders/BasicLit.hlsl` | 138 | 受光物体、程序化地面、逐实例 alpha、距离雾 |
| `Shaders/GameFX.hlsl` | 274 | 全部无光照/加法特效（`FX_*` 分支，含 `FX_LINE`/`FX_HEX`）+ 程序化天穹 |

分层约定：`SurvivalGame` 不依赖 D3D12/ImGui/音频；`LitShapesApp` 只读模拟状态并通过事件驱动演出。这是本计划中「模拟先行」类任务的基础。

### 1.2 与本计划直接相关的现状事实

| 事实 | 位置 | 对计划的影响 |
|---|---|---|
| 后缓冲格式 `R8G8B8A8_UNORM`，无离屏 HDR 目标 | `Common/d3dApp.h:138` | HDR 链需新增 `R16G16B16A16_FLOAT` RT + RTV/SRV |
| RTV 堆只建 `SwapChainBufferCount`(2) 个 | `LitShapesApp.cpp:239` `CreateRtvAndDsvDescriptorHeaps()` | 需扩容 RTV 与 DSV 堆 |
| `OnResize` 只重建投影 | `LitShapesApp.cpp:245` | 离屏资源需在 `OnResize` 重建 |
| 所有 PSO 以 `mBackBufferFormat` 为 RTV 格式 | `LitShapesApp.cpp:801` `BuildPSOs()` | HDR 化后场景 PSO 全部要改 RTV 格式 |
| `Draw()` 只绑定 CbvSrvUav 一个描述符堆 | `LitShapesApp.cpp:330-331` | **阴影采样必须同时绑定 `SamplerHeap`**，否则 `SamplerDescriptorHeap[...]` 无效 |
| `SamplerHeap` 已初始化 | `Common/d3dApp.cpp:497` | 阴影/Bloom 采样器无需新建堆 |
| `PerPassCB` 已有 `gShadowTransform` / `gSunShadowMapIndex` / `gShadowsEnabled` | `SharedTypes.h:88,114,131` | 阴影无需改 cbuffer 布局 |
| `CalcShadowFactor`（9-tap PCF，`SampleCmpLevelZero`）已存在 | `Shaders/Common.hlsl:76` | 可直接复用 |
| `ComputeLighting` 已有 5 参重载（带 `shadowFactor`） | `Shaders/LightingUtil.hlsl:126` | `BasicLit` 只需改调用 |
| `Shaders/Shadows.hlsl` 未编译且依赖 `TEXCOORD`/`gTexTransform` | 已随 M0-2 删除 | M3-1 已另写 depth-only 变体 `Shaders/ShadowDepth.hlsl`（支持 SKINNED / DRAW_INSTANCED） |
| 阴影 PSO 参考实现（RTV 格式 `UNKNOWN`） | `Common/PsoLib.cpp:163` | 可照抄 |
| 玩法随机源 `std::random_device`（不可复现） | `SurvivalGame.cpp:70` | 需改为可注入种子 |
| 全部玩法随机都走 `RandomRange()` | `SurvivalGame.cpp:1832` | 单点改造即可全面种子化 |
| 墓园布局固定种子 `20261120u` | `LitShapesApp.cpp:1077` | 保持不变（D1） |
| 仪式柱落位固定种子 `20261202u` | `LitShapesApp.cpp:1310` `GeneratePylonSpots()` | ✅ 已改为每局种子（`GeneratePylonSpots(seed)` + `RepositionPylons`） |
| 仪式柱 RenderItem 世界矩阵在 `BuildPylons()` 中一次性写入 | `LitShapesApp.cpp:1399-1473` | 每局换位需新增重定位逻辑（`UpdatePylonVisuals()` 只更新 Crystal/Ring/Scorch 之外的可见性，见 `LitShapesApp.cpp:2264`） |
| 存活仪式柱碰撞在 `ResolveStaticColliders` / `IsBlockedAt` 中单独处理 | `SurvivalGame.cpp:1669,1691` | 换位无需重建 `mStaticColliders` |
| 模拟是 dt 相关的（`mFormationAngle += 0.09f * dt` 等） | `SurvivalGame.cpp:230` | **同种子严格复现需引入固定步长** |
| 固定容量池：骷髅 6 / 僵尸 3 / 火球 12 / 魂火弹 4 / 仪式柱 6 / 事件 48 | `SurvivalGame.h:14-19` | 新敌人、掉落、Boss 需扩池 |
| 骷髅走单次实例化绘制，容量 32 | `LitShapesApp.h:206` | 新敌人若为骷髅变体可复用；否则需新池 |
| 渲染池一次建好、运行时只切可见性/世界矩阵 | `BuildEffectRenderPool()` 等 | 新敌人/掉落沿用同一模式 |
| `best_score.txt` 存 6 个整数，带旧格式迁移 | `LitShapesApp.cpp:3489` | 需版本化并作废旧记录（D3） |
| `build_C8.bat` 复制全部 `Shaders/*.hlsl`；vcxproj 只暂存 6 个文件 | `build_C8.bat` / `LitShapes.vcxproj:292-335` | 新增 shader 必须同时改 vcxproj |
| 死代码：**6 个**确认无引用的库模块 + `Camera.cpp` + 约 28 个未编译 HLSL | `REVIEW_REPORT.md` D5–D8 | D15 允许清理；**注意 `Random.*` / `LoadM3d.*` / `SkinnedData.*` 是活模块，不可删**（详见 M0-2） |
| 已有道具模型 11 类，色组按颜色合并后编号 `*_00..NN` | `Models/props/*/manifest.txt` | 新模型沿用同一格式与加载方式 |
| 新模型已生成但**渲染层未加载** | `Models/{warden,lich,boss}/` | M5-2 / M5-3 / M7-3 需新增加载与 actor 池 |
| `bin/` 与 `.screenshots/` 被 `.gitignore` 忽略 | `.gitignore:4,50` | 模型源文件须放 `Models/`，预览图与运行时副本不入库 |

---

## 2. 里程碑总览

```
M0 基线与清理 ──┬─> M1 随机种子与可复现 ──┬─> M4 战斗基础（格挡/弹反/大招）
                │                          │
                └─> M2 HDR + Bloom ──> M3 方向光阴影
                                            │
        M8 美术（Blender 模型 ✅ + 程序化材质 ✅ 已完成） ─┤（M5/M7 的模型前置已满足）
                                            ▼
                        M5 新敌人（墓卫/巫妖）+ AI 改进
                                            │
                        M6 掉落货币 + 破柱强化商店
                                            │
                        M7 终局 Boss
                                            │
                        M9 可维护性（拆分/配置化/自测）
                                            │
                        M10 体验打磨（设置/反馈/音频/UI）
```

| 里程碑 | 主题 | 依赖 | 可并行 |
|---|---|---|---|
| M0 | 基线、清理、构建与验证脚手架 | — | — |
| M1 | 随机种子与可复现 | M0 | 与 M2/M3 并行 |
| M2 | HDR 离屏链 + Bloom + 色调映射 | M0 | 与 M1 并行 |
| M3 | 方向光阴影贴图 + PCF | M2 | 与 M1 并行 |
| M4 | 格挡/弹反 + 魂火大招 | M1 | 与 M2/M3 并行 |
| M8 | 美术：Blender 新模型 + 程序化材质细节 | M0（**M8-4 另需 M2**） | M8-1/2/3 已完成；M8-4 必须在 M2 之后（HDR 亮度标定）；M8-5 随时可做 |
| M5 | 新敌人（墓卫、巫妖）+ AI 改进 | M1, M4, M8 | — |
| M6 | 掉落货币 + 破柱强化商店 | M1, M4 | — |
| M7 | 终局 Boss | M5, M6, M8 | — |
| M9 | 可维护性：拆分、配置化、模拟自测 | M1 | 与 M4–M7 并行 |
| M10 | 体验打磨：设置、反馈、音频、UI | 全部 | — |

### 全局执行约束（每个任务都适用）

1. **Shader 暂存**：新增 `.hlsl` 必须同时（a）放入 `Shaders/`，（b）在 `LitShapes.vcxproj` 增加 `CopyFileToFolders` 项，或坚持用 `build_C8.bat` 构建。
2. **`SharedTypes.h` 同步**：改动任何共享结构字段顺序/对齐，C++ 与 HLSL 两端必须同时重新编译；优先复用现有字段（如 `gMiscUint4` / `gMiscFloat4`）而不扩结构。
3. **矩阵转置**：行主序存储、HLSL 侧 `mul(vector, matrix)`；上传 cbuffer 前**只转置一次**。
4. **根签名同步**：`FrameResource.h` 的 `GFX_ROOT_ARG_*` 枚举顺序必须与 `BuildRootSignature()` 的 `CD3DX12_ROOT_PARAMETER` 顺序一致。
5. **工作目录**：所有资源路径相对 `bin/`，必须从 `bin/` 启动验证。
6. **每任务验证**：Debug 构建通过 + D3D12 调试层无报错 + 从 `bin/` 实机启动确认。仓库无自动化测试，验证靠构建与试玩；M9 会补模拟自测。
7. **性能守则**：每帧新增 GPU 通道都要在 1080p 中端卡上确认 60fps（D6）。**帧时间（CPU 侧）不能作为 GPU 耗时证据**，必须用 M0-1 建立的 GPU 计时方法测量。
8. **版本控制**：每个里程碑开始前打 tag（如 `pre-M2`、`post-M2`）。本仓库无自动化测试、验证全靠人工试玩，HDR/阴影/AI 类改动一旦观感或手感崩掉，需要能一条命令回到上一个已知良好状态。里程碑内分小步提交，避免把「清理」与「功能」混在同一 commit。
9. **验收可证伪**：任何写成「60fps」「行为一致」「分数合理」的验收，必须同时给出**测量方法**和**判定阈值**。没有阈值的验收项视为未定义，不得作为里程碑通过依据。

---

## 3. M0 — 基线、清理与验证脚手架（✅ 已完成；GPU 计时见 0.5.1）

**目标**：在动任何功能前，把仓库变成「可安全施工」的状态：能一键构建、能在不启动 GPU 的情况下跑模拟、有明确的回归基线。

### M0-1 建立基线构建与冒烟流程 — ✅ 已完成（GPU 计时见 0.5.1）

- **目标**：确认当前 `main` 可构建、可运行，并记录基线；**建立后续所有性能验收所依赖的 GPU 计时方法**。
- **改动点**：`build_C8.bat`（不改逻辑）、新增 `tools/verify_baseline.md`（或写入 README 的调试章节）
- **做法**：
  1. 执行 `build_C8.bat`，确认 `bin/LitShapes_debug64.exe` 生成。
  2. 从 `bin/` 启动，确认：启动菜单可切换三档难度、可开始、HUD 正常、无调试层报错。
  3. 记录基线数据：三档难度下 0–20s 的骷髅数量与火球节奏（对照 README 数值表）、当前帧时间。
  4. **建立 GPU 耗时测量方法**（M2/M3/M8-4 的 60fps 验收全部依赖它）：
     - 首选：PIX for Windows / NVDIA Nsight Perf 抓一帧，读各 pass 的 GPU duration。
     - 备选（无外部工具时）：在 `Draw()` 前后插入 `ID3D12QueryHeap` 的 timestamp query，在 F1 面板输出各通道 GPU 毫秒数。**不允许只用 `GameTimer` 的帧时间代替**——帧时间含 CPU 与 vsync 等待，无法区分是 GPU 瓶颈还是 CPU 瓶颈。
     - 记录基线：当前（无后处理、无阴影）场景 pass 的 GPU 耗时，作为 M2/M3/M8-4 的对比基准。
  5. **验证构建可复现**：`.gitignore` 第 36 行忽略了 `packages/`，而 `build_C8.bat` 第 44–45 行要从 `Demos\C8_LitShapes\packages\...\D3D12Core.dll` 复制。确认新克隆仓库在未 restore NuGet 时，这两步是「明确报错」而非「静默失败后运行时缺 DLL」。若为静默失败，在 `build_C8.bat` 加存在性检查。
- **验收**：构建成功；实机启动无报错；基线数据写入文档；**GPU 计时方法可用且已记录当前基线值**；新克隆仓库的构建失败模式是显式的。
- **依赖**：无
- **风险**：无

### M0-2 死代码清理（REVIEW_REPORT D5–D8）

- **目标**：删除确认无引用的模块，缩短编译时间、缩小 exe、减少误改风险。
- **改动点**：
  - **可删（已逐个 grep 确认零外部引用）**：
    - `Common/Camera.cpp` / `Camera.h`（D5，游戏自带跟随相机；仅自身 include）
    - `Common/ShaderLib.*`、`Common/MaterialLib.*`、`Common/TextureLib.*`、`Common/Prepass.*`（D6；这四个只互相 include 成孤岛：`MaterialLib.h` → `TextureLib.h`，`PsoLib.cpp` → `ShaderLib.h`）
  - **`Common/PsoLib.*` 本轮不删** — M3-1 要照抄它的阴影 PSO 实现（`Common/PsoLib.cpp:153-164`，`RTVFormats[0] = DXGI_FORMAT_UNKNOWN` / `NumRenderTargets = 0`）。**删除动作挪到 M3-1 完成之后**，否则 M3 开工时参考实现已不存在。
  - **绝对不能删（活模块，删了必然构建失败）**：
    - `Common/Random.*` — `Common/d3dUtil.h:35` 与 `Common/MathHelper.h:14` 都 `#include "Random.h"`；`Random.cpp` 提供其定义。
    - `Common/LoadM3d.*` — `Common/d3dUtil.cpp:4` include，且 `d3dUtil.cpp:713` 实际调用 `loader.LoadM3d(...)`（蒙皮模型加载路径）。
    - `Common/SkinnedData.*` — `LitShapesApp.h:8` include，`LitShapesApp.h:231` 有成员 `SkinnedData mPlayerSkin`。
  - `Shaders/` 下约 28 个未编译 HLSL（D7）：`Blur.hlsl`、`Terrain*.hlsl`、`Raytracing.hlsl`、`Ssao*.hlsl`、`ParticlesCS.hlsl`、`TessGeo.hlsl`、`TreeSprite.hlsl`、`WaveSim.hlsl`、`HybridReflections.hlsl`、`Intersections.hlsl`、`DefaultHybridRT.hlsl`、`HelixParticlesMS.hlsl`、`BezierTessellation.hlsl`、`BasicTessellation.hlsl`、`BasicTex.hlsl`、`BasicBlend.hlsl`、`BoxLit.hlsl`、`DebugTex.hlsl`、`DrawNormals.hlsl`、`DrawParticles.hlsl`、`Sky.hlsl`、`DefaultGeo.hlsl`、`DefaultPS.hlsl`、`VecAdd.hlsl` 等
  - `Demos/C8_LitShapes/imgui.ini`（D8，运行残留）— 注意 `.gitignore:43` 已忽略 `imgui.ini`，删除仅为清理工作区，不影响版本库。
  - 同步从 `LitShapes.vcxproj` 与 `LitShapes.vcxproj.filters` 移除对应 `ClCompile` / `ClInclude` 项（**两处都要改**，否则 filters 残留悬空引用）
- **做法**：
  1. 删除前对每个候选文件全仓库 grep（符号名 + 文件名），排除 `External/` 与 `bin/`，确认零引用。**上表「绝对不能删」三项已核实，不要重复怀疑，也不要顺手删**。
  2. **保留** `SharedTypes.h` / `Common.hlsl` / `LightingUtil.hlsl` / `BasicLit.hlsl` / `GameFX.hlsl` / `BasicColor.hlsl`（在用）。`Shadows.hlsl` 属未编译文件，但 M3-1 明确「不要直接用」，因此**一并删除**，不必为它破例保留。
  3. 删除后构建，确认链接通过。
  4. `build_C8.bat` 的 `copy Shaders\*.hlsl` 保持不变（清理后自然只复制剩余文件）。
- **验收**：构建成功；exe 体积与编译时间下降；实机启动行为与 M0-1 基线一致；`PsoLib.*` 仍在版本库中。
- **依赖**：M0-1
- **风险**：误删被间接引用的模块 → 逐个 grep + 构建验证；`SharedTypes.h` 中为已删 shader 准备的 cbuffer（`PerTerrainCB`、`GpuWavesCB`、`SsaoCB` 等）**本轮保留**，避免动共享头。

### M0-3 模拟自测入口（无 GPU）

- **目标**：让 `SurvivalGame` 能在不创建窗口/D3D12 的情况下跑固定时长的模拟并输出统计，作为后续所有玩法改动的回归网。
- **改动点**：`SurvivalGame.h/.cpp`（新增 `struct SimStats` 与 `RunHeadless()`）、`LitShapesApp.cpp`（`WinMain` 增加 `--selftest` 分支）
- **做法**：
  1. `SurvivalGame` 增加公开方法：
     ```cpp
     struct SimStats { int Kills, PylonsDestroyed, Hits, BoltsFired, MeleeSwings;
                       float SurvivalTime; bool Victory; uint64_t StateHash; };
     SimStats RunHeadless(float seconds, float fixedDt, uint32_t seed,
                          int preset, bool autoPlay);
     ```
  2. `autoPlay=true` 时用一个极简内置 AI 驱动输入，避免依赖外部输入。**AI 必须能推进到终局**，否则 M9-3 要求的「破柱 / 商店 / Boss / Victory 能触发」断言永远无法成立。至少需要三条行为分支：
     - **绕圈移动**（规避火球，同时积累击杀）
     - **周期性近战 / 魂火弹 / 冲刺**（维持输出）
     - **寻路到最近存活仪式柱并攻击**（关键：没有这条就永远触发不了 `PylonDestroyed`，后续商店与 Boss 阶段的回归网全空）
     - AI 只负责「产生输入」，不得绕过模拟层直接改状态，否则 `StateHash` 失去意义。
  3. `StateHash`：对玩家位置、每个活动实体位置/血量、分数做 FNV-1a 累积，用于「同种子同输入 → 同哈希」的复现断言。**注意覆盖范围**：必须包含全部活动实体（骷髅 / 僵尸 / 火球 / 魂火弹 / 仪式柱）与玩家状态，否则 M5-1 的行为等价断言只能证明「位置没变」，无法发现火球节奏、瞄准散布、补员时序被改动的回归。
  4. `WinMain` 解析命令行：命中 `--selftest` 时不创建 `LitShapesApp`，直接 new `SurvivalGame`、设种子、跑 180 秒、打印统计后返回 0。
- **验收**：`LitShapes_debug64.exe --selftest` 在无窗口情况下输出统计并退出；同参数两次运行 `StateHash` 一致（**固定步长下**；M1 前用现有变步长则仅要求不崩溃）。
- **依赖**：M0-1
- **风险**：`SurvivalGame` 构造函数当前调用 `ResetRun()`（`SurvivalGame.cpp:72`），需保证无外部依赖即可构造（当前成立，`SetStaticColliders`/`SetPylonSpots` 可为空）

### M0-4 资源暂存与构建脚本加固

- **目标**：让新增 shader/模型不会因漏配 vcxproj 而运行时找不到。
- **改动点**：`LitShapes.vcxproj`、`build_C8.bat`
- **做法**：
  1. 在 vcxproj 中为 `Shaders/` 下**所有**在用 `.hlsl`/`.h` 补齐 `CopyFileToFolders`，使 VS 内构建与 `build_C8.bat` 行为一致（当前只有 6 个）。
  2. `build_C8.bat` 的模型复制改为按目录通配（已覆盖 `props/`、`zombie/`、`player*/`），新增模型目录时在此处登记。
- **验收**：清理 VS 生成的 `bin/Shaders` 后，仅用 VS 构建也能完整运行。
- **依赖**：M0-2
- **风险**：无

---

## 4. M1 — 随机种子与可复现（✅ 已完成）

**目标**：每局一个种子；同种子 + 同输入 = 同结果；种子可见、可复重开；仪式柱落位随种子变化而墓园布局不变。

### M1-1 模拟层种子化

- **目标**：`SurvivalGame` 的全部随机行为由一个可注入的种子决定。
- **改动点**：`SurvivalGame.h`（`mRng` 初始化、`SetSeed`/`GetSeed`）、`SurvivalGame.cpp:70`（构造函数）、`SurvivalGame.cpp:96`（`ResetRun`）、`SurvivalGame.cpp:1832`（`RandomRange`）
- **做法**：
  1. `SurvivalGame` 增加 `uint32_t mSeed` 与 `void SetSeed(uint32_t seed)` / `uint32_t GetSeed() const`。
  2. 构造函数不再用 `std::random_device`；`mRng` 由 `mSeed` 播种（默认给一个固定值，避免未设种子时行为不定）。
  3. **在 `ResetRun()` 开头**用 `mSeed` 重新播种 `mRng`（`ResetRun` 内 `ActivateEnemy` 会消耗随机数，播种必须在最前）。
  4. `RandomRange()` 保持单点实现，**禁止**在别处新增 `std::random_device` / `rand()` / `MathHelper::RandF`（渲染层纯视觉粒子可继续用非种子随机，见 M1-5）。
  5. 新增 `EventType::SeedChanged`（可选）供 UI 刷新。
- **验收**：`--selftest` 下同种子两次运行 `StateHash` 一致（配合 M1-2）；不同种子统计不同。
- **依赖**：M0-3
- **风险**：遗漏随机调用点 → 在 `SurvivalGame.cpp` 全文 grep `RandomRange|mRng|random` 逐一确认；`std::uniform_real_distribution` 在同一编译器/标准库下可复现，跨版本不保证（可接受，文档注明）

### M1-2 固定步长模拟（复现前提）

- **目标**：消除帧率对模拟结果的影响，使「同种子」真正可复现。
- **改动点**：`SurvivalGame.h/.cpp`（`Update` 拆为 `Step(dt)` + 累加器）、`LitShapesApp.cpp:255`（`Update` 调用处）
- **做法**：
  1. `SurvivalGame` 新增 `void Step(float fixedDt)`（当前 `Update` 的全部逻辑）与 `void Advance(float frameDt)`：
     ```cpp
     void Advance(float frameDt) {
         mAccumulator += std::min(frameDt, 0.05f);
         int steps = 0;
         while (mAccumulator >= FixedDt && steps < MaxSubSteps) {
             Step(FixedDt); mAccumulator -= FixedDt; ++steps;
         }
         if (steps == MaxSubSteps) mAccumulator = 0.0f; // 丢弃积压，避免死亡螺旋
     }
     ```
  2. `FixedDt = 1.0f / 120.0f`，`MaxSubSteps = 8`（0.05s 上限对应 6 步，留余量）。
  3. **输入边沿**（dash/melee/bolt 请求）只在第一个子步消费，避免一次按键触发多次。
  4. **事件缓冲**：`Step` 会 `mEventCount = 0`（`SurvivalGame.cpp:220`），多次子步会丢事件 → 改为事件在 `Advance` 开头统一清空、子步内只追加；`MaxEvents` 从 48 提到 128（配合后续新增事件类型）。
  5. 渲染层每帧仍只读一次状态。
     - **插值不能无条件跳过**：`FixedDt = 1/120` 只在 60Hz（每帧恰好 2 步）与 120Hz（每帧 1 步）下天然平滑。在 144Hz / 165Hz / 240Hz 显示器上，步数会在 0/1/2 之间跳变，产生 24–45Hz 的拍频抖动，**这是必然现象而非「若出现」**。D6 只约束了帧率，没有约束显示器刷新率。
     - **推荐做法**：M1-2 一并实现插值。`Fireball` 与 `Bolt` 已有 `PrevX` / `PrevZ` 字段（`SurvivalGame.h:142-143,157-158`），可直接复用；`Player` / `Enemy` / `Zombie` 需补 `PrevX` / `PrevZ`（在 `Step` 开头写入）。渲染层按 `alpha = mAccumulator / FixedDt` 在 prev 与 current 之间插值位置。
     - 若为省工期决定跳过插值，**必须在 M1-2 验收中显式记录「仅在 60Hz 显示器上验证过」**，并在 144Hz 屏上确认抖动程度后决定是否补做——不允许把未验证的假设留到 M10。
- **验收**：
  - `--selftest` 在 `fixedDt` 固定时哈希稳定
  - **实机在 60Hz 与 144Hz 两种刷新率下**同种子同输入脚本的 `StateHash` 一致（插值只影响渲染，不影响模拟，故哈希必须一致）
  - 144Hz 下移动/冲刺/弹道**无可见抖动**（有插值时应满足；无插值时此条不成立）
  - 手感无明显变化
- **依赖**：M1-1
- **风险**：
  - 手感变化：当前 `Update` 内 `dt` 被 clamp 到 0.05（`SurvivalGame.cpp:219`），固定步长后单帧最多推进 8×(1/120)=0.067s，行为更稳定但需实机确认冲刺/近战节奏
  - 事件丢失是**必须**处理的正确性问题，不是可选优化
  - `MaxSubSteps = 8` 实际不可达：`Advance` 已把 `frameDt` clamp 到 0.05，对应 6 步，`steps == MaxSubSteps` 的丢弃分支是死代码（无害，但不要误以为它起了保护作用）
  - 补 `PrevX` / `PrevZ` 会改动 `Player` / `Enemy` / `Zombie` 结构，需与 M5-1 的 `ActorBase` 重构协调（见 M5-1）

### M1-3 仪式柱落位随种子变化

- **目标**：每局按种子重新生成仪式柱位置，墓园道具与静态碰撞体保持固定。
- **改动点**：`LitShapesApp.cpp:1306` `GeneratePylonSpots()`、`LitShapesApp.cpp:1399` `BuildPylons()`、`LitShapesApp.cpp:2264` `UpdatePylonVisuals()`
- **做法**：
  1. `GeneratePylonSpots(uint32_t seed)`：把 `std::mt19937 rng(20261202u)`（`LitShapesApp.cpp:1310`）改为 `std::mt19937 rng(seed)`；保留 96 次拒绝采样与黄金角回退（`LitShapesApp.cpp:1348-1393`）；`mStaticColliders` 避让逻辑不变（墓园固定，碰撞体不变）。
  2. **把落位从初始化期移到开局期**：新增 `LitShapesApp::RepositionPylons(uint32_t seed)`，在 `StartGame()` / `RestartGame()` 中调用；`BuildPylons()` 只建池、不再依赖最终位置。
  3. `RepositionPylons` 必须重写每个 `PylonActor` 中 `Parts`（模型色组）与 `Scorch` 的世界矩阵（当前只在 `BuildPylons()` 写一次，`UpdatePylonVisuals()` 只更新 `Crystal`/`Ring`）。
  4. `mGame.SetPylonSpots(mPylonSpots)` 从 `Initialize()`（`LitShapesApp.cpp:230`）移到开局路径。
  5. 存活仪式柱的碰撞由 `ResolveStaticColliders` / `IsBlockedAt` 遍历 `mPylons` 单独处理（`SurvivalGame.cpp:1669,1691`），**无需**改 `mStaticColliders`。
- **验收**：不同种子开局，仪式柱位置不同且都满足「半径 32–58m、彼此 ≥20m、距碰撞体 ≥4m」；同种子两次开局位置完全一致；小地图菱形位置正确；被摧毁的柱子焦痕位置正确。
- **依赖**：M1-1
- **风险**：漏更新 `Parts`/`Scorch` 世界矩阵会导致模型留在旧位置 → 验收时逐根目视确认

### M1-4 种子 UI 与同种子重开

- **目标**：种子可见、可复重开。
- **改动点**：`LitShapesApp.cpp:2667` `UpdateImgui()`（HUD / Ready / 结算分支）、`LitShapesApp.cpp:3056` `StartGame()`、`LitShapesApp.cpp:3098` `RestartGame()`、`LitShapesApp.cpp:3200` `PollHotkeys()`
- **做法**：
  1. `LitShapesApp` 增加 `uint32_t mCurrentSeed`、`uint32_t mNextSeed`（待用）。
  2. **新开局**：`StartGame()` / 从菜单开始时用 `mNextSeed`（由 `std::random_device` 或时间生成，仅此一处允许非确定性），`mGame.SetSeed(mNextSeed)` 后 `ResetRun()`。
  3. **同种子重开**：结算/暂停界面新增 `RETRY SAME SEED (T)`（`PollHotkeys` 增加 `T` 边沿检测，沿用 `GetAsyncKeyState` 模式以兼容中文输入法）；`RestartGame()` 保持 `mGame.SetSeed(mCurrentSeed)`。
  4. **新种子重开**：`R` / `SPACE` 走新种子（与现状按键语义一致，但改为换种子）；`M` 回菜单。
  5. HUD 增加 `SEED  %08X`；结算界面显示 `SEED` 并提示 `T` 同种子重开。
  6. 复用现有边沿检测与「同一帧点击不触发近战」的既有处理（`LitShapesApp.cpp:3079-3080`）。
- **验收**：HUD/结算显示种子；`T` 重开种子不变且仪式柱位置不变；`R`/`SPACE` 重开种子变化。
- **依赖**：M1-3
- **风险**：按键语义变更需在 README 操作表同步；确认 `T` 不与现有热键冲突（现有：Space/R/P/Shift/M/J/K/LMB/RMB/F1/Esc）

### M1-5 渲染层随机的边界

- **目标**：明确哪些随机不影响玩法，避免误把视觉随机纳入种子。
- **改动点**：`LitShapesApp.cpp`（`EmitBurst` / `UpdateTrailParticles` 中的 `MathHelper::RandF`）
- **做法**：保持视觉粒子使用非种子随机（`LitShapesApp.cpp:2354-2369` 等），在代码注释与文档中标注「视觉随机，不影响模拟」。
- **验收**：`--selftest` 的 `StateHash` 不受渲染层影响（本就无关，确认即可）。
- **依赖**：无
- **风险**：无

### M1-6 最佳成绩版本化与重置（D3）

- **目标**：新规则下作废旧记录。
- **改动点**：`LitShapesApp.cpp:3489` `LoadBestScore()`、`LitShapesApp.cpp:3528` `SaveBestScore()`、`LitShapesApp.cpp:3549` `CommitBestScore()`、`LitShapesApp.cpp:3560` `CommitVictoryRecord()`
- **做法**：
  1. `best_score.txt` 首行写入版本标记（如 `v2`），其后为三档 `score time`。
  2. `LoadBestScore()` 读到旧格式（无版本行 / 3 值 / 单值）时**全部置 0 并立即重写**，不再迁移旧分数。
     - **实现注意**：现有解析是 `while (fin >> value)` 读 int（`LitShapesApp.cpp:3494`）。首行写 `v2` 会让流在第一个 token 上进 failbit、`values` 变空，与「文件不存在」无法区分。必须改成先 `std::getline` 读首行判版本、再按版本分支解析数值，不能沿用现有循环。
  3. 保留三档难度各自记录最佳分数与最佳通关时间的结构；后续 M6/M7 的新分数构成在文档中说明。
- **验收**：删除或保留旧 `best_score.txt` 启动后三档记录均为 0；新记录可正常保存与读取；**版本行存在时能被正确识别**（不是被当成空文件）。
- **依赖**：无
- **风险**：无

---

## 5. M2 — HDR 离屏链 + Bloom + 色调映射（✅ 已完成）

**目标**：场景渲染到 HDR 离屏目标，经过亮部提取与多级模糊的 Bloom，再色调映射回后缓冲；ImGui 仍在后缓冲上绘制。

### M2-1 HDR 离屏渲染目标

- **改动点**：`LitShapesApp.h`（新增资源成员）、`LitShapesApp.cpp:239` `CreateRtvAndDsvDescriptorHeaps()`、`LitShapesApp.cpp:245` `OnResize()`、`LitShapesApp.cpp:801` `BuildPSOs()`
- **做法**：
  1. 新增 `DXGI_FORMAT_R16G16B16A16_FLOAT` 的场景颜色目标（`mSceneColor`）+ 深度沿用现有 `mDepthStencilBuffer`。
  2. RTV 堆容量从 `SwapChainBufferCount` 扩到 `SwapChainBufferCount + 1 + BloomLevels`（Bloom 链各级的 RTV）。
  3. 场景颜色目标同时建 SRV（走 `CbvSrvUavHeap::NextFreeIndex()` 拿 bindless index）供后处理读取。
  4. `OnResize()` 中重建离屏资源并释放旧 bindless index（`CbvSrvUavHeap::ReleaseIndex`）。
  5. **所有场景 PSO 的 `RTVFormats[0]` 改为 HDR 格式**：`opaque`、`skinned`、`opaque_instanced`、`fx_opaque`、`fx_additive`、`fx_sky`（`LitShapesApp.cpp:801-876`）。ImGui 的 PSO 由 `InitImgui` 以 back buffer 格式创建，保持不变。
- **验收**：场景渲染到 HDR 目标后仍能正确显示（先做「直通」合成，不加 Bloom/色调映射也应画面正常）。
- **依赖**：M0-4
- **风险**：PSO 与 RTV 格式不匹配会在调试层报错；`OnResize` 遗漏重建会导致拉伸或崩溃

### M2-2 后处理链（Bloom + 色调映射）

- **改动点**：新增 `Common/PostProcess.h/.cpp`（D15 允许）、新增 `Shaders/PostProcess.hlsl`、`LitShapesApp.cpp:319` `Draw()`
- **做法**：
  1. `Common/PostProcess` 封装：HDR 场景目标、Bloom mip 链（半分辨率起步，5 级）、全屏三角形、专用 root signature 与 PSO、resize 重建。
  2. `Shaders/PostProcess.hlsl` 提供入口：
     - `VS` 全屏三角形（`SV_VertexID` 生成，无需 VB）
     - `PSPrefilter`：亮度阈值提取 + 13-tap/4-tap 降采样（带 Karis 平均抑制闪烁）
     - `PSDownsample`：逐级降采样
     - `PSUpsample`：逐级升采样并累加（tent filter）
     - `PSComposite`：场景 + Bloom × 强度 → 曝光 → ACES 近似色调映射 → sRGB/后缓冲
  3. 采样器用 `SamplerHeap` 的 `SAM_LINEAR_CLAMP`（`SharedTypes.h:40`），后处理 PSO 需同时绑定 sampler heap。
  4. `Draw()` 顺序改为：
     ```
     阴影通道（M3）→ 场景渲染到 mSceneColor → Bloom 链 → Composite 到 CurrentBackBuffer → ImGui
     ```
  5. 后处理参数（阈值、Bloom 强度、曝光）走一个小的 `PostProcessCB`（可用 `SharedTypes.h` 中现有 `BlurDispatchCB` 或新增结构；新增需同步两端）。
  6. 曝光随昼夜变化：白天与夜晚目标曝光不同（当前 `UpdateMainPassCB()` 已有 daylight/dusk 插值，`LitShapesApp.cpp:594-611`），在 `UpdateMainPassCB` 旁计算并写入。
- **验收**：
  - 启动后画面无过曝/欠曝；白天、夜晚、黄昏三个时段观感合理
  - 火球、魂火、蓄力球、眼睛、天穹日/月盘有明显辉光
  - 1080p 中端卡 60fps（D6）
  - 调试层无报错
- **依赖**：M2-1
- **风险**：
  - 当前特效亮度是按 LDR 调的（`GameFX.hlsl` 各分支直接输出 1.0–2.0 量级），HDR 下会过曝 → 需给 `GameFX.hlsl` 各 `FX_*` 分支加 HDR 强度系数并逐个调参
  - 天穹 `FX_SKY`（`GameFX.hlsl:106-149`）在 HDR 下亮度需重新标定
  - 加法混合在 HDR 下的叠加速度与 LDR 不同，观感需重调
  - 建议先加「Bloom 强度 = 0」的开关，便于对比基线

### M2-3 调试开关与质量档

- **改动点**：`LitShapesApp.cpp:2667` `UpdateImgui()`（F1 调试面板）
- **做法**：F1 面板增加 Bloom 开关、阈值/强度/曝光滑条、阴影开关（M3），便于调参与性能排查。
- **验收**：面板可实时调节并立即生效。
- **依赖**：M2-2
- **风险**：无

---

## 6. M3 — 方向光阴影贴图 + PCF（✅ 已完成）

**目标**：太阳/月亮方向光投下阴影；单张 2048 阴影贴图跟随玩家；PCF 软化；不引入 CSM。

### M3-1 阴影贴图资源与 depth-only 通道

- **改动点**：`LitShapesApp.h`、`LitShapesApp.cpp:239`、`LitShapesApp.cpp:801` `BuildPSOs()`、新增 `Shaders/ShadowDepth.hlsl`
- **做法**：
  1. 新增 `DXGI_FORMAT_D32_FLOAT`（或 `D24_UNORM_S8_UINT`）阴影贴图 `2048×2048`（D6），DSV 堆扩容 1 个槽位；同时建 SRV 拿 bindless index，写入 `PerPassCB::gSunShadowMapIndex`（字段已存在，`SharedTypes.h:114`）。
  2. 新增 `Shaders/ShadowDepth.hlsl`，depth-only VS，支持三个变体：普通、`SKINNED`、`DRAW_INSTANCED`（复用 `Common.hlsl` 的 `ApplySkinningShadows`，`Common.hlsl:141`）。**不要**直接用现有 `Shaders/Shadows.hlsl`（它依赖 `TEXCOORD` / `gTexTransform`，与本项目输入布局不符）。
  3. 新增 PSO：`shadow_opaque`、`shadow_skinned`、`shadow_instanced`，`RTVFormats[0] = DXGI_FORMAT_UNKNOWN`（参考 `Common/PsoLib.cpp:163`），无 PS（或空 PS），开深度写入；`shadow_instanced` 的 VS 读 `gInstanceData`。
  4. 阴影 pass 需在 `Draw()` 中**绑定 sampler heap**（当前只绑 CbvSrvUav，`LitShapesApp.cpp:330-331`）。
  5. **本任务完成后**才可删除 `Common/PsoLib.*`（M0-2 因本任务需要它作参考而推迟）。删除后同步清理 `LitShapes.vcxproj` 与 `.vcxproj.filters`。
- **验收**：阴影贴图可渲染（可用调试视图或 `gDebugTexIndex` 输出验证）；`PsoLib.*` 已删除且构建通过。
- **依赖**：M2-1（PSO 格式已统一改造）
- **风险**：depth-only PSO 的输入布局必须与各层一致（普通 4 元素 / 蒙皮 4 元素）

### M3-2 阴影矩阵与投影

- **改动点**：`LitShapesApp.cpp:568` `UpdateMainPassCB()`、`LitShapesApp.cpp:319` `Draw()`
- **做法**：
  1. 光源方向复用现有 `toLight`（`LitShapesApp.cpp:603-606`）：白天太阳、夜晚镜像月亮。
  2. 构建以玩家为中心的正交视锥：覆盖半径约 40m（近处 2048 贴图 → ~4cm/texel），远平面足够覆盖场景高度；`gShadowTransform` 写入 `PerPassCB`（字段已存在，`SharedTypes.h:88`）。
  3. 为减少阴影边缘抖动（shimmering），对阴影视锥中心做纹素对齐（snap to texel grid）。
  4. 阴影 pass 绘制顺序：Opaque → Skinned → 骷髅实例（`DrawSkullInstances`）；特效层（`FxOpaque` / `FxAdditive` / `Sky`）**不**投影。
  5. 阴影 pass 用独立的 `PerPassCB`（阴影矩阵的 viewProj）——当前 `FrameResource` 只有 1 个 `PassCB`（`BuildFrameResources()` 的 `passCount = 1`，`LitShapesApp.cpp:880`）→ 扩为 2（`passCount = 2`），索引 1 给阴影 pass。
- **验收**：墓碑、树、陵墓、骑士、僵尸、骷髅在地面投下方向正确的阴影；昼夜切换时阴影方向随光源变化。
- **依赖**：M3-1
- **风险**：`passCount` 扩容需确认 `FrameResource` 与 `UpdateMainPassCB` 的写入索引；正交视锥尺寸需实机调

### M3-3 接收阴影（BasicLit）

- **改动点**：`Shaders/BasicLit.hlsl`（VS 输出 `ShadowPosH`、PS 调用 `CalcShadowFactor`）、`LitShapesApp.cpp:700-703`（`gShadowsEnabled`）
- **做法**：
  1. `VertexOut` 增加 `float4 ShadowPosH`；VS 中 `mul(posW, gShadowTransform)`。
  2. PS 中 `float3 shadow = float3(CalcShadowFactor(pin.ShadowPosH), 1, 1)`，改用 `ComputeLighting` 的 5 参重载（`LightingUtil.hlsl:126`）。
  3. 开启 `gShadowsEnabled`（`LitShapesApp.cpp:702` 当前写 0）。
  4. `SKINNED` / `DRAW_INSTANCED` 变体同样处理（同一 shader 的 `-D` 变体，注意 `#if` 分支）。
  5. 阴影只影响方向光（`ComputeLighting` 的 `shadowFactor[i]` 只作用于 dir light 索引），点光不受影响——符合预期。
- **验收**：受光物体在阴影中变暗；点光（魂火、火球）在阴影中仍照亮；阴影边缘有 PCF 软化。
- **依赖**：M3-2
- **风险**：
  - 阴影贴图覆盖范围外的区域必须视为「无阴影」，否则远处会出现黑块 → `CalcShadowFactor` 需加边界判断或用 clamp + 范围外返回 1
  - 白天半透明骷髅（alpha 0.35）是否投影需决策：**推荐投影**（简化，避免阴影 pass 输出 alpha），如需淡出阴影再单独处理
  - 夜晚点光为主时方向光阴影可能过暗 → 调 `lightStrength`（`LitShapesApp.cpp:608`）与阴影强度

---

## 7. M4 — 战斗基础：格挡/弹反 + 魂火大招（✅ 已完成）

**目标**：给骑士加两个新动作，且不改动现有数值曲线（D12）。

### M4-1 格挡与火球弹反

- **目标**：朝火球方向举剑格挡；成功则抵消伤害并把火球弹回给发射者。
- **改动点**：`SurvivalGame.h/.cpp`（玩家状态、输入、`UpdateFireballs`）、`LitShapesApp.cpp`（输入、渲染池、事件演出）、`Shaders/GameFX.hlsl`（新 `FX_*` 分支）
- **做法**：
  1. **模拟层**（`SurvivalGame`）：
     - `Player` 增加 `float BlockTime`（格挡持续）、`float BlockCooldown`、`bool Blocking`。
     - `Update()` 增加 `blockHeld`（按住型，非边沿）参数；格挡期间玩家移动速度 ×0.45（常量集中到 `SurvivalGame.h`）。
     - 格挡判定：火球进入玩家 `BlockRadius`（约 1.6m）且火球来向与玩家朝向夹角在 ±60° 内 → 视为格挡成功。
     - **弹反**：格挡成功时火球反向（指向 `Fireball::Owner` 敌人当前位置），速度 ×1.3，标记 `Reflected = true`；`Reflected` 火球命中敌人造成 1 点伤害并击杀/计分（复用 `KillSkull`）。
     - **完美格挡**：格挡开启后 0.18s 内成功 → 额外奖励（不消耗格挡冷却 + 魂火槽 +1 段，见 M4-2）。
     - 格挡有冷却（如 0.9s）与最短持续时间；格挡不能抵消僵尸接触伤害与墓卫冲锋（需在各自逻辑中明确）。
     - 新增事件：`BlockStarted`、`BlockSuccess`、`PerfectBlock`、`FireballReflected`。
  2. **输入**：`LitShapesApp.cpp:255` `Update()` 中新增 `Q` 或鼠标中键（`PollHotkeys`/`GetAsyncKeyState` 模式）；需在 README 操作表登记。
  3. **渲染**：新增格挡护盾特效（`FX_SHIELD` 分支，扇形/弧形加法特效）、弹反成功闪光；沿用固定池模式（`BuildEffectRenderPool()`）。
  4. **音频**：`ProceduralAudio` 新增格挡音、完美格挡音、弹反音。
- **验收**：
  - 按住格挡时正面火球被弹回并可击杀发射者；侧面/背后火球仍命中
  - 完美格挡有明确反馈且不进入冷却
  - 格挡不影响僵尸接触伤害
  - `--selftest` 通过；同种子可复现
- **依赖**：M1-2, M0-3
- **风险**：
  - 弹反直接克制「绕圈跑」问题，但 D12 决定本轮不动难度曲线 → 弹反是**新增**能力，不改现有数值；需注意它会让游戏变简单，属于预期
  - 火球池 `MaxFireballs=12` 与 `MaxActiveFireballs` 上限需允许反射火球存在（反射火球不计入敌方上限）

### M4-2 魂火大招 / 终结技

- **目标**：击杀与完美格挡积累魂火槽，满槽释放大招。
- **改动点**：`SurvivalGame.h/.cpp`、`LitShapesApp.cpp`（HUD、演出）、`Shaders/GameFX.hlsl`
- **做法**：
  1. **模拟层**：`Player` 增加 `float SoulMeter`（0–1，或分 3 段）；击杀骷髅/僵尸、完美格挡、摧毁仪式柱均增加；`TryUltimate()` 在 `SoulMeter >= 1` 时可用。
  2. **大招效果**（建议初版）：以玩家为中心半径 9m 的魂火爆发，对范围内全部敌人造成 2 点伤害并击退，清除范围内敌方火球，给予 0.6s 无敌。数值集中在 `SurvivalGame.h`。
  3. 新增事件：`UltimateCast`、`UltimateHit`。
  4. **输入**：`E` 或 `F`（边沿检测）。
  5. **渲染**：新增 `FX_NOVA`（地面环形爆发）特效 + 大量魂火拖尾（复用 `EmitBurst` 与 `soulTrail` 材质，`LitShapesApp.cpp:2337`）+ 镜头冲击（`AddCameraShake`）+ FOV kick。
  6. **HUD**：魂火槽进度条（`UpdateImgui` HUD 分支，`LitShapesApp.cpp:2700`）。
  7. **音频**：大招释放音。
- **验收**：魂火槽累积可见；满槽按键释放；范围内敌人受伤/死亡、敌方火球被清除；`--selftest` 可复现。
- **依赖**：M4-1
- **风险**：大招会显著降低后期压力 → 属新增能力，不改现有曲线（D12）

---

## 8. M5 — 新敌人：墓卫、巫妖 + AI 改进（✅ 已完成；实现细节见 0.3）

**目标**：增加两种行为截然不同的敌人；改进 AI 但不改现有骷髅/僵尸数值。

### M5-1 敌人数据模型扩展

- **目标**：为新敌人提供结构与池，同时不破坏现有 `Enemy` / `Zombie` 逻辑。
- **改动点**：`SurvivalGame.h`（新结构与常量）、`SurvivalGame.cpp`
- **做法**：
  1. 新增 `enum class EnemyKind { Skull, Warden, Lich, Boss }`。
  2. 抽取 `struct ActorBase { bool Active; float X, Z, VelX, VelZ, Yaw; int Health; float HitFlash; }`，让 `Enemy` / `Zombie` / 新敌人共享（**注意**：这是结构性重构，需与 M9 协调，且必须保证现有行为不变——用 `--selftest` 的 `StateHash` 与 M0-1 基线对比验证）。
     - 与 M1-2 的插值字段协调：若 M1-2 已给 `Player` / `Enemy` / `Zombie` 补了 `PrevX` / `PrevZ`，`ActorBase` 应一并包含，避免二次改结构。
  3. 新增池：`std::array<Warden, MaxWardens>`（`MaxWardens = 3`）、`std::array<Lich, MaxLiches>`（`MaxLiches = 2`）。
  4. 伤害/击退/碰撞辅助函数参数化为「敌人引用」，供新敌人复用（当前 `TryMelee` / `UpdateBolts` 内联了骷髅与僵尸两段循环，`SurvivalGame.cpp:1201-1243,1335-1365` → 抽出 `DamageEnemyAt` 之类的统一入口）。
  5. `Difficulty` 增加 `WardenCount` / `LichCount`（**新增字段，不改现有字段数值**，D12）；在 `DifficultyAt()` 中按现有分档时间点插入（建议：45s 起 1 只墓卫，75s 起 1 只巫妖，105s 起各 2 只；最终数值需实机调）。
- **验收**：
  - **现有骷髅/僵尸行为与 M0-1 基线完全一致：同一组种子下 `StateHash` 逐位相同**（本任务是纯重构，hash 不允许有任何差异）
  - 新池存在且为空时不影响任何逻辑
- **依赖**：M1-2, M0-3
- **风险**：重构引入回归 → 必须用 `--selftest` 做行为等价验证。**注意与 M5-4 的边界**：M5-4 会故意改变 AI 行为，届时 `StateHash` 允许且必然变化；行为等价断言只适用于 M5-1，不得套用到 M5-4（见 M9-3）

### M5-2 墓卫（冲锋近战）

- **改动点**：`SurvivalGame.h/.cpp`（`Warden` 结构与 `UpdateWardens`）、`LitShapesApp.cpp`（渲染池与视觉）
- **模型已就绪**：`Models/warden/manifest.txt` + `warden_00..04.txt`（3.66 m，5 色组，1234 三角面），发光组为 `warden_03.txt`（rune）— 详见 M8-1
- **做法**：
  1. **行为状态机**：`Spawning` → `Stalk`（保持 6–9m，缓慢逼近）→ `Windup`（0.7s，地面出现冲锋路径预警条）→ `Charge`（直线冲刺 16 m/s，最长 0.9s）→ `Recover`（1.2s 硬直，可被输出）。
  2. 冲锋命中玩家：1 点伤害 + 强击退（沿冲锋方向）；冲锋撞到静态碰撞体则提前结束并进入更长硬直（可利用地形）。
  3. HP 4（可被近战/魂火弹/弹反击杀）；死亡给 +80 分。
  4. 新增事件：`WardenWindup`、`WardenCharge`、`WardenHit`、`WardenKilled`。
  5. **渲染**：独立 `WardenActor` 池（模型色组 + 眼睛 + 冲锋预警条 `FX_TELEGRAPH` 变体）；沿用 `BuildZombies()` / `UpdateZombieVisuals()` 的模式。
  6. 补员：新敌人死亡同样进入 `mReinforceTimer`（复用现有补员逻辑，`SurvivalGame.cpp:661`）。
- **验收**：墓卫会预警后冲锋；侧移或格挡可规避；撞墙会硬直；可被击杀并计分。
- **依赖**：M5-1；M8-1 ✅ 已完成
- **风险**：冲锋路径需要与 `ResolveStaticColliders` 交互；墓卫与玩家互相推挤规则需明确（建议冲锋中不推玩家，仅伤害）

### M5-3 巫妖 / 术士（区域控制）

- **改动点**：`SurvivalGame.h/.cpp`（`Lich` 结构与 `UpdateLiches`）、`LitShapesApp.cpp`、`Shaders/GameFX.hlsl`（新 `FX_HEX` / 减速法阵）
- **模型已就绪**：`Models/lich/manifest.txt` + `lich_00..04.txt`（身体 2.27 m / 法杖头 2.66 m，5 色组，1024 三角面），发光组为 `lich_03.txt`（rune：眼窝、法球、贴地符文环）；悬浮高度由渲染层偏移实现 — 详见 M8-2
- **做法**：
  1. **行为**：保持 14–20m 距离（远离玩家，被逼近时后撤，移速较慢）；每 4.5s 在玩家当前位置（带提前量）召唤一个**诅咒法阵**：1.4s 预警后生效，持续 4s，范围内玩家移速 ×0.55 且无法冲刺；法阵不造成伤害（区域控制）。
  2. 每 9s 额外发射一枚**鬼火弹**（慢速 7 m/s、可被格挡弹反）。
  3. HP 3；死亡 +100 分。
  4. 新增事件：`LichCast`、`HexSpawned`、`HexExpired`、`LichKilled`。
  5. **渲染**：法阵池（`FX_HEX` 分支，地面加法特效）；鬼火弹复用火球池或新增独立池（建议独立池，避免与敌方火球上限混淆）。
- **验收**：法阵有预警、效果符合描述；巫妖会主动保持距离；可被击杀。
- **依赖**：M5-1；M8-2 ✅ 已完成
- **风险**：减速 + 骷髅火球的组合可能过强 → 数值需实机调，且不改动现有曲线（D12）

### M5-4 敌人 AI 改进

- **目标**：在不改数值的前提下让敌人更聪明。
- **改动点**：`SurvivalGame.cpp`（`UpdateEnemies`、`UpdateZombies`、`ResolveBodySeparation`、`ResolveStaticColliders`）
- **做法**：
  1. **绕障引导**：当前是推出式滑移（`SurvivalGame.cpp:1639`），敌人会贴着大型道具边缘卡住 → 加「切向绕行」：当目标方向被碰撞体阻挡时，沿碰撞体切线方向偏转（steering），而非仅推出。
  2. **侧翼包抄**：编队角度（`mFormationAngle`，`SurvivalGame.cpp:230`）改为随玩家移动方向自适应，让骷髅分布在玩家前进方向两侧而非正前方。
  3. **远程保持距离**：骷髅在玩家逼近到 <6m 时后撤（当前编队半径 12–14m 固定，`SurvivalGame.cpp:859`）。
  4. **僵尸围堵**：多只僵尸时分配不同接近角（当前各自追踪 + 摆动，`UpdateZombies`），避免排成一列。
  5. **不改动**：`DifficultyAt()` 的任何数值、蓄力时间、火球速度、瞄准提前量、僵尸速度（D11/D12）。
- **验收**：
  - 敌人不再长时间卡在陵墓/栅栏边缘；骷髅会主动拉开距离；僵尸从多方向接近
  - `--selftest` 可复现（**同种子两次运行 hash 一致**；但与 M5-1 之前的基线 hash **不同**，这是预期结果）
  - **三档难度实机仍可玩**：给出判定方式而非主观感受——例如「Standard 档下 60s 内不死」且「同种子 autoPlay 的存活时间变化不超过 ±X%」（阈值在实机调参后回填）
- **依赖**：M5-1
- **风险**：AI 改动会实际改变难度 → 必须实机验证三档难度仍可玩；若难度明显上升，需回退部分 AI 行为而不是改数值（保持 D12）。**注意 D12 的张力**：D12 写「保留现有曲线，仅插入新内容」，但「侧翼包抄」「远程保持距离」「僵尸围堵」实质上都是在提高现有敌人的压迫感。R8 已登记此风险；本任务的验收必须给出可量化判据，否则无法判断「是否需要回退」。

---

## 9. M6 — 掉落货币 + 破柱强化商店（✅ 已完成；实现细节见 0.4）

### M6-1 掉落物与拾取

- **改动点**：`SurvivalGame.h/.cpp`（`Pickup` 池、`UpdatePickups`、击杀掉落）、`LitShapesApp.cpp`（渲染池、HUD）、`Shaders/GameFX.hlsl`
- **做法**：
  1. 新增 `std::array<Pickup, MaxPickups>`（`MaxPickups = 24`）：`{Active, X, Z, Kind, Age}`；`Kind = SoulShard`（货币）。
  2. 击杀骷髅/僵尸/墓卫/巫妖时在原地掉落 1–3 枚魂火碎片（数量按敌人类型，集中在 `SurvivalGame.h`）。
  3. 拾取：玩家进入 1.4m 自动拾取；4m 内磁吸加速；10s 未拾取消失（闪烁提示）。
  4. 玩家货币 `mShards`；新增事件 `PickupCollected`、`PickupExpired`。
  5. **渲染**：碎片池（小球 + `FX_EYE` 类发光），沿用 `BuildEffectRenderPool()` 模式。
  6. **HUD**：`SHARDS  n`。
- **验收**：击杀掉碎片、可拾取、计数正确、超时消失；`--selftest` 可复现。
- **依赖**：M1-2, M5-1
- **风险**：掉落物与敌人/碰撞体的交互（碎片不应被推出世界边界外）

### M6-2 破柱强化商店（三选一购买）

- **改动点**：`SurvivalGame.h/.cpp`（`GamePhase::Choosing`、强化列表与应用）、`LitShapesApp.cpp`（商店 UI、输入、暂停处理）
- **做法**：
  1. **状态：复用 `GamePhase`，不新增 `RunState`**（与 M7-1 保持同一套机制）。
     - **理由**：`RunState` 在渲染层有 30+ 处比较（`LitShapesApp.cpp:66-70,281,288,409,1733,1895,2410,2691,2733-2734,2808,2848,2874,2899,3024-3027,3035,3058,3100-3102,3141-3143,3174,3184,3194-3196,3210-3235,3243`），新增枚举值会波及全部判断点；M7-1 已明确为规避此问题改用 `GamePhase`，商店应遵循同一决策。
     - `RunState` 保持 `Playing`，`GamePhase` 置 `Choosing` → 模拟在 `Update()` 开头提前返回（计时、昼夜、补员全部冻结），渲染层状态判断零改动。
     - **事件派发必须单独处理**：`LitShapesApp.cpp:281-286` 把 `mGame.Update()` 与 `ProcessGameEvents()` 一起门控在 `state == Playing` 内。若商店期间 `Update()` 提前返回，`UpgradeOffered` / `UpgradePurchased` 事件仍需送达 UI。做法：`Update()` 在 `GamePhase::Choosing` 下**只推进事件队列、不推进模拟**（`mSurvivalTime` / `mDayTime` / 各 `Update*` 全部跳过），使 `ProcessGameEvents()` 照常运行。
  2. **强化池**（每项有等级上限，价格递增）：
     - 锋刃：近战伤害 +1（每级）
     - 广域：近战范围 +0.4m / 扇形 +10°
     - 魂火：魂火弹冷却 −15%
     - 疾步：冲刺冷却 −20%
     - 坚韧：生命上限 +1 并回 1 血
     - 聚魂：魂火槽获取 +30%
     - 铁壁：格挡冷却 −25% / 完美格挡窗口 +0.05s
  3. 每次随机抽 3 个（用**种子化**随机，`RandomRange`）不重复的选项；玩家用碎片购买，可买多个直到碎片不足；`1`/`2`/`3` 键或鼠标点击购买，`Space`/`Enter` 继续。
  4. 强化数值集中在 `SurvivalGame.h` 的 `struct Upgrades`；应用时直接改玩家/常量派生值（**不改 `DifficultyAt()`**）。
  5. 新增事件：`UpgradeOffered`、`UpgradePurchased`、`UpgradeSkipped`。
  6. **UI**：ImGui 面板（`UpdateImgui` 新分支），显示三个选项名称/效果/价格/当前等级与碎片数。
- **验收**：破柱后弹出商店、模拟冻结（`mSurvivalTime` 与 `mDayTime` 在商店期间不变）；购买后效果立即生效；碎片不足不可买；同种子抽到的选项一致；**商店期间 `ProcessGameEvents()` 仍能收到商店事件**。
- **依赖**：M6-1, M4-1, M4-2
- **风险**：
  - 商店期间的鼠标捕获/可见性需切换（参考 `SetMouseLookEnabled`，`LitShapesApp.cpp:3268`）
  - 强化叠加会显著改变难度 → 属新增成长系统，符合 D10
  - 「全部摧毁」分支不进商店、改入 Boss 战（M7），两个任务共用同一处 `UpdatePylons()` 逻辑，注意不要各改一半

---

## 10. M7 — 终局 Boss（✅ 已完成；实现细节见 0.4）

**目标**：摧毁全部仪式柱后不再直接胜利，而是开启 Boss 战；击败 Boss 才 Victory。

### M7-1 Boss 战阶段

- **改动点**：`SurvivalGame.h/.cpp`（`GamePhase`、Boss 结构与 `UpdateBoss`）、`LitShapesApp.cpp`、`Shaders/GameFX.hlsl`
- **做法**：
  1. 新增 `enum class GamePhase { Purify, Choosing, BossIntro, BossFight, Done }`（**不新增 `RunState`**，避免改动 `LitShapesApp` 中大量状态判断）。
     - `Choosing` 由 M6-2 引入（商店），本任务只扩展 Boss 相关阶段；**M6-2 与 M7-1 共用同一个 `GamePhase` 枚举，两者需协调定义顺序**。
  2. `UpdatePylons()`（`SurvivalGame.cpp:1422-1428`）中「全部摧毁」分支改为：进入 `BossIntro`（1.5s 演出：清场、镜头聚焦、地面裂开）→ `BossFight`，**不再**直接 `mState = Victory`。同时该分支需跳过 M6-2 的商店逻辑。
  3. Boss 在竞技场中心（仪式环内）升起；Boss 战期间：普通骷髅/僵尸补员停止（`SpawnReinforcements` 在 `BossFight` 阶段跳过），场上残余敌人被清除。
  4. Boss 战开始时玩家回 1 血（可选，需确认，见第 11 章）。
  5. 新增事件：`BossSpawned`、`BossPhaseChanged`、`BossDefeated`。
- **验收**：破完所有柱后进入 Boss 战而非胜利；击败 Boss 才 Victory 并记录通关时间。
- **依赖**：M5-1, M6-2
- **风险**：Boss 战时长会显著拉长单局；通关时间记录（`CommitVictoryRecord`，`LitShapesApp.cpp:3560`）语义变为「破柱 + Boss」总时长

### M7-2 Boss 行为与阶段

- **改动点**：`SurvivalGame.cpp`
- **做法**：
  1. Boss：`HP 30`（可被近战/魂火弹/弹反伤害）；三个阶段按血量切换（100–66% / 66–33% / 33–0%）。
  2. **技能组**（复用现有机制，避免重复造轮子）：
     - 环形弹幕：8–12 枚火球呈环状扩散（阶段越高越密）
     - 瞄准三连发：带提前量的三发火球
     - 召唤：从地里召出 2 只僵尸（阶段 2+）
     - 诅咒法阵：复用巫妖的 `Hex`（阶段 2+）
     - 冲撞：复用墓卫的冲锋（阶段 3）
     - 蓄力大招：长时间预警后的大范围爆炸，可用冲刺 i-frames 或格挡规避（阶段 3）
  3. 每个技能都有明确的地面预警（复用 `FX_TELEGRAPH` 与新 `FX_*` 分支）。
  4. Boss 死亡：+2000 分，进入 `RunState::Victory`。
- **验收**：三个阶段技能可区分；所有技能都有可读预警；可被击败；`--selftest` 可复现。
- **依赖**：M7-1, M5-2, M5-3
- **风险**：技能数量多导致实现与调参成本高 → 建议按阶段增量实现，先做阶段 1 技能验证流程

### M7-3 Boss 渲染与 HUD

- **改动点**：`LitShapesApp.cpp`（`BossActor`、Boss 血条）
- **模型已就绪**：`Models/boss/manifest.txt` + `boss_00..04.txt`（4.63 m 高 / 3.82 m 宽含骨翼，5 色组，2484 三角面），发光组为 `boss_03.txt`（core：胸腔核心 + 眼窝），阶段变色需渲染层改材质色 — 详见 M8-3
- **做法**：
  1. `BossActor`：模型色组 + 眼睛 + 阶段光效（颜色随阶段变化）+ 弱点/核心发光。
  2. HUD：屏幕顶部 Boss 血条与名称、阶段标记。
  3. 小地图：Boss 图标。
- **验收**：Boss 外观与普通敌人明显区分；血条随伤害变化；阶段切换有演出。
- **依赖**：M7-2；M8-3 ✅ 已完成
- **风险**：无

---

## 11. M8 — 美术资源制作（✅ M8-1/2/3/4/5 均已完成；模型源文件已入库）

**目标**：新敌人与 Boss 的 Blender 程序化模型；用 shader 内的程序化细节提升现有材质（不引入纹理）。

**当前状态**：M8-1 / M8-2 / M8-3 **已完成**（2026-12-04）；M8-4（程序化材质细节）**已完成**（2026-12-10）；M8-5 的 README 美术章节与模型提交仍待做。

### M8-1 墓卫模型 — ✅ 已完成

- **产出**：
  - 建模函数：`tools/blender_assets.py` → `build_warden(b)`，已注册进 `ASSETS['warden']`
  - GLB：`Models/src/blender/warden.glb`
  - 游戏格式：`Models/warden/manifest.txt` + `warden_00..04.txt`
  - 预览图：`.screenshots/blender_warden.png`
- **规格**：3.66 m 高（含戟），2.26 m 宽，1234 三角面，5 个色组
- **造型**：桶盔 + 侧向牛角、带尖刺的大肩甲、胸甲与腹甲、腿甲与膝刺、前后战袍与披风、右手竖握长戟（斧刃位于肩甲下方，避免穿模）
- **色组与用途**（`manifest.txt` 当前顺序）：

  | 文件 | 色组 | 颜色 (R G B) | 粗糙度 | 渲染建议 |
  |---|---|---|---|---|
  | `warden_00.txt` | armorDark | 0.095 0.100 0.115 | 0.62 | 受光 |
  | `warden_01.txt` | armor | 0.210 0.220 0.250 | 0.50 | 受光（金属高光） |
  | `warden_02.txt` | cloth | 0.300 0.065 0.060 | 0.90 | 受光 |
  | `warden_03.txt` | rune | 0.950 0.380 0.120 | 0.30 | **发光**（`FX_EYE` 类） |
  | `warden_04.txt` | weapon | 0.620 0.650 0.700 | 0.35 | 受光（金属高光） |

- **重新生成**：
  ```bat
  blender.exe --background --factory-startup --python tools/blender_assets.py -- ^
    --asset warden --out Models/src/blender --preview .screenshots
  python tools/glb_to_model.py Models/src/blender/warden.glb Models/warden --height 0 --prefix warden
  ```
- **渲染层接入（M5-2 待做）**：`d3dUtil::BuildTxtModelGeometrySet(device, batch, "Models/warden/manifest.txt", "wardenGeo")`；缺失时回退到盒/球拼装（沿用 `BuildZombies()` 的回退模式，`LitShapesApp.cpp:1545`）
- **依赖**：无
- **风险**：`manifest.txt` 的色组顺序由转换器按颜色合并决定，重新生成后可能变化 → 渲染层应按**颜色阈值**识别发光组（如亮度 > 0.8 且饱和度高），不要硬编码 index

### M8-2 巫妖模型 — ✅ 已完成

- **产出**：`build_lich(b)`、`Models/src/blender/lich.glb`、`Models/lich/manifest.txt` + `lich_00..04.txt`、`.screenshots/blender_lich.png`
- **规格**：身体约 2.27 m（法杖头到 2.66 m），1.34 m 宽，1024 三角面，5 个色组
- **造型**：尖底长袍（下摆收尖）+ 破布条、高领披肩、兜帽（后置，不遮挡骷髅脸）、骷髅脸与绿色眼窝、左手垂袖、右手前伸握法杖、法杖顶端环 + 发光法球、贴地符文环（6 枚菱形钉）
- **悬浮**：模型最低点落在 y = 0（下摆尖端），**悬浮高度由游戏侧偏移实现**（M5-3）
- **色组与用途**：

  | 文件 | 色组 | 颜色 (R G B) | 粗糙度 | 渲染建议 |
  |---|---|---|---|---|
  | `lich_00.txt` | robe | 0.130 0.100 0.170 | 0.92 | 受光 |
  | `lich_01.txt` | robeDark | 0.055 0.045 0.075 | 0.95 | 受光 |
  | `lich_02.txt` | bone | 0.550 0.520 0.420 | 0.78 | 受光 |
  | `lich_03.txt` | rune | 0.450 0.950 0.350 | 0.30 | **发光**（眼窝、法球、符文环） |
  | `lich_04.txt` | staff | 0.160 0.120 0.090 | 0.85 | 受光 |

- **重新生成**：同 M8-1，替换资产名与 `--prefix lich`
- **渲染层接入（M5-3 待做）**：同 M8-1 的加载方式；符文环可考虑用 `FX_TELEGRAPH` 之外的独立加法特效单独绘制，以便与地面预警区分
- **依赖**：无
- **风险**：同 M8-1 的色组顺序风险

### M8-3 Boss 模型 — ✅ 已完成

- **产出**：`build_boss(b)`、`Models/src/blender/boss.glb`、`Models/boss/manifest.txt` + `boss_00..04.txt`、`.screenshots/blender_boss.png`
- **规格**：4.63 m 高（含王冠尖刺），3.82 m 宽（含骨翼），2484 三角面，5 个色组
- **造型**：巨骸骨人形、脊柱 + 四道肋骨环、胸腔发光核心（带 4 枚环绕小球）、巨肩与肩刺、长臂 + 爪、头骨 + 下颌 + 眼窝、八尖金冠、背后四对放射状骨翼、前后披风与破布
- **色组与用途**：

  | 文件 | 色组 | 颜色 (R G B) | 粗糙度 | 渲染建议 |
  |---|---|---|---|---|
  | `boss_00.txt` | boneDark | 0.170 0.160 0.140 | 0.88 | 受光 |
  | `boss_01.txt` | bone | 0.520 0.490 0.400 | 0.78 | 受光 |
  | `boss_02.txt` | cloth | 0.110 0.050 0.090 | 0.94 | 受光 |
  | `boss_03.txt` | core | 0.950 0.160 0.300 | 0.25 | **发光**（胸腔核心 + 眼窝）；阶段变色由渲染层改材质色实现 |
  | `boss_04.txt` | crown | 0.620 0.470 0.180 | 0.40 | 受光（金属高光） |

- **重新生成**：同 M8-1，替换资产名与 `--prefix boss`
- **渲染层接入（M7-3 待做）**：同 M8-1；核心发光组需支持按阶段切换颜色（建议复用 `enemyCharge` 式的第二材质，或直接改 `MaterialData::DiffuseAlbedo`）
- **依赖**：无
- **风险**：同 M8-1 的色组顺序风险；2484 三角面在 60fps 预算内无压力（D6）

### M8-4 程序化材质细节 — ✅ 已完成（2026-12-10）

- **目标**：不引入纹理的前提下提升材质表现。
- **改动点**：`Shaders/BasicLit.hlsl`（`gMiscUint4.x` 分支扩展）、`LitShapesApp.cpp:888` `BuildMaterials()`、`AddModelInstance`（给道具打材质类型标记）
- **做法**：
  1. 复用现有 `gMiscUint4.x` 机制（当前 `10` = 仪式地砖、`11` = 墓园泥土，`BasicLit.hlsl:75,89`），新增类型：
     - `12` 石材：基于世界坐标的 fbm 噪声做风化斑驳 + 顶面苔藓（法线朝上处偏绿）
     - `13` 木材：沿主轴的条纹噪声
     - `14` 金属：提高高光、边缘磨损（基于法线与视角的 fresnel 增强）
     - `15` 骨：细微孔隙噪声 + 泛黄
     - `16` 布料：细密织纹
  2. 噪声函数集中放在 `BasicLit.hlsl` 顶部（value noise / fbm，避免依赖纹理）。
  3. `AddModelInstance` 与各 actor 构建处按材质名/色组打标记（可在 `BuildMaterials()` 里按名称前缀映射到 `FxType`）。
  4. **法线扰动**：用噪声梯度对 `normalW` 做小幅扰动（需在世界空间构造切线基，或用屏幕空间导数 `ddx/ddy`）。
  5. 逐项在 F1 面板加开关，便于对比与性能排查。
- **新模型可直接受益**：墓卫的 `armor` / `weapon` → 金属（14），`cloth` → 布料（16）；巫妖的 `robe` → 布料（16），`bone` → 骨（15）；Boss 的 `bone` / `boneDark` → 骨（15），`crown` → 金属（14），`cloth` → 布料（16）
- **验收**：石材/木材/金属/骨/布料在近处有可辨识的细节差异；1080p 中端卡 60fps（D6）；无纹理文件引入。
- **依赖**：M2（材质亮度需在 HDR 下重新标定，建议 M2 之后做）
- **风险**：全屏 fbm 噪声有 GPU 成本 → 控制 octaves（≤4）并提供质量开关；`ddx/ddy` 法线扰动可能在三角形边界产生瑕疵

### M8-5 资产流水线加固 — ✅ 完成（README 美术章节已补；模型提交见全局约束 8）

- **已完成**：
  - `tools/blender_assets.py` 的 `ASSETS` 已注册 `warden` / `lich` / `boss`，`--asset all` 与单资产模式均可用
  - `build_C8.bat` 已新增三个模型目录的复制（`for %%D in (warden lich boss)` 循环）
- **待做**：
  1. `tools/blender_assets.py` 的 `main()` 无需改动（`--asset` 已支持任意已注册资产名）
  2. README 美术章节补齐：新模型清单、生成命令、色组用途、预览图说明
  3. 确认 `Models/src/blender/*.glb` 与 `Models/{warden,lich,boss}/` 已纳入版本库（`.gitignore` 只忽略 `bin/` 与 `.screenshots/`，这两处会被跟踪）
- **验收**：`--asset all` 一键生成全部资产；`build_C8.bat` 后 `bin/Models` 完整；README 与实际资产一致。
- **依赖**：M8-1, M8-2, M8-3（已完成）
- **风险**：无

---

## 12. M9 — 代码可维护性（✅ M9-1/M9-2/M9-3 完成；M9-4 经评估暂不需要，见 0.2.2）

**目标**：在功能扩张后保持代码可读、可调、可验证。

### M9-1 拆分 `LitShapesApp.cpp` — ✅ 已完成（见 0.5.1）

- **目标**：3583 行单文件拆成职责清晰的编译单元。
- **改动点**：新增 `Demos/C8_LitShapes/` 下的多个 `.cpp/.h`，从 `LitShapesApp.cpp` 迁出实现
- **建议拆分**：
  | 新文件 | 迁出内容 |
  |---|---|
  | `SceneBuilder.cpp` | `BuildArena` / `BuildGraveyard` / `BuildSkyDome` / `BuildPylons` / `GeneratePylonSpots` / `AddModelInstance` / `AddStaticCollider` |
  | `RenderPools.cpp` | `BuildEffectRenderPool` / `BuildZombies` / `BuildPlayerAvatar` / `BuildPlayerGhost` / `BuildSkullInstances` / 新敌人 actor |
  | `VisualSync.cpp` | `SyncGameToRenderItems` 及全部 `Update*Visuals` |
  | `Hud.cpp` | `UpdateImgui`（菜单/HUD/小地图/商店/Boss 血条） |
  | `GameFlow.cpp` | `StartGame` / `RestartGame` / `ReturnToMenu` / `Pause*` / `PollHotkeys` / `LoadBestScore` / `SaveBestScore` / `Commit*` |
  | `PostProcess.cpp`（或用 `Common/PostProcess`） | HDR/Bloom/阴影通道 |
- **做法**：
  1. `LitShapesApp` 保留为协调者；成员变量按需拆到 `struct` 子对象（如 `SceneState`、`HudState`）。
  2. 每步只拆一个文件并构建验证，避免大爆炸式重构。
  3. 同步更新 `LitShapes.vcxproj` 的 `ClCompile` 项。
- **验收**：构建通过；实机行为与拆分前一致；单文件行数显著下降。
- **依赖**：建议在 M4–M7 完成后做（否则会反复搬代码）；若想提前做，至少等 M1/M2 稳定
- **风险**：大文件重构易引入回归 → 分小步 + 每步构建 + 实机验证

### M9-2 数值配置化 — ✅ 已完成（见 0.5.1）

- **目标**：把散落在 `.cpp` 里的硬编码数值集中起来。
- **改动点**：`SurvivalGame.h`（常量已较集中）、`SurvivalGame.cpp`（编队半径、攻击距离带、方位夹角、散布等内联数值）、`LitShapesApp.cpp`（道具碰撞半径、材质颜色、昼夜光照关键值）
- **做法**：
  1. `SurvivalGame` 增加 `struct Tuning`（编队半径、攻击距离带 8–15m、方位夹角 60–150°、瞄准散布 ±3°、僵尸摆动幅度等），由 `DifficultyAt()` 与各 `Update*` 读取。
  2. `LitShapesApp` 增加 `struct PropTuning`（每类道具碰撞半径：`tree 0.55` / `crypt 3.4` / `obelisk 0.85` / `pillar 0.95` / `cross 0.5` / `fence 1.5` / `lantern 0.45` / `headstone 0.45`）。
  3. 昼夜关键值（环境光、方向光、雾、清屏色）集中为 `struct DayNightKeys`。
  4. F1 面板暴露关键项，便于调参。
- **验收**：数值集中在结构体中，README 调参章节同步更新。
- **依赖**：无
- **风险**：无

### M9-3 模拟自测扩展 — ✅ 已完成（含 `THRESHOLDS` 阈值回填，见 0.5.1）

- **目标**：把 `--selftest` 变成真正的回归网。
- **改动点**：`SurvivalGame.cpp`（`RunHeadless`）、新增 `tools/selftest_cases.md` 或脚本
- **做法**：
  1. 覆盖：三档难度 × 多个种子 × 固定时长；断言不崩溃、分数在合理区间、关键事件（破柱、商店、Boss、Victory）能触发。
     - **前提**：M0-3 的 autoPlay AI 必须具备「寻路到最近存活仪式柱并攻击」分支，否则破柱/商店/Boss/Victory 断言恒为 FAIL（见 M0-3）。
     - **「分数在合理区间」必须给出数值阈值**：D3 已作废旧记录、M6/M7 又新增了分项（墓卫 +80 / 巫妖 +100 / Boss +2000 / 强化影响击杀效率），不能用旧 README 的分数表。阈值应在 M7 数值定稿后回填，并在用例中写成显式上下界。
  2. 复现断言：同种子同参数 `StateHash` 稳定。
  3. **行为等价断言仅适用于纯重构任务**（M5-1）：重构前后在同一组种子下 `StateHash` 一致。
     - **不得套用到 M5-4（AI 改进）、M4、M6、M7** —— 这些任务故意改变行为，hash 必然变化。对它们只做「同种子两次运行一致」的复现断言。
  4. 提供 `tools/run_selftest.bat` 批量跑并汇总。
- **验收**：一条命令跑完全部用例并输出 PASS/FAIL；每条断言都有明确阈值或明确标注为「仅复现断言」。
- **依赖**：M0-3, M1-2
- **风险**：无

### M9-4 事件与渲染解耦审查

- **目标**：新增事件类型后，`ProcessGameEvents()`（`LitShapesApp.cpp:3292`）的 switch 不膨胀失控。
- **改动点**：`SurvivalGame.h`（`EventType`）、`LitShapesApp.cpp:3292`
- **做法**：
  1. `Event` 增加 `int Kind` / `float Value` 字段（复用现有 `X`/`Z`/`EnemyIndex` 之外的通用槽），避免为每个新事件改结构。
  2. `ProcessGameEvents()` 按「音效 / 视觉 / 镜头 / UI」四类分派到子函数。
  3. `MaxEvents` 提到 128（M1-2 已做）。
- **验收**：新增事件只需加枚举 + 一个 case，不改结构布局。
- **依赖**：M1-2
- **风险**：改 `Event` 结构需同步 HLSL？——`Event` 不进 GPU，无此风险

---

## 13. M10 — 游戏体验打磨（✅ M10-1/2/3/4 全部完成）

**目标**：补齐设置项与反馈细节，把新增机制的演出做到位。

### M10-1 设置项与持久化 — ✅ 已完成（含 Low/Medium/High 与 4096 阴影）

- **改动点**：`LitShapesApp.cpp`（菜单/F1 面板、新增 `settings.txt` 读写）
- **做法**：
  1. 新增 `bin/settings.txt`：鼠标灵敏度、Y 轴反转、Bloom 开关与强度、阴影开关与质量、音量（主/音效）。
  2. 暂停菜单增加 SETTINGS 入口（REVIEW P8：当前无鼠标灵敏度/反转设置）。
  3. 画质档位：Low（无 Bloom/阴影）/ Medium（Bloom + 2048 阴影）/ High（Bloom + 4096 阴影）。
- **验收**：设置可改、可持久化、重启后保留。
- **依赖**：M2, M3
- **风险**：无

### M10-2 反馈与演出 — ✅ 已完成（专属音效见 0.5.1）

- **改动点**：`LitShapesApp.cpp`、`Shaders/GameFX.hlsl`、`ProceduralAudio.cpp`
- **做法**：
  1. 格挡/完美格挡/弹反：护盾特效、命中闪光、镜头微震、专属音效（M4-1 已含基础，此处统一打磨）。
  2. 大招：地面环形爆发 + 大量拖尾 + 镜头冲击（M4-2）。
  3. 新敌人受击/死亡：与骷髅/僵尸一致的受击闪烁与死亡演出。
  4. Boss 阶段切换：屏幕闪光、镜头拉远、音效变化。
  5. 商店：Boss 战开启：明确提示。
  6. 掉落物：拾取音、磁吸动效。
- **验收**：每个新机制都有视觉 + 听觉 + 镜头三层反馈。
- **依赖**：M4, M5, M6, M7
- **风险**：无

### M10-3 已知体验项处理（REVIEW P6/P7/P9）

- **改动点**：`ProceduralAudio.cpp`（P6 充能音截断爆音）、`SurvivalGame.cpp:240-271`（P7 出生点裁剪）、`LitShapesApp.cpp`（P9 结算冻结）
- **做法**：
  1. P6：充能音改为按实际蓄力时长播放或加淡出。
  2. P7：出生点采样增加「与玩家距离 ≥ 下限」的硬约束（当前 24 次采样不保证）。
  3. P9：结算时让火球/粒子继续播放消散动画（模拟冻结但视觉继续），或明确为设计行为并在结算界面遮罩。
- **验收**：三项逐条确认改善或明确记录为设计行为。
- **依赖**：无
- **风险**：P9 需确认是否为有意设计（见第 14 章）

### M10-4 文档同步

- **改动点**：`README.md`、`AGENTS.md`（原 `CODEBUDDY.md` 开发指南的替代文件）
- **做法**：
  1. README：操作表（新增格挡/大招/商店按键、`T` 同种子重开）、规则与节奏（魂火槽、碎片、强化、墓卫/巫妖/Boss）、HUD 说明、随机种子说明、最佳成绩重置说明、已知限制更新（阴影/Bloom 已有）、调参章节（新 `Tuning` 结构）。
  2. 开发指南（现为 `AGENTS.md`）：记录 `Common/PostProcess`、阴影通道、`--selftest`、拆分后的文件职责和 Shader 暂存要求。
- **验收**：文档与代码逐条一致（沿用 REVIEW_REPORT 的核对方式）。
- **依赖**：全部
- **风险**：无

---

## 14. 待确认事项（需你决定后再执行）

以下事项在确认阶段未覆盖，或由本计划推导出的新分歧点。执行到相关任务前需要你的答复。

| # | 事项 | 背景 | 建议默认值 |
|---|---|---|---|
| Q1 | 新按键绑定 | 格挡、大招、商店选择、同种子重开都需要按键 | 格挡 `Q`（或鼠标中键）、大招 `E`、商店 `1/2/3` + `Space` 继续、同种子重开 `T` |
| Q2 | Boss 战开始时是否回血 | Boss 战是新增的长阶段，玩家可能残血进入 | 回 1 血（不超过上限） |
| Q3 | 白天半透明骷髅是否投影 | 阴影 pass 不输出 alpha，投影会让半透明体投下实心阴影 | 投影（简化实现） |
| Q4 | 强化是否可叠加购买 | 三选一「购买」模式下，同一选项可多次买（等级制）还是每根柱只能买一个 | 等级制，可买多个直到碎片不足 |
| Q5 | 结算时火球/粒子是否继续播放（REVIEW P9） | 当前结算后一切冻结，观感略怪 | 继续播放消散动画 |
| Q6 | Gamepad 支持 | REVIEW 已知限制；本轮未纳入 | 暂不做，后续单独立项 |
| Q7 | 新敌人/Boss 的具体数值（HP、分数、出现时间点） | 本计划给出建议初值，需实机调 | 见各任务建议值，以实机调优为准 |
| Q8 | 是否需要 CI | 仓库无测试/Lint/CI；`--selftest` 可作为 CI 的唯一入口 | 先只做本地 `run_selftest.bat`，CI 后续再议 |
| Q9 | 第三方依赖 | D15 允许新增，但当前方案不需要 | 不引入新依赖 |
| Q10 | M1-2 是否实现渲染插值 | `FixedDt = 1/120` 在 144Hz/165Hz 屏上必然产生拍频抖动（R13）。插值需给 `Player`/`Enemy`/`Zombie` 补 `PrevX`/`PrevZ`，并与 M5-1 的 `ActorBase` 重构协调 | **实现插值**（推荐）：`Fireball`/`Bolt` 已有 `PrevX`/`PrevZ` 可复用，成本主要在三个结构体补字段 |
| Q11 | GPU 计时用外部工具还是内置 timestamp query | M0-1 需要建立 GPU 耗时测量方法；外部工具（PIX / Nsight Perf）精度高但依赖开发机环境，内置 query 需写代码但可随 F1 面板长期使用 | 先用 PIX / Nsight Perf 出基线；M10-1 画质档位调优时再考虑把 timestamp query 做进 F1 面板 |

> **状态（2026-12-10，v6）**：Q1 已落地格挡 `Q`/鼠标中键、大招 `E`、同种子重开 `T`、商店 `1/2/3` + `Space`；Q2 采用「Boss 战开始回 1 血」；Q3 采用「骷髅投影」；Q4 采用等级制可多次购买；Q5 采用「结算后粒子继续消散」；Q10 已实现插值；Q11 采用内置 timestamp query（F1 面板 `GPU frame`），未引入 PIX/Nsight 依赖。Q6（Gamepad）/Q8（CI）/Q9（新依赖）按默认值不做。

---

## 15. 风险登记

| # | 风险 | 影响 | 缓解 |
|---|---|---|---|
| R1 | HDR 化后特效亮度需全面重标定 | Bloom 过曝/欠曝，画面失衡 | 先加 Bloom 强度 0 的直通开关；逐个 `FX_*` 分支调参；F1 面板实时调 |
| R2 | 固定步长改变手感 | 冲刺/近战节奏变化 | 实机对比 M0-1 基线；`--selftest` 断言可复现 |
| R3 | `RunState` 新增枚举值影响大量状态判断 | 暂停/输入/HUD 逻辑出错 | **已改为统一使用 `GamePhase`**（M6-2 商店与 M7-1 Boss 共用），`RunState` 保持不变，渲染层 30+ 处比较零改动；另需保证 `ProcessGameEvents()` 在商店期间仍运行 |
| R4 | 敌人结构重构引入行为回归 | 现有骷髅/僵尸行为变化，违反 D12 | `--selftest` 的 `StateHash` 前后对比（**仅适用于 M5-1**；M5-4 起的任务 hash 变化是预期的） |
| R5 | 阴影采样器未绑定 | 阴影全黑或调试层报错 | ✅ 已解决：`Draw()` 同时绑定 CbvSrvUav 与 SamplerHeap |
| R6 | 阴影贴图覆盖范围外出现黑块 | 远处画面错误 | ✅ 已解决：BasicLit 在采样前做 UV/Z 范围判断 |
| R7 | 性能超出预算（D6） | 低于 60fps | ✅ 已具备手段：Low/Medium/High 画质档（2K/4K 阴影可切）、Bloom 半分辨率、噪声 octaves ≤4；F1 的 `GPU frame` 直接读 timestamp query，不用帧时间代替 |
| R8 | 新增内容叠加导致难度失衡 | 三档难度不可玩 | 不改现有数值（D12），只调新增内容的数值；实机验证三档；**M5-4 需给出可量化判据**（如 autoPlay 存活时间变化幅度），否则无法判定是否需要回退 |
| R9 | 弹反/大招/强化让游戏过易 | 挑战性下降 | 属新增能力的预期结果；后续可单独做平衡轮次（不在本轮） |
| R10 | 大文件重构与功能开发冲突 | 合并冲突、回归 | M9-1 放在功能稳定后；分小步重构；每里程碑打 tag（全局约束 8） |
| R11 | 仪式柱每局换位遗漏世界矩阵更新 | 模型/焦痕留在旧位置 | ✅ 已解决：`PylonActor` 缓存局部矩阵，`RepositionPylons` 重写 `Parts` + `Scorch`；已实机确认 |
| R12 | 重新生成模型后色组顺序变化 | 硬编码 index 的发光组会指错材质 | 渲染层按颜色阈值识别发光组，不硬编码 `*_XX.txt` 序号；M8-1/2/3 的表格仅记录当前顺序 |
| R13 | 固定步长在高刷新率显示器上抖动 | 144Hz/165Hz 下移动与弹道可见拍频抖动 | ✅ 已缓解：M1-2 已实现位置插值（Player/Enemy/Zombie 补 `PrevX/PrevZ`，Fireball/Bolt 复用原字段）；144Hz 实机未单独验证 |
| R14 | 误删活模块导致构建失败 | M0-2 清理后无法编译 | ✅ 已处理：活模块已核实保留；`PsoLib.*` 因 `#include "ShaderLib.h"` 实际提前删除（与 v2 计划不同，无功能影响） |
| R15 | `--selftest` 的 autoPlay AI 无法推进到终局 | 破柱/商店/Boss/Victory 断言恒为 FAIL，M6/M7 失去回归网 | ✅ 已满足：autoPlay 含「寻路到最近存活仪式柱并攻击」，Standard/Relaxed 可通关；M9-3 以此为前提 |
| R16 | 清理后的构建脚本静默失败 | 新克隆仓库缺 DLL，运行时才崩溃 | ✅ 已处理：`build_C8.bat` 对 `D3D12Core.dll` 缺失显式报错并退出 |
| R17 | GPU 耗时未实测 | 无法证明 HDR/阴影满足 D6 的 60fps 预算 | ✅ 已解决：timestamp query 接入 F1，基线 1280×760 下 Medium 0.54 ms / High 0.59 ms（0.5.1）；**1080p 仍需在目标分辨率复核**（0.5.3） |
| R18 | autoPlay 不天然触发格挡/弹反 | 自测对 M4 的覆盖不足 | ✅ 已缓解：新增 `BLOCKTEST` 定向用例（正面必须反弹且无伤、侧面必须命中） |

---

## 16. 验收总表

| 里程碑 | 状态 | 关键验收 | 实际结论 / 遗留 |
|---|---|---|---|
| M0 | ✅ 完成 | 一键构建（新克隆仓库失败模式显式）；死代码清理后行为不变；`--selftest` 可跑且 AI 能推进到破柱；GPU 计时方法已建立并记录基线 | 构建/启动/清理/自测/脚本显式失败均已达成；`PsoLib.*` 已提前删除（偏差）；timestamp query 已接入 F1 面板，1280×760 基线 Medium 0.54 ms / High 0.59 ms（1080p 待目标机复核） |
| M1 | ✅ 完成 | 同种子 + 同输入 → 同 `StateHash`；仪式柱随种子变化；墓园不变；`T` 同种子重开；成绩 v2 可识别；60/144Hz 无抖动 | 三档多种子 `DETERMINISM PASS`；144Hz 未单独实测，但已实现插值（代码层面消除拍频） |
| M2 | ✅ 完成 | HDR + Bloom + 色调映射正常；昼夜三时段曝光合理；1080p 中端卡 60fps | 实机截图验证白天曝光；夜晚/黄昏未截图确认；GPU 耗时已由 M0-1 的 timestamp query 覆盖（见 0.5.1/0.5.3） |
| M3 | ✅ 完成 | 太阳/月亮阴影正确；PCF 软化；点光不受影响；范围外无黑块；GPU 预算 | 白天阴影方向/长度截图验证；夜晚光照未确认；GPU 耗时已由 `m9_gpu_medium.png` / `m9_f1_panel.png`（2K vs 4K 阴影）记录 |
| M4 | ✅ 完成 | 格挡/完美格挡/弹反可玩且有反馈；魂火槽累积与大招生效 | `BLOCKTEST PASS`（正面反弹无伤、侧面命中）；护盾/新星/HUD/音效已接入 |
| M5 | ✅ 完成 | 墓卫、巫妖行为符合设计；AI 改进；`DifficultyAt()` 不变；三档可玩；定向精英断言 | `M5TEST PASS`；三档 × 三种子 `DETERMINISM PASS`；实机截图确认；未做 `ActorBase` 抽取（0.3.3） |
| M6 | ✅ 完成 | 掉落与拾取正确；商店冻结与购买生效；选项种子可复现；商店期间事件可达 | `M6M7TEST shop=PASS`；`m6_shop.png` 实机确认；购买音效由 UI 直接播放（事件时序见 0.4.3） |
| M7 | ✅ 完成 | 破柱进 Boss 战；三阶段可击败；Victory 记录时间 | `M6M7TEST boss=PASS`；三档矩阵 7/9 通关（见 0.4.2）；`m7_boss.png` 确认外观 |
| M8 | ✅ 完成 | 三类新模型生成并转换；程序化材质；模型缺失回退；README 美术章节 | 模型、材质、README 均完成；`Models/{warden,lich,boss}` 与 GLB 待提交 |
| M9 | ✅ 完成 | 单文件行数下降；数值集中；自测用例全绿（每条断言有阈值或标注仅复现） | `LitShapesApp.cpp` 6050 → 788 行，按职责拆为 8 个 TU + `AppInternal.h`；`Tuning`/`PropTuning`/`DayNightKeys` 已集中并可 F1 调参；`THRESHOLDS` 阈值已按 M7 定稿回填（0.5.2） |
| M10 | ✅ 完成 | 设置可持久化；三层反馈齐备；文档一致 | 设置持久化（含画质档）、Low/Medium/High 三档与 4096 阴影、P6/P7/P9、墓卫/巫妖/Boss/拾取专属音效、README/CODEBUDDY 均已同步 |

---

## 17. 建议执行顺序

1. **M0**（基线、清理、自测入口、资源暂存、GPU 计时方法）— 必做前置 → **✅ 已完成（GPU 计时见 0.5）**
2. **M1**（种子与可复现）— 后续所有玩法改动的验证基础 → **✅ 已完成**
3. **M2 → M3**（HDR/Bloom → 阴影）— 渲染升级，两阶段可独立验证 → **✅ 已完成**
4. **M4**（格挡/弹反 + 大招）— 战斗基础 → **✅ 已完成**
5. **M8-4 / M8-5**（程序化材质细节 + README 美术章节）→ **✅ 已完成**
6. **M5**（墓卫、巫妖、AI）→ **✅ 已完成**
7. **M6**（掉落 + 商店）→ **✅ 已完成**
8. **M7**（Boss）→ **✅ 已完成**
9. **M9**（可维护性）→ **✅ 已完成**
10. **M10**（体验打磨 + 文档同步）→ **✅ 已完成**

每个里程碑结束时：Debug 构建通过 + 调试层无报错 + 从 `bin/` 实机确认 + `--selftest` 通过 + README/CODEBUDDY 同步 + **打 tag**（全局约束 8）。

**建议的可交付切分**：第一个增量 M0–M4 + M8-4（HDR/阴影/格挡/大招/材质细节）；第二个增量 M5–M7（墓卫/巫妖/AI、掉落与商店、终局 Boss），已于 2026-12-10 完成并通过 `tools/run_selftest.bat` 9 例矩阵。

**当前进度**：M0–M10 全部任务（含 M9-1 拆分、M9-2 数值集中、M0-1 GPU 计时、M10-1 画质档、M10-2 专属音效）已于 2026-12-10 完成，`tools/run_selftest.bat` 9 例全绿。剩余动作只有人工的「提交当前工作区并打 tag」（全局约束 8）。第 14 章 Q6（Gamepad）、Q8（CI）、Q9（第三方依赖）按默认值保持不做。
