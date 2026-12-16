# 开放墓园 + 战斗系统升级方案（Open Graveyard & Combat）

> **历史设计文档（非当前规范）**：本文记录当时的分析与方案，部分数值、流程和模型决策已被后续实现取代；当前状态请以 [README.md](../../README.md) 和 [AGENTS.md](../../AGENTS.md) 为准。

## 一、摘要

把《The Hollow Ring》从"22 米圆环内的纯躲避生存"升级为"可探索整个墓园的攻防动作生存"：

1. **世界开放**：玩家活动范围从 22m 仪式圆环扩大到约 65m 半径的整个墓园（现有道具区 24–68m 全部变为可到达），墓碑、枯树、陵墓等道具拥有碰撞体，可作掩体；镜头解除 26m 水平钳制。
2. **战斗系统**：骑士的剑真正投入使用——左键/J 近战挥剑（扇形判定），右键/K 发射魂火弹（冷却制）；僵尸与骷髅获得生命值、可被击杀，击杀计入分数；敌人被击杀后经过"补员延迟"持续刷新，压力不减。
3. **通关目标**：墓园中生成 4–6 根"仪式柱"（新 Blender 资产），靠近会触发守卫波次；摧毁全部仪式柱即通关（新增 Victory 结算），各难度分别记录最佳通关时间。
4. **配套演出**：斩击弧光、魂火弹拖尾、击杀爆点、仪式柱光柱与摧毁崩塌、小地图、新音效（全部程序化合成）、每净化一根柱子雾色略微变亮。

设计参考：黑暗之魂（近战节奏 + 冲刺无敌帧 + 地形掩体 + 目标驱动探索）、哈迪斯（快节奏冲刺 + 近战 + 远程双武器）、吸血鬼幸存者/Devil Daggers（持续补员的压力结构）。

用户已确认三项关键决策：
- 战斗方式 = **近战挥剑 + 远程魂火**
- 世界结构 = **开放墓园 + 净化仪式柱（可通关）**
- 敌人节奏 = **可击杀 + 持续补员**

## 二、现状分析（基于代码勘察）

| 现状 | 位置 | 问题 |
|---|---|---|
| 玩家被 `ClampToArena` 钳制在 `ArenaRadius(22) - PlayerRadius` | `SurvivalGame.cpp:599/619/1059` | 圆环外看得见走不到 |
| 镜头水平位置钳制在 `ArenaRadius + 4 = 26m` | `LitShapesApp.cpp:401-407` | 视野同步被锁死 |
| 墓园道具 24–68m 纯装饰、无碰撞 | `BuildGraveyard()`（`LitShapesApp.cpp:962` 起） | 开放后需碰撞体，否则穿模 |
| 无任何攻击：敌人无 HP、不可死亡；骑士模型带 `blade` 材质组却从未使用 | `SurvivalGame` 全体；`tools/blender_assets.py:479` | 玩法只有跑与冲刺 |
| 敌人生成点相对玩家 16–19m 拒绝采样 | `ActivateEnemy/ActivateZombie`（`SurvivalGame.cpp:368/438`） | 开放世界仍适用，只需把最终 `ClampToArena` 换成世界半径并排除碰撞体内部 |
| 编队/火球出界等判定硬编码 `ArenaRadius` | `SurvivalGame.cpp:417/651/712/898` 等 | 需改为世界半径 |
| 补员为"只增不减"的 `while (mActiveXxxCount < target)` | `SurvivalGame.cpp:194-200` | 引入击杀后需改为"找空槽位重激活 + 补员延迟" |
| 事件系统 / 固定渲染池 / 程序化音频 / Blender 管线 | 全体架构 | 可直接复用扩展 |
| GameFX 效果类型已用 0–7 | `Shaders/GameFX.hlsl:7-14` | 新增斩击弧光用 `FX_SLASH 8` |

## 三、玩法设计（决策完备的数值案）

### 3.1 世界与边界
- 新常量 `WorldRadius = 65.0f`。玩家/僵尸/骷髅一律钳制到世界半径（各自留边距），并做静态碰撞体滑移。
- 仪式圆环（22m、16 根石柱）保留为**视觉地标与出生点**，不再是空气墙；石柱加碰撞体（r=0.95）。
- 火球、魂火弹撞到碰撞体即爆（爆点视觉，无范围伤害）→ 墓碑/陵墓成为天然掩体（魂系地形利用）。
- 天空穹顶已跟随玩家、雾远点 300m，无需改动；远山 130–170m 继续作为天际线。

### 3.2 近战挥剑（左键 / J）
| 项 | 数值 |
|---|---|
| 判定 | 玩家朝向 ±55°（110° 扇形）、半径 2.35m；朝向 = 移动/冲刺方向（静止时保持最后一次方向），与魂火弹的镜头瞄准相互独立 |
| 伤害 / 冷却 | 1 点 / 0.45s |
| 效果 | 对僵尸与骷髅造成击退（命中瞬间沿攻击方向赋予 4.5 m/s 速度冲量，随敌人正常追踪速度衰减）；仪式柱**仅可被近战摧毁** |
| 演出 | 骑士 0.22s 程序化挥砍（yaw 急转 + 前倾），身前青色弧光 `FX_SLASH`，挥空有 whoosh、命中有火花 + 闷响 + 轻微震屏 |

### 3.3 魂火弹（右键 / K）
| 项 | 数值 |
|---|---|
| 弹速 / 寿命 / 半径 | 20 m/s / 1.6s / 0.30m |
| 伤害 / 冷却 | 1 点 / 0.8s |
| 同屏上限 | 4 发（固定池） |
| 方向 | 镜头前向投影到地面（`mCameraYaw`），与移动方向解耦，可边跑边瞄 |
| 演出 | 复用火球核心/光晕/拖尾池，青色 `soulTrail` 材质；命中或撞物爆点 |

> 注：魂火弹**不能伤害仪式柱**（命中柱体仅爆点、不掉血）。柱体摧毁强制近战，保证守卫波次无法被远程狙击绕过。

### 3.4 敌人生命与击杀
| 敌人 | HP | 死亡表现 | 分数 |
|---|---|---|---|
| 僵尸 | 2（全难度） | 原槽位播放 1s 下沉动画（爬出动画逆放）+ 眼部熄灭 + 爆点 | +50 |
| 骷髅 | 1；STANDARD 时间轴 75s 起（第 4 档）变 2 | 骨骼爆点 + 实例移除 | +30 |
| 仪式柱 | 见 3.5 | 崩塌隐藏 + 焦痕 + 大爆点 + 震屏 | +500 |

- 受击反馈：`HitFlash` 0.15s（僵尸眼睛骤亮、骷髅实例瞬白由材质参数近似——实例用 alpha 抖动 0.6 表示）。
- 新事件：`MeleeSwung / MeleeHit / BoltFired / BoltBurst / ZombieKilled / EnemyKilled / PylonDamaged / PylonDestroyed / GuardTriggered / VictoryReached`（`MaxEvents` 32→48）。

### 3.5 仪式柱（目标系统）
- 新 Blender 资产 `ritual_pylon`（石基座 + 水晶尖塔，约 3.6m 高），落位由 App 用固定种子拒绝采样生成 6 个候选点：半径 32–58m、彼此间距 ≥20m、距任何碰撞体 ≥ r+4m；按难度取前 N 根。
- 每根柱子：碰撞体 r=1.1m、顶部青色水晶发光（复用 `FX_EYE`）、脚下警戒圈（复用 `FX_TELEGRAPH`）。
- **守卫波次**：玩家进入柱子 11m 内且柱子存活 → 触发一次：立即在柱子周围 6–9m 重激活至多 `GuardWaveZombies` 个僵尸槽位 + 1 个骷髅空槽（无视补员延迟；**无空槽位时跳过对应兵种，不报错**），音效告警、小地图红闪。每柱只触发一次。
- **摧毁**：HP 归零（仅近战挥剑可造成伤害） → 柱体隐藏留焦痕、`PylonDestroyed` 事件、+500 分；**全部摧毁 → `RunState::Victory`**，+1000 通关奖励分，记录该难度最佳通关时间（取多次通关的最小值）。
- 净化进度视觉：每摧毁一根，`UpdateMainPassCB` 的雾起止与清屏色向"黎明感"微调一档（5 档线性插值，纯氛围）。

### 3.6 补员与难度
- 击杀后进入 `ReinforceDelay`（STANDARD 4.0s）：期间不补员，给喘息；计时结束按当前档位目标数量找空槽位重激活（僵尸从地里爬出、骷髅淡入，均避开碰撞体内部）。多次击杀取 `max(剩余, 新延迟)`。
- 原有时间分档表（骷髅数/火球速度/瞄准提前量等）与昼夜削弱**全部保留**；白天僵尸减速保留。
- 预设差异（在现有倍率块中追加）：

| 预设 | 仪式柱 | 柱 HP | 补员延迟 | 守卫波次僵尸数 |
|---|---:|---:|---:|---:|
| RELAXED | 4 | 5 | ×1.30 | 1 |
| STANDARD | 5 | 6 | ×1.00 | 2 |
| NIGHTMARE | 6 | 7 | ×0.80 | 3 |

### 3.7 计分与记录
- 分数 = 存活秒×10（现有）+ 击杀/破柱奖励；HUD 增加 `KILLS`、`PYLONS k/n`。
- `best_score.txt` 由 3 个整数扩展为 6 个：`分数0 时间0 分数1 时间1 分数2 时间2`（时间=该档最佳通关秒数×10 取整，0=未通关）；读到 3 值旧文件时按分数迁移、时间置 0。

### 3.8 HUD 与小地图
- Playing HUD：现有行之外追加 `PYLONS 3/5`、`KILLS 12`、剑/弹冷却条。
- **小地图**（ImGui 前景绘制列表，右上角半径约 62px 圆盘）：世界边界圆 + 22m 仪式环 + 玩家白点 + 仪式柱菱形（存活青/已毁灰/守卫触发红闪）+ 骷髅红点 + 僵尸橙点；比例 62px/65m，绝对坐标不旋转。
- Victory 结算界面：标题 "THE HOLLOW RING IS BROKEN"、TIME/KILLS/SCORE、NEW BEST 标记、RESTART(Space)/CHANGE FATE(M)/QUIT；启动菜单说明文案加入"净化全部仪式柱即可通关"。

## 四、改动清单（文件级）

### 4.1 `Demos/C8_LitShapes/SurvivalGame.h/.cpp`（核心模拟，保持零渲染依赖）
- 常量：`WorldRadius=65`、`MaxPylons=6`、`MaxBolts=4`、近战/魂火弹/仪式柱全套数值（见 3.2–3.5）、`MaxEvents=48`。
- 新结构：`CircleCollider{X,Z,R}`、`Bolt{Active,X,Z,VelX,VelZ,Age}`、`Pylon{InUse,Alive,X,Z,Health,MaxHealth,GuardTriggered}`、`PylonSpot{X,Z}`；`Enemy/Zombie` 增加 `Health`、`HitFlash`。
- `RunState` 增加 `Victory`；`EventType` 增加 3.4 节所列 10 项。
- `Difficulty` 增加 `PylonCount/PylonHealth/ReinforceDelay/GuardWaveZombies/SkullHealth`（SkullHealth 由分档决定：第 4 档起 2，其余 1）。
- 接口：
  - `Update(dt, inputX, inputZ, dashRequested, meleeRequested, boltRequested, aimX, aimZ)`（签名扩展，唯一调用点在 `LitShapesApp::Update`）。
  - `SetStaticColliders(std::vector<CircleCollider>)`、`SetPylonSpots(std::vector<PylonSpot>)`（Initialize 阶段调用）。
  - 只读：`GetPylon(i)/GetPylonCount()/GetDestroyedPylonCount()`、`GetBolt(i)/GetActiveBoltCount()`、`GetKillCount()`、`GetMeleeCooldown01()/GetBoltCooldown01()`。
- 逻辑：
  - `ResolveStaticColliders(x,z,radius)` 推出式滑移，作用于玩家（含冲刺）、僵尸、骷髅。
  - `TryMelee()`：扇形判定打僵尸/骷髅/柱，命中推 `MeleeHit`，击杀推对应 Killed 事件并设补员延迟。
  - `TryFireBolt(aimX,aimZ)` + `UpdateBolts(dt)`：与骷髅(0.8)/僵尸(0.8)/柱(1.1)/碰撞体/世界边界求交，爆点推 `BoltBurst`；**命中柱体不造成伤害**（柱仅近战可摧毁）。
  - 火球增加碰撞体求交 → 复用 `FireballBurst`。
  - 补员：`mReinforceTimer` 门控；重激活改为"遍历固定池找空槽"，僵尸/骷髅生成采样排除碰撞体内部与界外。
  - `UpdatePylons(dt)`：守卫触发（无空槽位时跳过对应兵种）、摧毁检查（仅近战伤害）、胜利检查（全部摧毁 → `Victory` 状态 + `VictoryReached`）。
  - 所有 `ClampToArena(..., ArenaRadius-*)` 按职责改为 `WorldRadius-*`；`ArenaRadius` 仅保留给初始编队与视觉引用。
  - `ResetRun()` 重置柱（按预设取前 N 个落点）、弹池、击杀数、补员计时。

### 4.2 `Demos/C8_LitShapes/LitShapesApp.h/.cpp`
- `Initialize()`：`propNames[]` 追加 `"ritual_pylon"`；`BuildArena/BuildGraveyard` 摆放道具的同时收集碰撞体（每类半径：tree 0.55 / crypt 3.4 / obelisk 0.85 / pillar 0.95 / cross 0.5 / fence 1.5 / lantern 0.45 / headstone 0.45；坟丘/装饰骷髅/远山不加）；固定种子生成 6 个仪式柱落点；`SetStaticColliders` + `SetPylonSpots` 后再 `ResetRun`。
- 输入：`PollHotkeys`/`Update` 增加 `VK_LBUTTON|J`、`VK_RBUTTON|K` 边沿检测（沿用 `GetAsyncKeyState` 模式，仅 Playing 消费）；瞄准方向取 `(sin(mCameraYaw), cos(mCameraYaw))`。
- 镜头：删除 26m 水平钳制（`UpdateFollowCamera` 401–407 行）。
- 渲染池（固定池模式）：
  - `PylonActor`×6：模型色组部件 + 水晶发光球（`FX_EYE`）+ 警戒/HP 圈（`FX_TELEGRAPH`，进度=剩余 HP 比例）；模型缺失回退"石柱+盒水晶"程序化拼装；被毁后隐藏部件、显示焦痕 quad。
  - 斩击弧光 ×1（`FX_SLASH` quad，0.15s 生命周期，跟随玩家朝向）。
  - 魂火弹 ×4 核心+光晕（复用火球材质改青色 `soulBolt`），拖尾走现有 96 粒池。
  - 僵尸死亡：每 `ZombieActor` 加 `DeathTimer`，播放下沉+眼睛熄灭。
- `UpdateKnightVisuals`：`mSwingTimer` 驱动挥砍姿态。
- `ProcessGameEvents`：接 10 个新事件 → 音效/粒子/震屏/小地图红闪/击杀计数。
- `UpdateMainPassCB`：净化进度驱动的雾/清屏色微调。
- `UpdateImgui`：HUD（PYLONS/KILLS/冷却）、小地图、Victory 界面、菜单文案、暂停/结算界面加 PYLONS/KILLS。
- 记录：`mBestScores[3]` → 加 `mBestTimes[3]`；`LoadBestScore/SaveBestScore` 6 值格式与旧档迁移；`CommitBestScore` 与通关时间提交。

### 4.3 `Shaders/GameFX.hlsl`
- 新增 `#define FX_SLASH 8`：扇形弧光分支（径向弧线 alpha + 加色），参数走现有 `gMiscFloat4`（x=强度/进度）。仪式柱水晶复用 `FX_EYE`，不新增分支。根签名与 `SharedTypes.h` **不改**。

### 4.4 `Demos/C8_LitShapes/ProceduralAudio.h/.cpp`
- 新合成：`PlaySwing`（噪声 whoosh）、`PlayMeleeHit`（闷击）、`PlayBoltFire`（高音发射）、`PlayEnemyDeath`（骨裂）、`PlayZombieDeath`（低吼衰减）、`PlayPylonHit`、`PlayPylonBreak`（和弦爆裂）、`PlayVictory`（上行琶音）。沿用 8 个一次性 voice 预算，超出丢弃最旧。

### 4.5 `tools/blender_assets.py` + 资产
- 新 `build_ritual_pylon(b)`：石基座（叠级 box）+ 3 片石鳍 + 水晶尖塔（收拢斜切 box），材质组 `stone`（深灰）与 `crystal`（0.35,0.90,0.95 低粗糙）；高约 3.6m；注册进资产表并出 Workbench 预览图。
- 生成与转换（沿用既有管线）：
  ```
  blender --background --factory-startup --python tools/blender_assets.py -- --asset ritual_pylon --out Models/src/blender --preview .screenshots
  python tools/glb_to_model.py Models/src/blender/ritual_pylon.glb Models/props/ritual_pylon --height 0 --prefix ritual_pylon
  ```
- `build_C8.bat` 已整体复制 `Models\props\*`，**无需修改**。

### 4.6 文档
- `README.md`：操作表（J/左键、K/右键）、规则与节奏（战斗/仪式柱/补员/计分/通关）、小地图、已知限制更新。
- `AGENTS.md`（原开发指南）：新系统与架构约定（碰撞体来源、事件清单、6 值记录格式、FX_SLASH）。

## 五、假设与决策
- 保留昼夜循环、三档难度、冲刺无敌帧等全部既有系统，不做破坏性重构；根签名与共享结构零改动（项目硬约束）。
- 骷髅浮空但同样与碰撞体求交（简化，且石柱/树木普遍高于骷髅悬浮高度）。
- 镜头不与道具做碰撞（列为已知限制）；敌人用推出式滑移而非寻路，可能贴大道具边缘（可接受，陵墓落点本身带 7m 净空）。
- 不做火球弹反/格挡、不做手柄支持（可作后续迭代）。
- 仪式柱落点确定性生成：同一难度每局布局相同，便于练习与速通比较。
- 仪式柱**仅近战可摧毁**（魂火弹命中仅爆点不掉血），防止在 11m 守卫触发半径外远程狙击绕过守卫机制。
- 近战判定沿**移动/冲刺朝向**（静止保持最后一次方向），与魂火弹的镜头朝向瞄准相互独立：近战贴身、远程瞄准的双系统。

## 六、验证步骤
1. `build_C8.bat` 构建 Debug|x64 通过，无编译错误。
2. 从 `bin/` 启动，D3D12 调试层无报错；退出时 DXGI 调试无泄漏告警。
3. 实机/截图自动化（沿用既有 SetWindowPos+AppActivate 模式）逐项确认：
   - 菜单新文案；开局可走出圆环、穿过墓碑间，碰撞滑移正常、无法越出 65m 边界；
   - J/左键挥剑：判定沿移动朝向、静止保持最后方向；弧光、命中火花、僵尸击退、击杀计数与下沉死亡动画；
   - K/右键魂火弹：冷却、青色拖尾、击杀骷髅、撞墓碑爆点；命中仪式柱仅爆点不掉血（柱只能近战摧毁，守卫波次不可被远程绕过）；
   - 火球被墓碑拦截爆点（掩体有效）；被击杀敌人 4s 左右补员重生；
   - 靠近仪式柱触发守卫波次；打柱 HP 圈递减、摧毁后焦痕+计数+雾色变化；
   - 小地图元素齐全；暂停/重开/返回菜单（M）流程不回归；
   - 通关：摧毁全部柱子 → Victory 结算、最佳时间写入；重启后记录正确读回。
4. 回退测试：移走 `bin\Models\props\ritual_pylon` 后游戏正常启动，仪式柱为程序化回退外观。
5. 旧档兼容：3 值 `best_score.txt` 能迁移读取；新 6 值格式往返正确。
6. 同步更新 README/CODEBUDDY 后收尾。
