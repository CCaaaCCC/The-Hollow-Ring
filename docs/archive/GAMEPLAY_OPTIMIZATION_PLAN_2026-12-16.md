# The Hollow Ring — 玩法优化定稿实施计划

> **历史文档（已归档，2026-12-16；原 `docs/GAMEPLAY_OPTIMIZATION_PLAN.md`）**：G1–G4 已实施完成（当前规则与测试说明见 [README.md](../../README.md)）；文中“定稿实施计划”“任务开始前工作区改动”等状态均已被后续实现取代，不再作为当前实现依据。

> **文档状态**：定稿可执行实施计划（基于 `docs/GAMEPLAY_DESIGN_REVIEW.md` 评审、全量源码交叉核查与需求方 5 项决策拍板生成）  
> **适用范围**：`Demos/C8_LitShapes/`（模拟、输入、可视同步、HUD、无头测试）、`README.md`、`tools/run_selftest.bat`  
> **权威依据**：当前已实现事实以源码与 `README.md` 为准；工程规范与禁止事项以 `AGENTS.md` 为准；`docs/GAMEPLAY_DESIGN_REVIEW.md` 保留作为前期静态评审记录。  
> **工作区保护**：任务开始前工作区存在未提交改动 `M Demos/C8_LitShapes/LitShapesApp.cpp`（调整 `GraphicsMemory::Commit()` 与 `ExecuteCommandLists()` 顺序）。后续任何阶段实施时**严禁覆盖、回滚或丢失该改动**。

---

## 0. 已拍板的设计决策与边界

| 编号 | 决策议题 | 已确认结论 |
|---|---|---|
| **D1** | 交付策略与分期 | 先输出本定稿任务级实施计划；后续编码按 **G1 → G2 → G3 → G4** 四个独立阶段推进，每阶段单独构建、跑通 3×3 无头回归并做实机验收，不一次性全量堆叠。 |
| **D2** | 近战前摇与移动手感 | 引入短前摇 + 多帧扫掠有效窗 + 输入缓冲；**挥剑全过程保持 100% 正常移动速度（`8.0 m/s`）**，仅在挥剑动作期内锁定角色与刀光朝向，保证边退边砍风筝手感流畅。 |
| **D3** | 格挡底层判定修复 | 启用 `SurvivalGame.h` 中已声明但未接线的 `BlockRadius = 1.9f` 作为正面护盾拦截半径（先于 `1.0m` 肉体受击圈结算），并加入短暂**招架连发保护窗**（普通格挡 `0.18s` / 完美弹反 `0.25s`），消除 Boss 三连发“弹一吃二”问题。 |
| **D4** | 破柱商店经济与 Build 规则 | 采用 **强流派取舍方案（选项 A）**：每间商店刷出 3 张不重复强化卡，**每店限购 1 张核心强化**；原有属性强化设 `MaxLevel = 3`，新增 3 枚行为符印（`MaxLevel = 1`）；同时提供不占核心卡名额的 **重随选项（Reroll，2 碎片起）** 与 **修补回血（Mend，4 碎片回 1 血，每店限 1 次）** 消化中后期富余碎片。 |
| **D5** | 成绩与核心目标定位 | **保留「想速通看 `BEST CLEAR` 时间、想刷分故意在墓园多杀怪久留看 `BEST SCORE`」的双轨制**（维持 `best_score.txt` `v2` 格式不变）。机制设计须同时服务两条轨道，且严禁引入“残血柱原地挂机干等天黑”的消极刷资源设计。 |

### 本计划明确不做（Non-Goals）

1. **不改 D3D12 根签名与 `Shaders/SharedTypes.h` 共享布局**；不新增 `.hlsl` 文件（优先复用现有 `GameFX.hlsl` 的 13 种 `FxType` 与 `PerObjectCB::gMiscUint4 / gMiscFloat4`）。
2. **不新增 Blender 模型资产或重导 `player_rig.txt`**；近战时序直接对齐现有 `0.40s` `Clip Attack` 骨骼动画关键帧。
3. **不扩大全局敌人固定渲染池容量**（保持 `MaxEnemies = 6`、`MaxZombies = 3`、`MaxWardens = 3`、`MaxLiches = 2`、`MaxHexes = 4`），满槽位守卫通过远端征调机制解决。
4. **不重做 `DifficultyAt()` 既有五档时间轴与基础怪物数值**，避免破坏历史平衡基线。

---

## 1. 源码核查基线与关键问题清单

除 `docs/GAMEPLAY_DESIGN_REVIEW.md` 已指出的核心体验问题外，源码交叉核查确认了以下 **5 个底层缺陷与实现陷阱**，已全部纳入本计划对应阶段解决：

1. **`BlockRadius` 未接线 + 无连弹保护（G1-3 修复）**  
   `SurvivalGame.h:496` 定义了 `BlockRadius = 1.9f`，但 `SurvivalGame.cpp::UpdateFireballs()` 仅在 `distSq <= (PlayerRadius + FireballRadius)^2`（`1.0m`）内检查 `mPlayer.Blocking`，且弹反后立刻置 `mPlayer.Blocking = false`、无保护帧，导致视觉护盾外圈失效且无法应对多发齐射。
2. **近战范围强化与刀光特效脱节 + 角度余弦越界隐患（G1-2 / G3-1 修复）**  
   `MeleeArcCosValue()` 无等级上限（角度超 180° 后 `cos` 反转缩圈）；`ActorVisuals.cpp::UpdateSlashVisual()` 刀光固定 `5.0 × 5.0m`，购买 `WIDE ARC` 后视觉刀光远小于真实扇形半径。
3. **冲锋预警红线长度失真与 Boss 战导航缺失（G1-4 修复）**  
   - 墓卫实际冲锋距离 `16.0 × 0.9 = 14.4m`（含碰撞半径约 `16m`），`mWardenTelegraphs` 仅绘制 `13.0m`；Boss 冲锋 `15.0 × 0.7 = 10.5m`，`mBossTelegraph` 却绘制 `12.0m`。  
   - 仪式柱位于 `r = 32–58m`，Boss 固定刷在 `(0, 0)`；进入 `BossIntro / BossFight` 后顶部方位导航条直接消失（`Hud.cpp:129` 仅判断 `GamePhase::Purify`），且中心 `r < 23.3m` 内无静态碰撞体，10.5m 短冲锋不易触发撞墙交互。
4. **环境怪满池导致中后期仪式柱“零守卫”（G4-1 修复）**  
   Standard 75s 后（Nightmare 36–60s 后）环境刷怪常驻占满 6 骷髅 + 3 僵尸槽位，`UpdatePylons()` 调用 `FirstFreeZombieSlot()` / `FirstFreeEnemySlot()` 返回 `-1`，触发守卫时仅闪红光不刷怪。
5. **无头测试 `ComputeBot()` 的近战瞄准脱钩（G1-5 同步更新）**  
   `SurvivalGame.cpp::ComputeBot()` 在贴近仪式柱挥剑时 `out.AimX/Z` 仍指向远处敌人。旧逻辑因“挥剑方向 = 移动方向”侥幸命中柱子；G1 改为镜头/瞄准方向挥剑后，必须同步修正 `ComputeBot()` 在破柱近战时的 `Aim` 目标，否则 3×3 无头回归矩阵会失真挂掉。

---

## 2. 全局工程不变量（所有阶段必须遵守）

1. **模拟层纯净性**：所有游戏规则、计时器、缓冲状态、商店规则与随机抽取均写在 `SurvivalGame.h/.cpp`，不引入任何 D3D12、ImGui、Win32 输入或 `ProceduralAudio` 依赖。
2. **确定性与 `StateHash` 完整性**：凡影响后续模拟步走向的新增状态字段（如近战阶段、共鸣计时、符印赋能计时、商店限购/重随计数、柱子守卫类型）必须：
   - 在 `ResetRun()` 中显式清零；
   - 由 `mRng` 唯一驱动随机性（UI 层不得消费 `mRng`）；
   - 加入 `RunHeadless()` 的 `StateHash` 计算，保证 `DETERMINISM` 两次同种子运行哈希完全一致。
3. **固定渲染池复用**：运行期 `Update*Visuals()` 只修改既有 `RenderItem` 的 `Visible`、`World`、`Mat`、`FxType`、`FxParams`，严禁每帧新建 GPU 资源或 `RenderItem`。
4. **双轨制体验校验**：每项改动均需检查：
   - **速通轨（`BEST CLEAR`）**：是否支持高技巧玩家快速破柱、压缩 Boss 击杀时间，不强制锁柱等待；
   - **刷分轨（`BEST SCORE`）**：是否给主动清守卫、猎杀精英、夜间缠斗的玩家提供合理的碎片出口与分数回报，且不奖励原地消极挂机。

---

## 3. Phase G1：战斗操控意图统一、格挡修复与高优可读性（第一优先级切片）

> **阶段目标**：彻底解决“准星与剑盾方向割裂”“连点吞输入”“弹反判定贴肉且怕连弹”“Boss 新星无地面预警圈”四大基础体验硬伤。无需新增任何模型、Shader 或材质。

### G1-1：统一剑击/格挡朝向与移动解耦

- **改动位置**：
  - `Demos/C8_LitShapes/SurvivalGame.h`（`Player` 结构体、`Step()` / `UpdatePlayer()` 签名）
  - `Demos/C8_LitShapes/SurvivalGame.cpp`（`Step()`、`UpdatePlayer()`、`UpdateFireballs()`）
  - `Demos/C8_LitShapes/ActorVisuals.cpp`（`UpdateSlashVisual()`、`UpdateDefenseVisuals()`）
  - `Demos/C8_LitShapes/VisualSync.cpp`（`UpdatePlayerVisuals()` / `UpdateKnightVisuals()` / `UpdateSkinnedPlayerVisuals()`）
- **规则与做法**：
  1. 在 `SurvivalGame::Player` 中新增 `float AttackYaw = 0.0f;`（记录当次挥剑锁定的世界水平朝向）。
  2. **格挡朝向**：
     - 当 `mPlayer.Blocking == true` 时，若 `Length2(aimX, aimZ) > 0.05f`，在 `Step()` / `UpdatePlayer()` 中将 `mPlayer.Yaw = std::atan2(aimX, aimZ)`；若无有效 `aim` 输入则保持当前 `mPlayer.Yaw`。
     - `UpdateFireballs()` 的正面格挡夹角判定与 `UpdateDefenseVisuals()` 的 `mShieldArc` 朝向统一读取该更新后的 `mPlayer.Yaw`（即镜头水平朝向）。
     - 玩家按住 `Q` / 鼠标中键格挡时，WASD 依然按镜头相对方向移动（移速 `×0.45` 不变），实现**面向准星举盾横移/后撤**。
  3. **挥剑朝向与 100% 移速保持（D2）**：
     - 挥剑启动瞬间，若 `Length2(aimX, aimZ) > 0.05f`，锁定 `mPlayer.AttackYaw = std::atan2(aimX, aimZ)`，否则取 `mPlayer.Yaw`。
     - 在挥剑动作展示窗口内（`Windup + Active` 以及 `Recover` 前 `0.14s`，合计 `0.30s`，除非玩家正在 `Dash`），将 `mPlayer.Yaw` 锁定为 `mPlayer.AttackYaw`，但 **`UpdatePlayer()` 的位移速度保持 100% `PlayerSpeed * mHexSlow`（不施加任何挥剑减速）**。
     - `UpdateSlashVisual()` 使用 `player.AttackYaw` 旋转 `mSlashArc`，彻底消除后退风筝挥剑时“刀光朝后、判定朝前”的撕裂感。

### G1-2：三段式近战状态机、输入缓冲与刀光尺寸同步

- **改动位置**：
  - `Demos/C8_LitShapes/SurvivalGame.h/.cpp`
  - `Demos/C8_LitShapes/ActorVisuals.cpp`（`UpdateSlashVisual()`）
  - `Demos/C8_LitShapes/GameFlow.cpp`（事件处理）
- **状态与基准参数**：
  - 新增枚举 `enum class MeleePhase { Idle, Windup, Active, Recover };`
  - 常量参数（对齐 `Models/player_skinned/player_rig.txt` 中 `0.40s` `Clip Attack` 关键帧）：
    - `MeleeWindupTime = 0.07f`（抬手蓄力，约 8.4 个固定步，期间不结算伤害）
    - `MeleeActiveTime = 0.09f`（`0.07s -> 0.16s` 持续扇形扫掠有效窗，约 11 个固定步）
    - `MeleeCooldownTime = 0.45f`（总冷却保持 `0.45s` 不变，即 `Recover = 0.29s`）
    - `MeleeBufferWindow = 0.14f`（冷却剩余 `<= 0.14s` 时按下挥剑，记入 `mBufferedMelee = true`）
- **去重扫掠与打断规则**：
  1. 挥剑进入 `Windup` 时立即发出 `EventType::MeleeSwung`（驱动 `TriggerPlayerAction("Attack")` 与挥剑音效 `PlaySwing()`），重置当次挥击命中掩码（`mMeleeHitSkulls / Zombies / Wardens / Liches / Pylons = 0`，`mMeleeHitBoss = false`，`mMeleeEmittedHit = false`）。
  2. `Active` 阶段每个固定步以当前玩家位置 `(mPlayer.X, mPlayer.Z)` 与锁定的 `mPlayer.AttackYaw` 执行扇形检测：
     - 同一目标在单次挥击内仅扣血/受击退一次（通过位掩码去重），解决单帧瞬时判定漏掉切入敌人的问题，也杜绝多帧重复扣血；
     - `EventType::MeleeHit` 在单次挥击首次命中任意有效目标时发出一次（避免单刀重复震屏和叠加音效），`PylonDamaged` 与各击杀事件按实际目标正常发出。
  3. **输入缓冲**：当 `mMeleeCooldown > 0.0f && mMeleeCooldown <= MeleeBufferWindow` 且收到 `meleeRequested` 时，置 `mBufferedMelee = true`；当 `mMeleeCooldown` 归零的同一固定步自动消费 `mBufferedMelee` 并以**当步最新 `aimX, aimZ`** 启动新一轮挥剑。
  4. **取消优先级（安全优先）**：
     - `TryDash()` 与 `TryUltimate()` 可随时取消 `Windup / Active / Recover`（将 `mMeleePhase = MeleePhase::Idle`；在 `GameFlow.cpp` 收到 `DashStarted` / `UltimateCast` / `PlayerHit` 时将 `mSwingTimer = 0.0f` 隐藏残余刀光）。
     - `Windup` 与 `Active`（前 `0.16s`）期间暂不举盾，进入 `Recover` 后若按住格挡键可立即举盾。
     - `SetPaused(true)`、`OpenShop()`、`BeginBossIntro()`、`PlayerHit` 时清空 `mBufferedMelee = false`。
  5. **刀光范围同步**：
     - `SurvivalGame` 公开 `float GetMeleeRange() const { return MeleeRangeValue(); }`；
     - `ActorVisuals.cpp::UpdateSlashVisual()` 将 `mSlashArc` 的 XZ 缩放由硬编码 `5.0f` 改为 `5.0f * (mGame.GetMeleeRange() / SurvivalGame::MeleeRange)`，使 `WIDE ARC` 强化实时体现在刀光尺寸上。

### G1-3：启用 `BlockRadius` 正面护盾判定与招架连弹保护（D3）

- **改动位置**：`Demos/C8_LitShapes/SurvivalGame.h/.cpp`（`UpdateFireballs()`、`Step()`、`ResetRun()`）
- **规则与做法**：
  1. 新增常量：
     - `ParryGraceNormal = 0.18f`
     - `ParryGracePerfect = 0.25f`
  2. 新增私有成员 `float mParryGraceTimer = 0.0f;`（**不使用** `mInvulnerableTimer`，避免触发玩家受击红闪材质与 HUD `VEIL` 字样）。
  3. 在 `UpdateFireballs()` 处理未反射敌方火球时，拆为两级几何判定：
     - **第一级：正面护盾弧面拦截**（当 `mPlayer.Blocking || mParryGraceTimer > 0.0f`）：
       - 计算火球位移线段到玩家中心距离平方 `distSq`；
       - 若 `distSq <= BlockRadius * BlockRadius`（`1.9m`），且火球位于 `mPlayer.Yaw` 正面 `±60°`（`dot >= BlockArcCos`）**且火球速度朝向护盾正面**（`fireball.VelX * facingX + fireball.VelZ * facingZ < 0.0f`，防止背后穿身误判）：
         - 若 `mPlayer.Blocking`：执行既有弹反逻辑（瞄准发射者反弹、区分 `PerfectBlock` 与 `BlockSuccess`），并设置 `mParryGraceTimer = perfect ? ParryGracePerfect : ParryGraceNormal`；
         - 若 `!mPlayer.Blocking && mParryGraceTimer > 0.0f`（处于刚完成弹反后的连发保护窗内）：直接将该紧随其后的重叠火球偏转消散（`fireball.Active = false; PushEvent(EventType::FireballBurst, ...)`），不扣血、不重复加魂火、不重置冷却。
     - **第二级：肉体受击圈判定**：
       - 未被正面护盾拦截的火球（如侧面/背面来袭，或未举盾），继续走原有 `distSq <= (PlayerRadius + FireballRadius)^2`（`1.0m`）受击逻辑。

### G1-4：Boss 新星蓄力地面预警、冲锋撞墙破防与 HUD 可读性补齐

- **改动位置**：
  - `Demos/C8_LitShapes/SurvivalGame.h/.cpp`（`Boss` 状态、`UpdateBoss()`、`TryMelee()`）
  - `Demos/C8_LitShapes/ActorVisuals.cpp`（`UpdateBossVisuals()`、`UpdateWardenVisuals()`）
  - `Demos/C8_LitShapes/GameFlow.cpp`（撞墙事件反馈）
  - `Demos/C8_LitShapes/Hud.cpp`（Boss 顶部导航指引、昼夜时段 HUD 行）
- **规则与做法**：
  1. **Boss 新星 1.2s 蓄力预警圈（零 HLSL 改动双态复用）**：
     - 在 `ActorVisuals.cpp::UpdateBossVisuals()` 中：当 `boss.Active && boss.State == BossState::NovaWindup` 时：
       - 启用 `mBossNovaRing->Visible = true`；
       - 临时切换 `mBossNovaRing->FxType = 3`（`FX_TELEGRAPH`），固定缩放到**真实伤害直径 `BossNovaRadius * 2.0f`（`14.0 × 14.0m`）**，位置跟随 `(boss.X, 0.045f, boss.Z)`；
       - `FxParams.z = Clampf(boss.StateTimer / SurvivalGame::BossNovaWindup, 0.0f, 1.0f)`，`FxParams.x = 1.0f + 1.1f * FxParams.z`（蓄力越满外圈与内扫环越亮）。
     - 蓄力结束结算伤害并发出 `EventType::BossNova` 后，`mBossNovaTimer = 0.80f` 期间将 `mBossNovaRing->FxType = 10`（`FX_NOVA`）切回冲击波扩散淡出表现。
  2. **Boss 三阶段冲锋距离对齐与撞墙破防硬直**：
     - 将 `BossChargeTime` 由 `0.70f` 微调为 `0.85f`（冲锋行程 `15.0 × 0.85 = 12.75m`，使其在仪式环边缘交战时能稳定够到 `r = 23.3m` 石柱圈），并将 `UpdateBossVisuals()` 中 `mBossTelegraph` 绘制长度统一设为 `12.8f`；同步将 `UpdateWardenVisuals()` 中 `mWardenTelegraphs` 长度由 `13.0f` 修正为 `14.5f`（匹配墓卫 `14.4m` 真实行程）。
     - 新增常量 `BossWallRecoverTime = 2.2f`（普通冲锋结束恢复仍为 `BossRecoverTime = 1.0f`）与 `Boss::WallStaggered` 布尔标记（或 `BossState::WallStagger`）及 `EventType::BossStaggered`：
       - 当 Boss 在 `BossState::Charge` 撞上静态障碍或世界边界（`hitWall == true`）时：发出 `EventType::BossStaggered`（触发岩石崩裂粒子爆点、中度震屏与 `PlayPylonHit` 撞击音），进入 `2.2s` 眩晕恢复（`UpdateBossVisuals` 中 Boss 前倾低头、核心急促闪烁）；
       - **战术回报**：在 `WallStagger` 期间，玩家**近战**命中 Boss 额外造成 `+1` 破防伤害（同时利好速通玩家冒险引诱撞柱压时间！）。
  3. **Boss 方位导航与昼夜 HUD 状态行**：
     - `Hud.cpp` 顶部导航面板：在 `GamePhase::BossIntro || GamePhase::BossFight` 时不隐藏，改为指向 `(0, 0)`（`BossIntro`）或 `(boss.X, boss.Z)`（`BossFight`），文案显示 `THE HOLLOW KING   XX m`（紫红色箭头与边框），解决玩家在 `32–58m` 破完尾柱找不到 Boss 方向的问题。
     - `Hud.cpp` 左上状态栏：在 `TIME` 下方增加一行紧凑昼夜指示（基于 `mGame.GetDayTime()`）：
       - `[0, 52s)`：`CYCLE      DAY (XXs -> DUSK)`（暖白/淡金）
       - `[52, 60s)`：`CYCLE      DUSK (NIGHT RISING)`（琥珀橙）
       - `[60, 112s)`：`CYCLE      NIGHT (XXs -> DAWN)`（幽蓝紫）
       - `[112, 120s)`：`CYCLE      DAWN (LIGHT BREAKS)`（青白）

### G1-5：无头 Bot 同步与 G1 定向回归测试

- **改动位置**：`Demos/C8_LitShapes/SurvivalGame.cpp`（`ComputeBot()`）、`Demos/C8_LitShapes/SurvivalGameTests.cpp`
- **做法与验收断言**：
  1. 在 `ComputeBot()` 中：当玩家处于存活仪式柱近战范围内且准备挥剑（`enemyDist >= 2.8f && hasTarget && pylonDist < MeleeRange + PylonRadius + 0.2f`）时，若本帧触发近战或处于近战前摇/有效帧，将 `out.AimX/Z` 指向该仪式柱 `(targetX - player.X, targetZ - player.Z)`。
  2. 在 `SurvivalGameTests.cpp` 中扩展/新增定向测试（并入 `INPUTTEST` / `BLOCKTEST` / `M6M7TEST` 或新增 `COMBATTEST`）：
     - **静止转镜头挥剑与格挡断言**：玩家先向 `-Z` 移动使旧朝向朝南，随后停步并将 `aim` 指向 `+Z`：验证 `+Z` 方向的敌人可被近战命中、`+Z` 飞来的火球可被 `1.9m` 正面护盾弹反，且连发第 2 枚正面重叠火球在 `ParryGrace` 内不会扣血。
     - **近战前摇与缓冲断言**：触发挥剑后第 1 步（`< 0.07s`）目标未扣血，进入 `[0.07s, 0.16s]` 后精确扣血一次；在冷却剩余 `0.10s` 时注入单帧 `meleeRequested`，后续固定步无需再次按键即可自动挥出第二剑；前摇期间触发 `Dash` 可取消本次伤害结算。
     - **Boss 撞墙硬直断言**：在 Boss 冲锋路径前方放置静态圆形碰撞体，验证撞击后进入 `2.2s` `WallStagger` 且近战命中享受 `+1` 破防伤害。

---

## 4. Phase G2：现有系统联动（弹反共鸣柱 + 双向诅咒法阵）

> **阶段目标**：不加新怪、不加新键位，让“完美弹反 ↔ 仪式柱推进”与“巫妖诅咒法阵 ↔ 近战追击怪”产生明确的高风险高回报互动。

### G2-1：完美弹反共鸣仪式柱（断点修正版）

- **改动位置**：
  - `Demos/C8_LitShapes/SurvivalGame.h/.cpp`（`Pylon` 结构体、`UpdateFireballs()`、`TryMelee()` / 近战有效帧、`UpdatePylons()`、`StateHash`）
  - `Demos/C8_LitShapes/ActorVisuals.cpp`（`UpdatePylonVisuals()`）
  - `Demos/C8_LitShapes/GameFlow.cpp`（共鸣触发与共鸣破击视听反馈）
- **规则与基准参数**：
  - 常量：
    - `PylonResonanceRadius = 12.0f`（覆盖 `11m` 守卫圈外沿容错）
    - `PylonResonanceDuration = 4.5f`（足够从 10–12m 外绕开障碍跑近挥剑）
    - `PylonResonanceShockRadius = 3.8f`、`PylonResonanceKnockback = 8.5f`
  - `Pylon` 新增字段：`float ResonanceTimer = 0.0f;`
  - **触发逻辑**：
    1. 当玩家达成 **完美弹反（`PerfectBlock`）** 时，搜索距离玩家 `<= 12.0m` 的最近存活仪式柱：
       - 若存在：刷新该柱 `pylon.ResonanceTimer = PylonResonanceDuration`（最多保留 1 层，重复完美弹反刷新时长）；
       - **首段即时削减**：若 `pylon.Health > 1`，立即削去该柱 `1 HP`（最低保留 `1 HP`，严守“仪式柱最终必须由近战击碎”的核心规则）；
       - 发出 `EventType::PylonResonated`（柱顶迸发青白魂火花 + `PlayPylonHit` 共鸣清音）。
    2. **近战引爆共鸣**：当 `pylon.ResonanceTimer > 0.0f` 时，玩家近战命中该仪式柱：
       - 消耗 `pylon.ResonanceTimer = 0.0f`；
       - 本刀对该柱额外造成 **`+1` 爆发伤害**（加上弹反瞬间的 1 点削血，一次完美弹反联动总计贡献 `+2` 破柱进度，在攻击力 Lv0 / Lv1 / Lv2 / Lv3 全档位下均能稳定少砍 1–2 刀，彻底消除整数伤害断点死区！）；
       - 同时以柱子为中心触发 `3.8m` **共鸣震退波**，将柱周僵尸、骷髅与非冲锋态墓卫向外强力推开（僵尸置入短暂 `Recover`），让“弹反后冲进怪堆砸柱子”既安全又极具爽感（发出 `EventType::PylonResonanceBurst`）。
- **视觉复用（零新增资源）**：
  - `UpdatePylonVisuals()` 中，当 `pylon.ResonanceTimer > 0.0f` 时，柱顶 `Crystal` 切为 `eyeGlow` / 高亮青白材质并以 `14 Hz` 脉动放大，地面 `Ring` 亮度翻倍，清晰提示玩家“快去补一剑引爆”。

### G2-2：诅咒法阵双向战场地形化

- **改动位置**：`Demos/C8_LitShapes/SurvivalGame.h/.cpp`（新增 `bool IsInActiveHex(float x, float z) const`；修改 `UpdateZombies()`、`UpdateWardens()`）
- **规则与基准参数**：
  - 保留法阵对玩家的既有规则（`1.4s` 预警、`4.0s` 生效、半径 `3.2m`、玩家移速 `×0.55` 且禁冲刺）。
  - 新增常量：`HexEnemySlowScale = 0.65f`（敌人减速 `35%`）。
  - **双向交互**：
    1. 生效期法阵内的 **僵尸（`ZombiePhase::Chase / Recover`）** 与 **游走态墓卫（`WardenPhase::Stalk`）** 移动速度乘以 `HexEnemySlowScale (0.65f)`；
    2. **冲锋墓卫陷阵惩罚**：处于 `WardenPhase::Charge` 的墓卫踏入生效法阵时，`PhaseTimer` 按 `2.0x` 速率加速消耗（冲锋有效射程缩短约一半），且冲锋结束后的 `Recover` 延长 `+0.4s`。
    3. 投射物、骷髅浮空编队与悬浮巫妖自身不受地面泥沼法阵减速，保持远程压迫力，防止法阵退化为玩家的免费无脑安全屋。

### G2-3：G2 定向测试

- `SurvivalGameTests.cpp` 新增：
  - **共鸣柱断言**：在 `(0, 8)` 放置 `6 HP` 仪式柱，玩家在 `(0, 0)` 完美弹反一枚火球 → 验证柱子 HP 变为 `5` 且 `ResonanceTimer > 0` → 玩家跑近挥出一剑（基础伤害 1）→ 验证柱子再扣 `2 HP`（剩余 `3 HP`）且柱旁测试僵尸被震退。
  - **法阵双向减速断言**：放置一枚已过 `1.4s` 预警期的激活法阵与一只追击僵尸，对比无阵与有阵下 `1.0s` 内僵尸推进距离，验证有阵推进距离显著缩短（约 `0.65x`）。

---

## 5. Phase G3：局内 Build 流派化与破柱商店重构（选项 A）

> **阶段目标**：把商店从“有什么买什么的正向属性堆叠”升级为**有取舍成本的流派构筑**，同时通过“重随 + 回血”副槽完美承接刷分玩家猎杀精英获得的富余碎片（D4、D5）。

### G3-1：强化等级上限、单店限购 1 卡与碎片消耗副槽

- **改动位置**：
  - `Demos/C8_LitShapes/SurvivalGame.h/.cpp`（`UpgradeKind`、`OpenShop()`、`TryBuyUpgrade()`、新增 `TryRerollShop()` / `TryMendInShop()`、`StateHash`）
  - `Demos/C8_LitShapes/Hud.cpp`（`##shop` 界面）
  - `Demos/C8_LitShapes/GameFlow.cpp`（商店快捷键与音效）
- **商店核心规则**：
  1. **等级上限表（`GetUpgradeMaxLevel(UpgradeKind)`）**：
     - 7 项基础数值强化（`Blade`、`Reach`、`Bolt`、`Dash`、`Vitality`、`Soul`、`Guard`）：**`MaxLevel = 3`**（价格 `3 / 5 / 7` 碎片；`Reach` 上限 3 级对应半径 `3.55m`、扇形 `±85°`，彻底根除 `cos` 越界问题）。
     - 3 项新增行为符印（见 G3-2）：**`MaxLevel = 1`**（一次性质变被动，固定价格 **`4` 碎片**）。
     - 已达 `MaxLevel` 的强化在 `OpenShop()` 与 `TryRerollShop()` 抽卡时**自动排除出候选池**，绝不刷出废卡。
  2. **单店限购 1 张核心强化卡（`mShopCoreBought`）**：
     - 每次进入 `GamePhase::Choosing` 时置 `mShopCoreBought = false`、`mShopRerollCount = 0`、`mShopMendUsed = false`。
     - 成功调用 `TryBuyUpgrade(slot)` 购买任一槽位后，置 `mShopCoreBought = true`（本店其余强化卡按钮置灰并显示 `CHOSEN FOR THIS PYLON`，玩家可继续使用回血副槽或按 `Space` 继续战斗）。
  3. **碎片消耗副槽（不占用核心卡名额）**：
     - **重随祭品 `REROLL SPOILS`（快捷键 `4` 或按钮）**：仅在尚未购买本店核心卡（`!mShopCoreBought`）且未满级候选种类 `> 3` 时可用；费用为 `2 + mShopRerollCount` 碎片（`2 -> 3 -> 4...`），由 `mRng` 重新抽取 3 张不重复卡片（优先避开重随前的卡面）。
     - **修补躯壳 `MEND VESSEL`（快捷键 `5` 或按钮）**：固定消耗 **`4` 碎片**，回复 `+1` 点生命；仅在 `!mShopMendUsed && mHealth < mMaxHealth` 时可用（每店限购 1 次）。
     - *双轨制协同效果*：速通玩家只捡顺路碎片买 1 张 3–4 碎片核心卡即走；刷分/稳健玩家主动清精英攒 8–12 碎片，进店既能 **Reroll 搜核心符印** 又能 **Mend 续航再战夜晚**，每颗碎片直到最后一根柱子都有高价值。

### G3-2：三枚跨系统行为符印（Signets）规格

在 `UpgradeKind` 中新增 3 个枚举项（均复用现有粒子、材质与音效，零新资产）：

| 枚举 / 名称 | 费用 / 上限 | 精确触发与结算规则 | 流派身份与联动 |
|---|---|---|---|
| `UpgradeKind::Riposte`<br>**RIPOSTE SEAL** | 4 碎片<br>Lv 1 | 达成 **完美弹反** 时赋予玩家 `mRiposteTimer = 4.0f`（剑身魂火灯笼高亮脉动）。期间下一次近战进入 `Active` 时消耗该状态：本剑伤害 **`+1`**、有效半径 **`×1.35`**、击退冲量 **`×1.8`**，并将命中的僵尸与非死亡墓卫强制打入 `Recover` 硬直（对共鸣仪式柱可叠加触发！）。 | **弹反近战流**：远处骷髅开火 → 完美弹反 → 反手一记强化重斩劈飞贴脸尸群或重创 Boss。 |
| `UpgradeKind::VolatileReturn`<br>**VOLATILE RETURN** | 4 碎片<br>Lv 1 | 被玩家格挡/弹反回去的火球（`fireball.Reflected == true`）命中任意敌人或 Boss 时，以命中点为中心引发 **`2.6m` 魂火爆破**，对半径内所有活动敌人额外造成 **`1` 点爆破伤害**（主目标合计受 `1+1=2` 点伤害，可直接秒杀后期 2 血骷髅与 2 血僵尸！），触发青色火花爆点。 | **纯弹反炮台流**：在密集骷髅阵与 Boss 弹幕战中把防御转化为高额范围清场。 |
| `UpgradeKind::VeilConduit`<br>**VEIL CONDUIT** | 4 碎片<br>Lv 1 | 玩家在冲刺期间（`mPlayer.DashTime > 0.0f`）穿过未反射的敌方火球并将其吞噬时：立即获得 **`+0.22` 魂火**（受 `SOUL HARVEST` 加成），并立即返还 **`0.35s` 魂火弹冷却** 与 **`0.25s` 冲刺冷却**（冲刺冷却返还每次冲刺最多触发 1 次，防止钻 Boss 环弹无限无敌冲刺）。 | **机动游侠/大招流**：鼓励迎着火球侧前冲刺，高频倾泻魂火弹与 `E` 魂火新星。 |

### G3-3：G3 无头 Bot 适配与定向测试

- `RunHeadless()` 商店自动购买块自然兼容 `mShopCoreBought`（买完 1 张自动退出循环）；当 `mHealth < mMaxHealth && mShards >= 4` 时让 Bot 顺手调用 `TryMendInShop()`。
- `SurvivalGameTests.cpp` 新增商店与符印断言：
  - 单店买完第 1 张后第 2 次 `TryBuyUpgrade()` 必返回 `false`；`Lv 3` 属性卡与 `Lv 1` 符印升满后重随不再出现；`Reroll` 与 `Mend` 扣费、回血与确定性哈希一致。
  - 定向验证 `Riposte`（完美弹反 → 近战强化伤害+硬直）、`VolatileReturn`（弹反球命中触发 2.6m 溅射秒杀 2 血目标）、`VeilConduit`（冲刺吞火球涨魂火并减冷却）。

---

## 6. Phase G4：仪式柱种子化守卫路线与清卫双轨激励

> **阶段目标**：解决“每根柱子遭遇千篇一律”与“中后期满槽位不刷守卫”两个问题，同时用**可选清卫奖励**拉开速通路线与刷分发育路线的战术差异（D5）。

### G4-1：三种种子化仪式柱守卫原型 + 满池远端征调

- **改动位置**：
  - `Demos/C8_LitShapes/SurvivalGame.h/.cpp`（`Pylon` 结构体、`ResetRun()`、`UpdatePylons()`、`Kill*()`、`StateHash`）
  - `Demos/C8_LitShapes/Hud.cpp`（小地图仪式柱菱形配色/外圈标识）
- **守卫原型分配（由本局 `mRng` 在 `ResetRun()` 确定性生成，保证同一局至少覆盖 2–3 类）**：
  - `enum class PylonArchetype : uint8_t { BoneVolley = 0, RisenPack = 1, HexWard = 2 };`
  - **替换而非叠加既有守卫预算**：
    1. **`BoneVolley`（骨阵柱 — 小地图青底白边菱形）**：触发守卫时在柱周 `7–10m` 部署 `2` 只骷髅（初始 `AttackCooldown = 0.6s` 快速齐射）+ `1` 只僵尸（Relaxed 为 `2` 骷髅 `0` 僵尸）。适合弹反流（借齐射迅速触发 G2 共鸣破柱！）。
    2. **`RisenPack`（尸潮柱 — 小地图青底琥珀边菱形）**：触发守卫时在柱周 `5.5–8.5m` 破土唤起 `2–3` 只僵尸（按难度 `2 / 3 / 3`），无额外骷髅。适合近战/新星流范围清扫。
    3. **`HexWard`（咒缚柱 — 小地图青底紫边菱形）**：触发守卫时立即在玩家脚下预判点与柱子本体各布下 `1` 个 `HexZone`（复用 `mHexes` 池，不占怪物槽位！）+ 柱周唤起 `1` 只僵尸与 `1` 只骷髅。考验走位引怪（可利用 G2 双向法阵反制追兵）。
- **满槽位远端征调机制（不扩充 D3D12 渲染池）**：
  - 新增内部辅助 `AcquireZombieSlotForGuard()` / `AcquireSkullSlotForGuard()`：
    - 优先返回 `FirstFree*Slot()` 空槽；
    - 若空槽为 `-1`（中后期环境怪已满），查找当前距离玩家最远（`dist > 22.0f`）且**未处于 `Windup` 蓄力中**的环境骷髅/僵尸槽位，将其回收并在仪式柱周围重激活破土（取消其旧蓄力音，不计击杀、不掉碎片）。保证无论游戏进行到第几分钟，踏入仪式柱守卫圈**必定有鲜明的守卫遭遇**。

### G4-2：清卫净除奖励（服务双轨制决策）

- **规则**：
  - `Pylon` 记录本次守卫波次召唤的存活守卫关联标记（各敌人槽增加 `int8_t GuardPylonIndex = -1`）。
  - **不强制锁柱**：玩家依然可以像现在一样无视守卫强拆柱子（**速通轨**：利用冲刺/共鸣快速砸碎柱子进店或开 Boss，追求极限 `BEST CLEAR`）。
  - **清卫奖励（刷分/发育轨）**：若该柱已触发守卫，且玩家将该柱召唤的守卫**全部击杀**（无论在破柱前清完，还是破柱后顺手清完），触发 `EventType::GuardWaveCleared`：在最后一只守卫位置额外爆出 **`+2` 魂火碎片** 并奖励 **`+150` 净化加分**！

---

## 7. 验证协议、阈值校准与人工试玩清单

### 7.1 构建与无头回归命令（每阶段必跑）

所有阶段代码完成后，按 `AGENTS.md` 第 2 / 第 7 节规范执行：

```bat
:: 1. Debug|x64 构建并同步资源到 bin\
build_C8.bat

:: 2. 单组快速自测
pushd bin
LitShapes_debug64.exe --selftest --seed=20261209 --seconds=180 --preset=1
popd

:: 3. 3 难度 × 3 种子完整回归矩阵
tools\run_selftest.bat
```

- 新增定向测试项后，同步更新：
  1. `Demos/C8_LitShapes/SurvivalGameTests.cpp` 的输出摘要与总退出码判定；
  2. `tools/run_selftest.bat` 的 `findstr` 检查列表；
  3. `README.md` 的操作说明、数值表与无头断言表。
- **`THRESHOLDS` 处理纪律**：G1–G4 改变了 Bot 挥剑命中率、商店限购规则与清卫加分后，若 `RunSelfTest()` 中 `bounds[3]` 的分数/时间上下界因设计变更发生合理偏移，必须先人工核对 9 组 `kills / pylons / boss / score / time` 确认 Bot 正常破柱与通关、无死循环或卡死后，再按实测值显式更新 `bounds[3]` 与 `README.md` 说明，**严禁靠无限放宽阈值掩盖逻辑退化**。

### 7.2 真人窗口试玩验收清单（必须从 `bin\` 启动）

无头自测不覆盖手感与视觉，每阶段完成后须从 `bin\` 启动 `LitShapes_debug64.exe` 实机核验：

- [ ] **Phase G1 实机检查**：
  - 原地不动旋转鼠标镜头向四个方向挥剑 / 举盾：骑士朝向、青色刀光、护盾弧光是否 100% 跟随准星方向？
  - 按住 `S` 后退风筝僵尸并连续左键挥剑：后退移速是否保持 100% 无卡顿，同时骑士面向前方劈砍、冷却尾端连点不吞刀？
  - 前摇抬手瞬间按 `Shift` 冲刺：是否能干净打断挥剑并立即闪避？
  - 面对骷髅与 Boss 三连发按 `Q` 弹反：`1.9m` 正面护盾是否明显比旧版稳定跟手，且弹反三连发第一枚时不再被紧邻的第二枚白扣血？
  - Boss 三阶段释放新星：1.2s 蓄力期间地面是否清晰显示 `7m` 危险外圈边界与充能进度？引诱 Boss 冲锋撞上 `23.3m` 石柱是否触发 `2.2s` 破防硬直与额外近战伤害？
  - 破完最后一根远端仪式柱后，屏幕顶部是否出现指向 `THE HOLLOW KING` 的方向箭头与距离？左上 HUD 昼夜倒计时是否清晰易读？
- [ ] **Phase G2 实机检查**：
  - 在仪式柱附近完美弹反火球后，柱顶水晶是否高频脉动？`4.5s` 内跑过去补一剑是否明显削去大格血量并震开贴柱僵尸？
  - 把僵尸和墓卫拉进巫妖紫圈，是否肉眼可见其移速变慢？
- [ ] **Phase G3 实机检查**：
  - 破柱商店买完 1 张卡后其余卡是否正确锁定？富余碎片能否顺畅点击/按键触发 `REROLL` 与 `MEND`？
  - 分别体验 `RIPOSTE SEAL`、`VOLATILE RETURN`、`VEIL CONDUIT` 各一局，是否能明显感受到三种截然不同的战斗节奏？
- [ ] **Phase G4 实机检查**：
  - 小地图能否一眼分辨三种柱子守卫类型？后期（90s+）接近未触发柱子是否依然稳定刷出守卫？清完守卫爆出额外碎片与直接硬拆柱子速通的取舍是否清晰？

---

## 8. 里程碑执行总表

| 阶段 | 包含任务 | 主要改动文件 | 渲染/HLSL 风险 | 建议交付节奏 |
|---|---|---|---|---|
| **Phase G1** | G1-1 朝向统一（100% 移速）<br>G1-2 三段近战 + 缓冲 + 刀光缩放<br>G1-3 `BlockRadius` + 连弹保护<br>G1-4 Boss 新星预警/撞墙/导航 + 昼夜 HUD<br>G1-5 Bot 同步与 G1 自测 | `SurvivalGame.h/.cpp`<br>`VisualSync.cpp`<br>`ActorVisuals.cpp`<br>`GameFlow.cpp`<br>`Hud.cpp`<br>`SurvivalGameTests.cpp` | **零 HLSL / 零新池**<br>100% 复用现有 `RenderItem` 与 `FxType` | **第一轮立即实施**<br>（性价比最高、直接决定基础操作品质） |
| **Phase G2** | G2-1 完美弹反共鸣仪式柱（+2 总收益 + 震退波）<br>G2-2 诅咒法阵双向减速<br>G2-3 G2 定向测试 | `SurvivalGame.h/.cpp`<br>`ActorVisuals.cpp`<br>`GameFlow.cpp`<br>`SurvivalGameTests.cpp` | **零 HLSL / 零新池** | 第二轮实施（建立核心系统化学反应） |
| **Phase G3** | G3-1 商店限购 1 卡 + Lv3 封顶 + 重随/回血副槽<br>G3-2 三枚行为符印<br>G3-3 Bot 适配与 G3 自测 | `SurvivalGame.h/.cpp`<br>`Hud.cpp`<br>`GameFlow.cpp`<br>`SurvivalGameTests.cpp` | **零 HLSL / 零新池**<br>仅扩展 ImGui 商店窗口 | 第三轮实施（建立局内流派与碎片闭环） |
| **Phase G4** | G4-1 种子化守卫原型 + 满池远端征调<br>G4-2 清卫额外碎片/分数双轨奖励 | `SurvivalGame.h/.cpp`<br>`Hud.cpp`<br>`SurvivalGameTests.cpp` | **零 HLSL / 零新池**<br>仅小地图菱形描边区分 | 第四轮实施（深化路线规划与双轨重玩性） |
