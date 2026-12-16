# The Hollow Ring 代码审查报告

> **历史文档（已归档，2026-12-16；原根目录 `REVIEW_REPORT.md`）**：本文为 2026-11-20 的静态审查记录，其中的问题、行号和 `CODEBUDDY.md` 引用均已被后续实现取代；当前实现与规范请以 [README.md](../../README.md) 和 [AGENTS.md](../../AGENTS.md) 为准。

审查范围：`Demos/C8_LitShapes/`（全部游戏代码）+ `Common/`（实际被引用的框架代码）+ `Shaders/` 共享头与在用 HLSL。`External/` 第三方库跳过。
审查方式：静态代码分析（未构建试玩）。日期：2026-11-20。

---

## 一、文档核对结论

README.md 与当时的 CODEBUDDY.md（现已由 AGENTS.md 取代）整体与代码高度一致（数值表、构建流程、根签名、矩阵约定、音效、FAQ 等逐条核对无误）。发现并修正 5 处陈旧/不准确内容：

| # | 位置 | 问题 | 处理 |
|---|---|---|---|
| 1 | README 攻击设计要点 | 把 `AttackDirector` 写成带反引号的代码符号，实际不存在该类型 | 改为 `UpdateAttacks()` 中 `mAttackStartCooldown` / `mGlobalFireCooldown` / `mAttackSilence` 的实际实现描述 |
| 2 | README 规则与节奏 | "全部数值集中在 SurvivalGame.h 与 DifficultyAt()" 与后文调参建议自相矛盾；编队半径、攻击距离带、方位夹角等硬编码在 .cpp | 改为准确的分布说明 |
| 3 | README 架构说明 | 同 #1，`AttackDirector` 符号引用 | 改为 "UpdateAttacks() 内联实现" |
| 4 | README 修改敌人数 | "调整 HUD 中的 x / 6" 已过时，HUD 自动取自 `SurvivalGame::MaxEnemies` | 改为"无需手动调整" |
| 5 | 旧开发指南构建说明（现归入 AGENTS.md） | "d3d12SDKLayers.dll next to the exe" 不准确，实际复制到 `bin/D3D12/` | 修正路径描述 |

---

## 二、死代码 / 残留物

### 高优先级（明确无用，建议删除）

| # | 位置 | 问题 |
|---|---|---|
| D1 | [SurvivalGame.h:138](file:///D:\3d_projects\02\Demos\C8_LitShapes\SurvivalGame.h#L138) | `Difficulty GetDifficulty() const;` 只有声明，全仓库无定义、无调用。一旦有人调用会直接链接失败，属于"埋雷式"死声明 |
| D2 | [SurvivalGame.h:66](file:///D:\3d_projects\02\Demos\C8_LitShapes\SurvivalGame.h#L66) / [SurvivalGame.cpp:229](file:///D:\3d_projects\02\Demos\C8_LitShapes\SurvivalGame.cpp#L229) | `Enemy::Index` 字段赋值后从未被读取 |
| D3 | [LitShapesApp.cpp:382](file:///D:\3d_projects\02\Demos\C8_LitShapes\LitShapesApp.cpp#L382) | `RenderItem::ObjectConstants` 每帧写入一个完整结构副本，但从不被读取（真正上传走 `MemHandleToObjectCB`） |

### 中优先级（框架残留，删除或归档均可）

| # | 位置 | 问题 |
|---|---|---|
| D4 | [LitShapesApp.h:31,40](file:///D:\3d_projects\02\Demos\C8_LitShapes\LitShapesApp.h#L31-L40) | `RenderItem::TexTransform` 恒为单位矩阵、`PrimitiveType` 恒为 TRIANGLELIST，每帧照样上传/绑定 |
| D5 | [Common/Camera.cpp](file:///D:\3d_projects\02\Common\Camera.cpp) | `Camera` 类在本仓库完全无人使用（游戏自带跟随相机），但每次构建都编译 |
| D6 | ShaderLib / PsoLib / MaterialLib / TextureLib / Prepass / LoadM3d / SkinnedData | 仅互相引用，游戏从不调用（CODEBUDDY 已注明"可选单例"）。8 个模块约 70KB 源码每次全量编译进 exe |
| D7 | `Shaders/` 目录 | 约 30 个书籍配套 HLSL（Blur、Terrain、Raytracing、Ssao、Particles…）无人编译引用；`build_C8.bat` 还会把它们全部复制进 `bin\Shaders\` |
| D8 | [Demos/C8_LitShapes/imgui.ini](file:///D:\3d_projects\02\Demos\C8_LitShapes\imgui.ini) | 游戏工作目录是 `bin\`，此文件是散落的运行残留（`bin\imgui.ini` 才是实际生效的） |
| D9 | [ProceduralAudio.cpp:284-294](file:///D:\3d_projects\02\Demos\C8_LitShapes\ProceduralAudio.cpp#L284-L294) | `PlayOneShot` 的"查找空闲 voice"逻辑形同虚设：8 个 voice 创建后恒非空，永远选中第一个候选，实际是轮转抢占而非空闲分配 |
| D10 | [ProceduralAudio.h:21](file:///D:\3d_projects\02\Demos\C8_LitShapes\ProceduralAudio.h#L21) | 公开的 `Shutdown()` 仅被析构函数调用 |

---

## 三、过度设计

| # | 位置 | 评估 |
|---|---|---|
| O1 | [LitShapesApp.cpp:20](file:///D:\3d_projects\02\Demos\C8_LitShapes\LitShapesApp.cpp#L20) | `CBV_SRV_UAV_HEAP_CAPACITY = 16384` 的 bindless 描述符堆，游戏零纹理，实际只被 ImGui 字体占用 1 个槽位。属框架能力前置，代价小但与"无纹理"现状不符 |
| O2 | `SharedTypes.h` 的 `MaterialData` | 携带 `DisplacementScale`、`TransparencyWeight`、`IndexOfRefraction`、3 个贴图索引，游戏全部为 0/未用。作为通用渲染器共享结构可接受，但对单游戏仓库是多余负担（改结构时要同步核对的字段更多） |
| O3 | [SurvivalGame.h:15](file:///D:\3d_projects\02\Demos\C8_LitShapes\SurvivalGame.h#L15) | `MaxEvents = 32` 事件缓冲，实际每帧最多产生 2–3 个事件。无害，属防御性容量 |
| O4 | `FrameResource` 的 Material/Instance 结构化缓冲 + 2 个 SRV 根参数 | 16 个静态材质、≤18 个实例也走结构化缓冲 + bindless 索引管线。教学框架风格，可保留，但对本游戏属于"杀鸡用牛刀" |

总体评价：游戏层（SurvivalGame/ProceduralAudio）写得相当克制，过度设计主要集中在从书籍框架继承的 Common/ 通用层。文档已如实标注其定位，可不处理；若追求干净仓库可裁剪。

---

## 四、玩家游戏体验（静态分析）

### 中等问题

| # | 问题 | 分析 |
|---|---|---|
| P1 | **"绕圈跑"策略几乎无解** | 火球严格直线、瞄准只带 0.15s 提前量且蓄力后不再追踪（[SurvivalGame.cpp:477-479](file:///D:\3d_projects\02\Demos\C8_LitShapes\SurvivalGame.cpp#L477-L479)）。玩家只要保持移动，绝大多数火球会自然落空；站着不动才会被打中。结果是难度高度依赖玩家是否"乱跑"，而不是走位技巧。建议：提高提前量/加散布，或让火球在近距离有小范围爆炸 |
| P2 | **后期难度陡峭** | 75s 后：6 敌、2 路同时蓄力、全局发射间隔 0.6s、火球 12.5 m/s（比玩家 8 m/s 快 56%）。而 0–20s 只有 1 路蓄力、3.2s 冷却，前期偏闲。建议在 45–75s 段插入过渡档 |
| P3 | **受击"痛感"偏弱** | 受击反馈 = 0.35s 红闪 + 材质方波闪烁（`fmod(mVisualTime, 0.1) < 0.05`，[LitShapesApp.cpp:916-917](file:///D:\3d_projects\02\Demos\C8_LitShapes\LitShapesApp.cpp#L916-L917)）+ 音效。无屏幕震动、无受击位移；0.1s 方波闪烁观感突兀，建议换成平滑淡出 |
| P4 | **失焦暂停必须手动恢复** | Alt+Tab 回来后还要按 Esc/P/Space（文档已声明是设计）。可考虑重新获得焦点时给出更醒目的"按 Space 继续"提示，当前 Paused 菜单里 RESUME 按钮不显示快捷键（GameOver 的 RESTART 却标了 `(R)`），提示不一致 |

### 轻微问题

| # | 问题 |
|---|---|
| P5 | Ready 界面有 BEGIN 按钮但没有 QUIT（Paused/GameOver 都有），只能关窗口 |
| P6 | 充能音是 1.2s 循环，实际蓄力 0.7–0.95s 就被 `Stop+Flush` 截断，循环接缝/骤停可能有轻微爆音 |
| P7 | 新敌人出生点经 `ClampToArena` 裁剪后，玩家贴竞技场边缘时可能落得比预期的 17–19m 更近（[SurvivalGame.cpp:240-271](file:///D:\3d_projects\02\Demos\C8_LitShapes\SurvivalGame.cpp#L240-L271) 的 24 次采样会缓解但不保证） |
| P8 | 无鼠标灵敏度/反转设置 |
| P9 | GameOver 后火球冻结在半空（README 已列为已知限制），观感略怪但可接受 |

### 做得好的地方

- 蓄力有蓄力球 + 地面红圈双重预警，受击取消所有未发射蓄力 + 1.2s 攻击静默期，容错设计成熟
- 失焦自动暂停、IME 解除、GetAsyncKeyState 边沿检测等中文环境/窗口细节考虑周到
- HUD 信息层级清晰（VITALITY/TIME/SCORE/BEST/SKULLS + 无敌 VEIL 提示）
- 音效按敌人方位做声像，程序化合成零资产，失败静音降级

---

## 五、潜在 Bug / 健壮性

| # | 位置 | 说明 | 严重度 |
|---|---|---|---|
| B1 | [SurvivalGame.cpp:442-446](file:///D:\3d_projects\02\Demos\C8_LitShapes\SurvivalGame.cpp#L442-L446) | 攻击候选按 `AttackCooldown` 最小者优先，但候选已过滤 `AttackCooldown > 0`，实际比较的是"最负的冷却"，排序无意义（结果≈任取）。无害但误导读者 | 低 |
| B2 | [SurvivalGame.cpp:460](file:///D:\3d_projects\02\Demos\C8_LitShapes\SurvivalGame.cpp#L460) | 蓄力完成后若 `mGlobalFireCooldown > 0` 会滞留在 Windup 直到全局间隔结束，`ChargeProgress` 恒为 1、蓄力球/红圈持续满进度——视觉上是"蓄满了却不放"，可能让玩家困惑 | 低-中 |
| B3 | [LitShapesApp.cpp:1462-1468](file:///D:\3d_projects\02\Demos\C8_LitShapes\LitShapesApp.cpp#L1462-L1468) | Paused 状态按 R 重开时 `CommitBestScore()` 会把未打完的一局分数计入最佳成绩。属可争议设计而非 bug，建议确认是否符合预期 | 低 |
| B4 | [ProceduralAudio.cpp:43-44](file:///D:\3d_projects\02\Demos\C8_LitShapes\ProceduralAudio.cpp#L43-L44) | `CoInitializeEx` 返回 `RPC_E_CHANGED_MODE` 时 `mComInitialized=false`，不调用 `CoUninitialize`——处理正确，无问题（记录以免误改） | — |

---

## 六、性能

- 每帧对全部可见 RenderItem（约 130 个）逐个 `GraphicsMemory::AllocateConstant`，教学框架惯用做法，规模下无压力。
- 骷髅实例一次 `DrawIndexedInstanced` 合批，火球灯光按距玩家距离排序取 4 个，均合理。
- 无发现性能热点。

---

## 七、建议处理优先级

1. **立即**：删除 D1（`GetDifficulty` 死声明，链接地雷）、D2、D3。
2. **短期**：处理 P3（受击闪烁平滑化）、B2（蓄满不放的滞留观感）、P4/P5（界面提示统一）。
3. **中期**：P1/P2 难度曲线与瞄准提前量调优（改 `SurvivalGame::DifficultyAt()` 与 `TryStartAttack` 的 lead 值即可，改动面小）。
4. **可选**：D5–D8 仓库瘦身；O1/O2 框架裁剪（建议保持现状，文档已说明其"可复用框架"定位）。

---

## 八、修复执行记录（2026-11-20）

复核结论：报告中的技术判断经逐条核对全部成立，无误报。以下修复已实施并通过 Debug|x64 构建（`bin\LitShapes_debug64.exe` 构建成功）。

### 已修复

| # | 修复 | 改动 |
|---|---|---|
| D1 | 删除 `SurvivalGame::GetDifficulty()` 声明 | `SurvivalGame.h` |
| D2 | 删除只写不读的 `Enemy::Index` 字段及赋值 | `SurvivalGame.h` / `SurvivalGame.cpp` |
| D3 | 删除每帧写入却从不读取的 `RenderItem::ObjectConstants` | `LitShapesApp.h` / `LitShapesApp.cpp` |
| D9 | `PlayOneShot` 改为"优先取空闲 voice（`BuffersQueued == 0`），全忙才轮转抢占" | `ProceduralAudio.cpp` |
| D10 | `ProceduralAudio::Shutdown()` 收进 private | `ProceduralAudio.h` |
| P3 | 无敌闪烁由 10Hz 硬方波改为 ~3.5Hz 正弦脉冲，观感不再刺眼 | `LitShapesApp.cpp` |
| B2 | 蓄力已满、等待全局发射间隔时，蓄力球与红圈快速闪烁，传达"即将开火" | `LitShapesApp.cpp` |
| P4 | 暂停界面补 "Press ESC / P / SPACE to resume." 提示 | `LitShapesApp.cpp` |
| P5 | 开始界面补 QUIT 按钮与 `SPACE START` / `BEGIN (SPACE)` 提示；结算界面按钮标注 `R / SPACE` | `LitShapesApp.cpp` |

同步更新文档：README（QUIT 按钮说明、蓄满闪烁提示）、本报告。

### 未修复（按 2026-11-20 用户决策保留现状）

| # | 决策 |
|---|---|
| P1 / P2 | 先试玩确认基准手感，再决定是否调整瞄准提前量与难度档——**当前数值保持不变** |
| B1 | 候选排序逻辑等价于任取，维持现状 |
| B3 | 暂停后按 R 重开仍计入最佳成绩——**保持现状** |
| D5–D8 | 暂不瘦身，仓库保留"可复用框架"定位（Camera.cpp、8 个库模块、30+ 个 HLSL 全部保留） |
| O1–O4 | 框架层裁剪，建议保持现状，文档已标注定位 |
| P6–P9 | 音效爆音、出生点裁剪、鼠标灵敏度、结算冻结等低优先级体验项，保持现状 |

### 未执行的验证

本次未实际试玩（用户选择静态分析）。上述 P3/B2/P4/P5 属于视觉与交互改动，建议构建后实际启动确认手感。

