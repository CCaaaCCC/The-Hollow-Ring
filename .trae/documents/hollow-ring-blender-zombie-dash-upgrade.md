# The Hollow Ring 二期升级：Blender 精细模型 + 僵尸敌人 + 冲刺闪避 + 演出反馈

> **历史设计文档（非当前规范）**：本文记录当时的分析与方案，部分数值、流程和模型决策已被后续实现取代；当前状态请以 [README.md](../../README.md) 和 [AGENTS.md](../../AGENTS.md) 为准。

## 一、摘要

在现有 D3D12 生存游戏《The Hollow Ring》基础上，与用户确认后实施四块改造：

1. **Blender 程序化建模管线**：用本机 Blender 5.1.2（`C:\Program Files\Blender Foundation\Blender 5.1\blender.exe`，已确认可用）无头建模，产出 12 类 GLB 资产——墓园道具 8 种、仪式石柱 2 种、精细玩家骑士、僵尸。经扩展后的 `tools/glb_to_model.py` 转为项目文本模型。
2. **新敌人：僵尸（Risen）**：近战追踪怪，0/1/2/3 只随难度档加入；接触扣血后被击退硬直，白天减速；Blender 模型 + 程序化起身/蹒跚动画。
3. **冲刺闪避（Shift Dash）**：带冷却与无敌帧的爆发位移，修复"绕圈跑无敌"问题（瞄准提前量 0.15s → 0.25–0.55s 分档 + 随机散布），难度曲线由 4 档扩为 5 档消除 75s 悬崖。
4. **演出反馈**：受击震屏、火球越界/命中爆炸粒子、冲刺魂火拖尾 + FOV 冲击；配套 2 个新程序化音效（冲刺、僵尸低吼）。

## 二、现状分析（已核实的代码事实）

| 关注点 | 现状 | 位置 |
|---|---|---|
| 游戏模拟 | `SurvivalGame` 纯 CPU；4 档难度；骷髅编队环绕 8–15m 蓄力射直线火球 | [SurvivalGame.h](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.h)、[SurvivalGame.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.cpp) |
| 瞄准 | `TryStartAttack` 提前量硬编码 `lead = 0.15f`，火球蓄力后不追踪 → 移动玩家几乎不会被打中（审查报告 P1） | [SurvivalGame.cpp#L508-L523](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.cpp#L508-L523) |
| 碰撞 | 火球用点-线段距离判碰撞；受击走 `ApplyPlayerHit()`（扣血+无敌1.05s+静默1.2s+取消所有蓄力）；无敌期撞火球消耗火球不扣血 | [SurvivalGame.cpp#L598-L648](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.cpp#L598-L648) |
| 体分离 | `ResolveBodySeparation()`：敌人间最小 2.6m，敌人把玩家推开到 `PlayerRadius+0.9` | [SurvivalGame.cpp#L670-L719](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.cpp#L670-L719) |
| 事件 | `Event{Type, EnemyIndex}`，渲染层在 `ProcessGameEvents()` 消费（音效/红闪） | [LitShapesApp.cpp#L1942-L1995](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L1942-L1995) |
| 模型管线 | `d3dUtil::BuildTxtModelGeometrySet()` 读 manifest（`file r g b roughness`）→ 每色组一个 `TxtModelPart`（独立 MeshGeometry）；玩家 13 组，每组 1 个 RenderItem 共享世界矩阵 | [d3dUtil.cpp#L396-L439](file:///d:/3d_projects/02/Common/d3dUtil.cpp#L396-L439)、[LitShapesApp.cpp#L1038-L1070](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L1038-L1070) |
| 转换脚本 | `glb_to_model.py`：GLB→按材质基色分组→镜像 X（右手→左手并翻转绕序）→面向 +Z→归一化 1.8m→y=0；前缀/清理逻辑硬编码 `player_` | [glb_to_model.py](file:///d:/3d_projects/02/tools/glb_to_model.py) |
| 墓园 | `BuildGraveyard()` 全部盒子/圆柱/球拼装：40 墓碑+8 十字+12 树+10 坟丘+8 断墙+6 远山+12 装饰骷髅；固定种子拒绝采样 | [LitShapesApp.cpp#L838-L1027](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L838-L1027) |
| 竞技场 | `BuildArena()`：16 根圆柱石柱环绕（半径 23.3m）+ 中心法阵 + 边界光环 | [LitShapesApp.cpp#L789-L836](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L789-L836) |
| 粒子 | 96 个加法混合拖尾粒子池（`TrailParticle` + `mTrailItems`），颜色来自材质 `DiffuseAlbedo`（`fireTrail` 橙色），`GameFX.hlsl` FX_TRAIL 分支 | [LitShapesApp.cpp#L1404-L1497](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L1404-L1497)、[GameFX.hlsl#L93-L98](file:///d:/3d_projects/02/Shaders/GameFX.hlsl#L93-L98) |
| 相机 | `UpdateFollowCamera()` 纯平滑跟随，无震动；`mProj` 在 `OnResize` 固定 55° FOV | [LitShapesApp.cpp#L330-L373](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L330-L373) |
| HUD | ImGui：VITALITY/TIME/SCORE/BEST/SKULLS + VEIL；Ready/Paused/GameOver 菜单 | [LitShapesApp.cpp#L1589-L1691](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L1589-L1691) |
| 资产暂存 | `build_C8.bat` 复制 Shaders、`Models/skull.txt`、`Models/player/*.txt` 到 bin；vcxproj 只暂存 shader | [build_C8.bat](file:///d:/3d_projects/02/build_C8.bat) |
| 模型面数 | 玩家骑士 810 三角面（13 色组）；骷髅 60,339 三角面（实例化×≤18） | `Models/player/`、`Models/skull.txt` |

## 三、已确认的需求决策（用户拍板）

| 决策点 | 结论 |
|---|---|
| 玩法方向 | 冲刺闪避 + 数值调优（不加攻击/格挡机制） |
| Blender 模型范围 | 墓园道具、玩家骑士、仪式石柱、**新增僵尸怪物**（用户补充）；骷髅敌人模型不动 |
| 附加打磨 | 受击/演出反馈（震屏、爆炸粒子）；不做 Release 构建、不做音频系统性强化（仅随新功能加 2 个必要音效） |

## 四、改动方案

### A. Blender 程序化建模管线

新增 `tools/blender_assets.py`（bpy 脚本，`blender.exe --background --python tools/blender_assets.py -- <asset> <out.glb>` 无头运行）。每个资产：清空场景 → 程序化建模（单位米，+Y 上，面向 +Z——与转换器"镜像 X 后面向 +Z"约定一致）→ 赋 Principled BSDF 材质（只设 Base Color + Roughness，转换器读 `baseColorFactor`/`roughnessFactor`）→ 应用所有修改器 → `bpy.ops.export_scene.gltf(export_format='GLB')`（最少参数，规避 5.x API 变动）。

**资产清单与规格**（全部自产，无外部下载，无许可负担）：

| 资产 | 内容 | 色组 | 面数预算 |
|---|---|---:|---:|
| `headstone_a` | 圆顶墓碑：盒体+半圆柱顶，正面内嵌深色十字凹雕（薄盒嵌入） | 2 | ~600 |
| `headstone_b` | 哥特尖顶墓碑：盒体+四棱锥顶+内嵌十字 | 2 | ~600 |
| `cross` | 凯尔特十字：方柱+横臂+圆环（torus） | 2 | ~800 |
| `tree` | 扭曲枯树：递归分枝（深 3 级、5–7 枝梢、锥化圆柱+随机角度+顶点噪声） | 1 | ~2500 |
| `crypt` | 陵墓：基座+墙体+三角楣+4 角柱+深色门洞 | 3 | ~1200 |
| `fence` | 铁栅栏段：横梁+5 尖桩 | 1 | ~700 |
| `obelisk` | 断裂方尖碑：锥化柱身+倾斜断口顶块 | 2 | ~500 |
| `lantern` | 石灯笼：基座+柱+暖色"烛芯"腔+顶盖 | 2 | ~900 |
| `pillar` | 仪式石柱：基座+柱身+符文环带（嵌入浅色小块）+柱头 | 2 | ~1500 |
| `pillar_broken` | 断柱：同上但顶部断裂+碎石 | 2 | ~1500 |
| `knight` | 精细骑士：细分曲面盔甲（头盔+羽饰、胸甲、肩甲、臂腿、披风）+剑+盾，自然持械站姿 | 10–14 | ≤16000 |
| `zombie` | 僵尸：驼背前倾、双臂前伸、破布条（噪声位移面片）、灰绿皮肤+深色烂布+苍白眼 | 6–8 | ≤10000 |

**质量门**：脚本同时用 Workbench 引擎渲染每个资产的预览 PNG 到 `.screenshots/blender_<asset>.png`（`scene.render.engine='BLENDER_WORKBENCH'`，规避 EEVEE 版本差异），实施时用 Read 工具逐张检视，不合格即调整脚本重出。

### B. 转换器扩展

文件：[tools/glb_to_model.py](file:///d:/3d_projects/02/tools/glb_to_model.py)

1. 引入 argparse：`glb_to_model.py <src.glb> <out_dir> [--height M] [--prefix NAME]`。
   - `--height` 默认 `1.8`（现状）；传 `0` 表示**保持原始尺寸**（道具按米建模，不归一化）。
   - `--prefix` 默认 `player`；输出文件 `<prefix>_%02d.txt`，清理旧文件也按该前缀。
2. `bake_transform`：`height<=0` 时 scale=1.0，其余（XZ 居中、底部落 y=0、镜像 X、法线镜像）不变。
3. **回归验证**：先用默认参数重转现有 `Models/src/knight_vaporworks.glb`，输出应与现 `Models/player/` 逐文件一致（允许浮点末位差），确认无回归后再改管线。

### C. 冲刺闪避（CPU 层）

文件：[SurvivalGame.h](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.h)、[SurvivalGame.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.cpp)

1. 常量：`DashDuration = 0.22f`、`DashSpeed = 24.0f`（3× 移速，位移约 5.3m）、`DashCooldownTime = 1.6f`。
2. `Player` 结构追加：`DashTime`、`DashCooldown`、`DashDirX`、`DashDirZ`。
3. 新接口 `bool TryDash(float dirX, float dirZ)`：仅 Playing 且冷却完毕时生效；输入方向长度 <0.05 时用当前朝向 `(sin(Yaw), cos(Yaw))`；生效时 `DashTime=DashDuration`、`DashCooldown=DashCooldownTime`、`mInvulnerableTimer = max(mInvulnerableTimer, DashDuration + 0.03f)`（无敌帧；复用现有"无敌期撞火球消耗不扣血"逻辑）；`PushEvent(EventType::DashStarted)`。
4. `UpdatePlayer`：`DashTime > 0` 时锁定方向按 `DashSpeed` 位移、忽略输入、`Yaw` 朝冲刺方向，随后正常移动。`Update` 中 `DashCooldown` 递减。`ResetRun` 归零。
5. 新 getter：`IsDashing()`、`GetDashCooldownRemaining()`、`GetDashCharge01()`（1=可用）。
6. 新事件 `EventType::DashStarted`。

### D. 僵尸敌人（CPU 层）

文件：同上。

1. `struct Zombie { bool Active; float X, Z, VelX, VelZ, Yaw; ZombiePhase Phase; float SpawnTimer, PhaseTimer, SwayPhase, HitCooldown; }`；`enum class ZombiePhase { Spawning, Chase, Recover }`；`static constexpr int MaxZombies = 3;`；`std::array<Zombie, MaxZombies> mZombies; int mActiveZombieCount = 0;`。
2. `Difficulty` 追加 `int ZombieCount; float ZombieSpeed;`，分档见第五节数值表。
3. `ActivateZombie(index)`：在玩家周围 16–19m 采样（复用骷髅出生的 24 次采样逻辑），`ClampToArena(ArenaRadius - 1.5f)`；`Phase=Spawning`、`SpawnTimer=0`。`Update` 中 `while (mActiveZombieCount < difficulty.ZombieCount) ActivateZombie(...)`。
4. `UpdateZombies(dt)`：
   - Spawning：`SpawnTimer += dt`，1.6s 后转 Chase（起身期无移动无伤害）。
   - Chase：朝玩家追踪，叠加垂直方向 `0.25*sin(mSurvivalTime*1.3 + SwayPhase)` 摆动；速度 `difficulty.ZombieSpeed * Lerp(1.0f, 0.72f, daylight)`（白天减速，与昼夜体系一致）；速度平滑 `SmoothFactor(dt, 3.0f)`；`Yaw = atan2(-dx, -dz)` 面向玩家。
   - 接触判定：`dist < 1.25f`（玩家 0.65 + 僵尸 0.6）且 `HitCooldown <= 0`：若 `mInvulnerableTimer <= 0` → `ApplyPlayerHit()`（复用：扣血、无敌、静默、取消蓄力、事件齐全）；无论是否扣血，僵尸都进 Recover：`PhaseTimer=0`、`HitCooldown=2.4f`、沿远离玩家方向速度冲量 7 m/s。
   - Recover：2.0s 蹒跚后退（速度倍率 0.5），结束转 Chase。
   - `ClampToArena(ArenaRadius - 0.8f)`。
5. `ResolveBodySeparation` 扩展：僵尸↔僵尸最小 2.2m、僵尸↔骷髅最小 2.4m；**不做僵尸↔玩家体推**（否则永远到不了 1.25m 接触线）。
6. 事件：`EventType::ZombieSpawned`（index）。僵尸不透明不淡出（实体怪，白天只减速），避免实例化 alpha 管线扩展。
7. 新 getter：`GetActiveZombieCount()`、`GetZombie(i)`。

### E. 瞄准与难度调优（修复 P1/P2）

文件：同上。

1. `Difficulty` 追加 `float AimLead;`。`TryStartAttack`：`lead = difficulty.AimLead`；计算瞄准点后，把"敌人→瞄准点"方向旋转 `RandomRange(-3°, +3°)` 散布角再写回 `AimX/AimZ`。
2. 难度由 4 档扩为 5 档（消除 75s 悬崖，见数值表）。`EnemyCount/WindupTime/GlobalFireInterval/EnemyAttackCooldown/FireballSpeed/AimLead/ZombieCount/ZombieSpeed` 全部逐档给出；`MaxSimultaneousWindup` 与 `MaxActiveFireballs` 沿用现节奏（1/1/2/2/2 与 3/4/5/6/6）。

### F. 渲染整合（模型接入）

文件：[LitShapesApp.h](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.h)、[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp)

1. **加载**：`Initialize()` 在玩家模型后加载：`Models/props/<name>/manifest.txt`（10 种道具）与 `Models/zombie/manifest.txt`，存入新成员 `std::unordered_map<std::string, PropSet> mPropTypes`（`PropSet{Parts, Mats}`）与 `mZombieParts`。缺失则为空（对应回退见下）。
2. **材质**：`BuildMaterials()` 按现有玩家分组同款逻辑（`<set>_<i>` 命名）注册所有部件材质；另加 `soulTrail`（DiffuseAlbedo (0.25,0.85,1.0)，冲刺拖尾用）与 `zombieEye`（苍白绿，FX_EYE）。
3. **BuildGraveyard 重写**（保留种子 20261120 与拒绝采样；坟丘/远山/装饰骷髅维持程序化）：

| 道具 | 数量 | 半径 | 备注 |
|---|---:|---|---|
| headstone_a/b | 36 | 24–68 | 随机变体、随机倾斜/朝向 |
| cross | 8 | 25–60 | |
| tree | 10 | 26–62 | 单色组，1 draw/棵 |
| crypt | 3 | 30–55 | 拒绝采样间距放宽到 5m |
| fence | 8 | 24–46 | 随机朝向 |
| obelisk | 5 | 25–50 | |
| lantern | 6 | 24–40 | |
| 坟丘 | 10 | 24–58 | 保留程序化球 |
| 断墙 | 0 | – | 由 fence/crypt/obelisk 替代 |
| 远山/装饰骷髅 | 6/12 | 不变 | 保留 |

   每个落点 = 该道具每个色组 1 个 RenderItem，共享落点世界矩阵（与玩家骑士同构）。回退：`headstone` 缺失走旧盒子分支、`tree` 缺失走旧圆柱分支、其余缺失则跳过该类（游戏照常运行）。
4. **BuildArena**：16 根圆柱替换为 `pillar`（`i % 3 == 2` 时用 `pillar_broken`），位置/半径逻辑不变；法阵与边界光环保留。回退：石柱模型缺失则保留旧圆柱。
5. **僵尸渲染**：`struct ZombieActor { std::vector<RenderItem*> Parts; RenderItem* Eyes[2]; float SmoothYaw; }`，3 个演员初始化时建好（模型缺失时用盒子/圆柱拼绿色简模，保证玩法可见），按 `Active` 切显隐。`UpdateZombieVisuals(dt)`：
   - 世界矩阵 = `scale * rotZ(0.06*sin(vt*7+i)) * rotX(0.12 前倾) * rotY(smoothYaw) * translation(X, riseY+bob, Z)`。
   - Spawning：`riseY = -1.7*(1-SmoothStep01(SpawnTimer/1.6))`（从地里爬出）。
   - Chase 行走起伏 `bob = 0.05*|sin(vt*6+i*2)|`；SmoothYaw 指数平滑（速率 10/s）。
   - 眼睛：2 个 FX_EYE 小球，局部偏移 (±0.09, 1.45, 0.12) 经 yaw 旋转加到僵尸位置。
6. **骑士替换**：新 Blender 骑士直接覆盖 `Models/player/`（manifest 机制不变，`UpdateKnightVisuals` 不动）；旧 GLB 存档保留于 `Models/src/`。

### G. 演出反馈

文件：[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp)、[SurvivalGame.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.cpp)

1. **受击震屏**：`mShakeTime/mShakeDuration/mShakeStrength`。`UpdateFollowCamera` 在 eye 与 target 上叠加衰减正弦偏移（`k = strength*(t/T)^2`，三轴不同频率 61.7/53.3/47.9）。PlayerHit 事件 → 震 0.45s、强度 0.30；火球爆点距玩家 <14m → 震 0.18s、强度 0.08。
2. **火球爆炸粒子**：`Event` 追加 `float PayloadX, PayloadZ`；新事件 `FireballBurst`——火球因越界/超时消失时（`UpdateFireballs`）推事件带位置；命中玩家时也推一个。`ProcessGameEvents` 消费 → `EmitBurst(x, z, 10)`：从拖尾池取空闲粒子，材质 `fireTrail`，位置 (x, 1.0, z)±0.2，速度径向 2–5 m/s + 向上 1–3，寿命 0.3–0.6s，尺寸 0.12–0.24。
3. **冲刺拖尾**：`IsDashing()` 时每帧从拖尾池发 3 个粒子，材质切 `soulTrail`（青色魂火），位置玩家身后 ±0.3，速度与冲刺方向相反 + 随机。粒子生成时设置 `mTrailItems[i]->Mat`（火球拖尾设回 `fireTrail`）。
4. **FOV 冲击**：`mFovKick`（冲刺时目标 6°，指数回落）；`UpdateFollowCamera` 每帧用 `55 + mFovKick` 重建 `mProj`（单矩阵开销可忽略）。
5. **僵尸出生**：起身动画（F5）+ 低吼音效（H）；不加尘土粒子（加法混合做不出暗色尘土）。

### H. HUD 与菜单

文件：[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp)（`UpdateImgui`）

1. HUD（state != Ready）：SKULLS 行下新增 `RISEN %d / %d`；VEIL 行旁冲刺状态——就绪显示青色 `DASH READY (SHIFT)`，冷却中显示 `ImGui::ProgressBar(charge01, (120,10))`。
2. Ready 菜单：操作表加 `SHIFT     DASH`；标语改 "The dead do not tire. The risen do hunger."。
3. 调试面板（F1）：敌人列表下新增僵尸行（phase、距玩家距离、HitCooldown）。

### I. 音效（仅随新功能，2 个）

文件：[ProceduralAudio.h](file:///d:/3d_projects/02/Demos/C8_LitShapes/ProceduralAudio.h)、[ProceduralAudio.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/ProceduralAudio.cpp)

- `PlayDash()`：0.2s 带通噪声上行扫频，音量 0.5，复用一次性 voice 池。
- `PlayZombieGroan(pan)`：1.0s 低频锯齿 60→45Hz + 慢颤音 + 噪声气声，音量 0.55，按僵尸方位声像（复用 `GetEnemyPan` 同款算法，新增 `GetZombiePan`）。
- `GenerateSounds()` 启动时合成；`ProcessGameEvents` 在 `DashStarted`/`ZombieSpawned` 播放。

### J. 资产暂存

文件：[build_C8.bat](file:///d:/3d_projects/02/build_C8.bat)

- 追加：`xcopy /Y /Q /I "%ROOT%Models\props" "%ROOT%bin\Models\props"`、`xcopy /Y /Q /I "%ROOT%Models\zombie" "%ROOT%bin\Models\zombie"`（player 行不变）。
- 无新 shader → vcxproj 的 `CopyFileToFolders` 不需要动。

### K. 文档

文件：[README.md](file:///d:/3d_projects/02/README.md)、[AGENTS.md](file:///d:/3d_projects/02/AGENTS.md)

- README：操作表加 Shift；"规则与节奏"换 5 档表 + 僵尸规则（接触 1.25m、击退 2.4s 冷却、白天 ×0.72 速度）+ 冲刺数值；项目结构加 `tools/blender_assets.py`、`Models/props/`、`Models/zombie/`；"美术资源"改为全部 Blender 程序化自产（移除/保留旧骑士署名说明其已被替换）；"已知限制"更新（玩家有冲刺；僵尸不可击杀只能风筝；火球越界会爆炸）。
- AGENTS.md（原开发指南）：Current demo 段补冲刺/僵尸/道具管线/震屏与粒子反馈。

## 五、关键数值总表

**难度分档**（本局 Playing 时间，白天倍率规则不变：蓄力 ×1.5、个体冷却 ×1.7、全局间隔 ×1.6）：

| 时间 | 骷髅 | 同时蓄力 | 蓄力(s) | 发射间隔(s) | 个体冷却(s) | 火球速度 | 瞄准提前(s) | 僵尸 | 僵尸速度 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0–20 | 3 | 1 | 0.95 | 1.00 | 3.2 | 9.5 | 0.25 | 0 | – |
| 20–45 | 4 | 1 | 0.88 | 0.90 | 3.0 | 10.5 | 0.35 | 1 | 3.6 |
| 45–75 | 5 | 2 | 0.80 | 0.78 | 2.8 | 11.0 | 0.45 | 2 | 3.8 |
| 75–105 | 6 | 2 | 0.74 | 0.68 | 2.6 | 12.0 | 0.50 | 3 | 4.0 |
| 105+ | 6 | 2 | 0.68 | 0.60 | 2.4 | 12.5 | 0.55 | 3 | 4.2 |

**冲刺**：持续 0.22s、速度 24 m/s、冷却 1.6s、无敌帧 0.25s（DashDuration+0.03）。
**僵尸**：接触半径 1.25m、起身 1.6s、击退硬直 2.0s、HitCooldown 2.4s、击退冲量 7 m/s、白天速度 ×0.72、摆动幅度 0.25。
**震屏**：受击 0.45s/0.30，爆点 0.18s/0.08（<14m）。FOV 冲击 +6°。
**瞄准散布**：±3° 全档恒定。

## 六、假设与决策记录

1. 僵尸与骷髅共用 `ApplyPlayerHit`/无敌/静默体系：僵尸撞人同样取消骷髅蓄力并进入 1.2s 攻击静默——被僵尸近身已是惩罚，避免骷髅同步补刀造成连环死亡。
2. 僵尸不做白天半透明（实体怪），只减速；避免为僵尸扩展实例化 alpha 管线（僵尸走多部件 RenderItem，不走 `mSkullInstances`）。
3. 僵尸不可击杀（用户未选攻击机制）：以"击退硬直 2.4s + 玩家冲刺"构成风筝循环，配合骷髅火球形成双线压力。
4. 道具按真实米制建模、`--height 0` 保持尺寸；角色（骑士/僵尸）仍归一化身高（1.8m / 1.65m——僵尸用 `--height 1.65`）。
5. 渲染项预算：墓园约 190 + 石柱 40 + 僵尸 3×(8+2) + 骑士 14 ≈ 总量 340 左右，现框架每帧逐个 `AllocateConstant` 无压力（审查报告已确认规模安全）。
6. 拖尾颜色靠材质区分（`fireTrail` 橙 / `soulTrail` 青），`GameFX.hlsl` 与根签名零改动。
7. 新骑士为 Blender 自产资产，替换 CC-BY 骑士；原始文件 `knight_vaporworks.glb` 保留存档，README 注明已替换。
8. `SharedTypes.h`、根签名、PSO 全部不动；`Event` 结构仅 CPU 层使用，追加字段无 ABI 顾虑。

## 七、风险与对策

| 风险 | 对策 |
|---|---|
| Blender 5.1 无头 API 差异（glTF 导出参数） | 先用"单立方体导出"冒烟测试打通管线，再跑全量；导出参数最小化 |
| 程序化建模质量不达预期（尤其骑士） | 每个资产渲染 Workbench 预览图逐张检视，迭代脚本；风格对齐现有 low-poly 无贴图美学 |
| 转换器改动破坏现有玩家模型 | 改前先做旧 GLB 重转回归对比 |
| 僵尸过强（贴身连击） | HitCooldown 2.4s + 击退冲量 + 白天减速；试玩后数值都在 `SurvivalGame` 常量/`DifficultyAt` 集中可调 |
| 提高瞄准提前量后前期过难 | 0–20s 档仅 0.25s 且只有 3 骷髅 1 路蓄力；冲刺提供主动逃生手段 |
| 道具增多导致 Debug 构建掉帧 | 预算内（~340 项）；试玩实测，必要时下调坟丘/灯笼数量 |
| 火球越界爆炸误伤（逻辑层） | 爆炸纯视觉，不引入范围伤害，不改变判定 |

## 八、实施顺序

1. 转换器回归测试（旧 GLB 重转对比）→ 转换器扩展（`--height`/`--prefix`）。
2. `tools/blender_assets.py`：冒烟测试 → 全量资产生成 + 预览图检视迭代。
3. 转换全部资产：`Models/props/*`、`Models/zombie/`、`Models/player/`（新骑士）。
4. `SurvivalGame`：冲刺（C）→ 僵尸（D）→ 瞄准/难度（E）。
5. `LitShapesApp`：加载/材质（F1-F2）→ 墓园/石柱（F3-F4）→ 僵尸渲染（F5）→ 演出反馈（G）→ HUD（H）。
6. 音效 2 个（I）。
7. `build_C8.bat` 暂存（J）。
8. 构建 → 调试层验证 → 试玩调数值。
9. 文档（K）。

## 九、验证步骤

1. `python tools/glb_to_model.py` 回归：旧骑士 GLB 重转输出与现有 `Models/player/` 一致。
2. 12 个 GLB 全部生成且预览图检视通过；转换后各 manifest 色组数在预算内。
3. `build_C8.bat` 构建 Debug|x64 0 错误；`bin\Models\props`、`bin\Models\zombie` 就位。
4. `cd bin && LitShapes_debug64.exe`，D3D12 调试层无报错。
5. 试玩清单：
   - 骑士新模型比例/朝向正确，移动动画正常；墓园道具、断柱、石灯笼可见且布局稳定（重开布局一致）。
   - Shift 冲刺：爆发位移 + 青色拖尾 + FOV 冲击 + 音效；HUD 冷却条回充；冲刺中撞火球不扣血（火球被消耗）。
   - 20s 首只僵尸从地里爬起并追踪；贴身扣 1 血后被击退、约 2.4s 不再追打；白天明显变慢；HUD RISEN 计数正确。
   - 骷髅瞄准更"咬人"：站桩不再安全，绕圈会被提前量命中，冲刺可躲。
   - 受击震屏 + 红闪；火球飞出边界/超时时有爆炸粒子与小震屏。
   - 暂停冻结一切（冲刺冷却、僵尸、粒子）；GameOver 后重开全部复位。
   - 删除 `bin\Models\zombie` 重开：僵尸以简模回退显示，不崩溃；删除 `bin\Models\props` 重开：墓碑/树走旧件回退，其余跳过，不崩溃。
6. 帧率与现版本相当（无新 pass；渲染项 ~340）。
