# The Hollow Ring

一个基于 DirectX 12 的恐怖动作生存小游戏原型。玩家是一名持剑骑士，可以探索整座荒野墓园：左键 / `J` 挥剑近战，右键 / `K` 发射魂火弹；骷髅与僵尸都拥有生命值、可被击杀并计入分数。墓园中散落着 4–6 根仪式柱，靠近会触发守卫波次；每摧毁一根**非最终柱子**会打开一次**三选一魂火商店**，用击杀掉落的魂火碎片购买强化。全部柱子摧毁后，终局 **Boss「THE HOLLOW KING」** 从仪式环中升起，击败它才算通关。骷髅会环绕、蓄力并发射火球，随存活时间增至最多 6 个；死者会从土里爬起，化作 0–3 只追击的僵尸（Risen），被击杀后经过补员延迟重新爬出。除普通敌人外，墓园里还会出现**墓卫**（蓄力后直线冲锋的重甲精英）与**巫妖**（保持距离、投放诅咒法阵并发射可弹反鬼火弹的悬浮施法者）。玩家按 Shift 可以魂火冲刺，短暂无敌并拉开距离；按住 `Q` 可以格挡正面火球并弹反；魂火槽满后按 `E` 释放魂火新星。启动菜单可选择 RELAXED / STANDARD / NIGHTMARE 三档难度并开始游戏，各档有独立的最佳分数与最佳通关时间。场景有 120 秒一轮的昼夜更替：白天骷髅攻击节奏变慢并变得半透明，僵尸也会减速；夜晚恢复凶性。玩家初始有 3 点生命；生命归零后结束本局（可通过商店强化提高生命上限），分数由存活时间、击杀和破柱奖励组成。

项目源自 Frank Luna《Introduction to 3D Game Programming with DirectX 12》风格的示例框架，`Common/` 是可复用的应用与渲染基础设施，`Demos/C8_LitShapes/` 是当前完整游戏。当前运行时优先加载项目自有新管线 `tools/gothic_assets.py`（numpy，无需 Blender）生成的哥特风资产：骷髅（`Models/skull/`）、骑士（`Models/player_skinned_v2/`）、蒙皮墓卫（`Models/warden_skinned/`）、僵尸/巫妖/Boss（`*_v2`）与全部墓园道具（`props/*_v2`），并配合 `tools/gen_textures.py` 生成的 7 张程序化调制贴图；旧 Blender 管线（`tools/blender_assets.py` + `tools/glb_to_model.py`）生成的资产及书例骷髅 `Models/skull.txt` 保留为“缺失即回退”路径，仓库不依赖任何外部美术下载。

更具体的开发规范、构建命令和回归流程见 [AGENTS.md](AGENTS.md)；资产来源/许可与回退说明见 [Models/SOURCES.md](Models/SOURCES.md)；性能、画面与回退测试记录见 [docs/PERF_LOG.md](docs/PERF_LOG.md)；SSAO 评估见 [docs/SSAO_EVALUATION.md](docs/SSAO_EVALUATION.md)。

---

## 快速开始

环境要求：

- Windows 10/11 x64
- 支持 `D3D_FEATURE_LEVEL_12_2` 的 GPU（不启用 WARP 回退）
- Visual Studio 2026，平台工具集 `v145`
- 使用 Visual Studio 2022 时先把工具集切到 `v143`

```bat
:: 1. 构建 Debug|x64，并把运行资源复制到 bin\
build_C8.bat

:: 2. 必须从 bin 目录启动
cd bin
LitShapes_debug64.exe
```

> `Demos/C8_LitShapes/packages/` 不纳入版本库。首次克隆后请先在 Visual Studio 中还原 NuGet，或运行 `nuget restore Demos\C8_LitShapes\LitShapes.sln`，否则构建会因缺少 `Microsoft.Direct3D.D3D12.1.610.4` 而失败。

输出文件为 `bin\LitShapes_debug64.exe`。

> 所有 Shader、模型、贴图和 Agility SDK 路径都是相对路径。从其它工作目录启动会找不到 `Shaders\...`、`Models\...`、`Textures\...` 或 `D3D12\D3D12Core.dll`。

### Visual Studio 构建

用 Visual Studio 打开：

```text
Demos\C8_LitShapes\LitShapes.sln
```

选择 `x64`，然后按 F5。项目的调试工作目录已经设置为 `bin\`。

`build_C8.bat` 目前固定构建 Debug|x64。Release 可在 Visual Studio 中切换配置构建，或直接调用 MSBuild：

```bat
set "VS=C:\Program Files\Microsoft Visual Studio\18\Community"
"%VS%\MSBuild\Current\Bin\MSBuild.exe" Demos\C8_LitShapes\LitShapes.sln ^
  -p:Configuration=Release -p:Platform=x64 -m
```

### 切换 Visual Studio 工具集

`build_C8.bat` 顶部硬编码了 VS 安装目录：

```bat
set "VS=C:\Program Files\Microsoft Visual Studio\18\Community"
```

如果 MSBuild 不在该位置，修改这一行。若使用 VS 2022 或其它平台工具集，运行：

```bat
powershell -ExecutionPolicy Bypass -File fix_toolset.ps1 -Toolset v143
```

该脚本会：

- 重写所有 `Demos/**/*.vcxproj` 中的 `PlatformToolset`
- 把 `dxcompiler.dll`、`dxil.dll` 复制到 `bin\`

---

## 操作方式

| 输入 | 行为 |
|---|---|
| `Space` | 启动菜单开始游戏；Paused 恢复；GameOver / Victory 重开 |
| 鼠标左键点击难度选项 / `A` `D` / `←` `→` | 启动菜单切换难度档位 |
| `WASD` / 方向键 | 相对镜头方向在地面移动（挥剑期间保持 100% 移速） |
| 鼠标左键 / `J` | 近战挥剑（沿准星镜头方向的 110° 扇形，0.07 秒前摇 + 0.09 秒扫掠，冷却 0.45 秒，冷却尾端 0.14 秒内可预输入） |
| 鼠标右键 / `K` | 发射魂火弹（沿镜头前向，冷却 0.8 秒，最多 4 发） |
| `Q` / 鼠标中键 | 按住面向准星举剑格挡正面 120° 内的火球；格挡时移速 ×0.45 |
| `E` | 魂火槽满时释放魂火新星（半径 9 米，2 点伤害并清除敌方火球） |
| `Shift` | 冲刺闪避（0.22 秒、约 5.3 米、附带 0.25 秒无敌帧，冷却 1.6 秒） |
| 鼠标移动 | 环绕第三人称镜头；Playing 时自动捕获并隐藏光标 |
| `Esc` / `P` | 暂停 / 恢复 |
| `R` / `Space` | Paused / GameOver / Victory 时用新种子重开 |
| `T` | Paused / GameOver / Victory 时用当前种子重开（复现同一局） |
| `M` | Paused / GameOver / Victory 时返回启动菜单，可重新选择难度 |
| `1` / `2` / `3` | 破柱商店中购买对应核心强化（每店限购 1 张）；`Space` 继续 |
| `4` / `5` | 破柱商店中重随祭品（Reroll，2 碎片起） / 修补躯壳（Mend，4 碎片回 1 血，每店 1 次） |
| `F1` | 显示 / 隐藏调试面板（含画质、垂直同步、GPU 帧耗时等渲染设置，自动保存到 `bin/settings.txt`） |
| 窗口关闭 / Alt+F4 | 退出 |

补充说明：

- 失去窗口焦点或最小化会自动暂停，重新回到窗口后需要手动恢复。
- 开始 / 暂停 / 结算三个界面都提供 QUIT 按钮，可以直接退出游戏。
- Paused / GameOver / Victory 界面的 CHANGE FATE（`M`）会回到启动菜单重新选难度；暂停时返回会把当前分数计入该难度最佳成绩（与 `R` 重开一致）。
- Esc 的 `WM_KEYUP` 被游戏消费，因此不会触发基类示例程序的“按 Esc 退出”行为。
- `Space`、`R`、`T`、`P`、`E` 使用 `GetAsyncKeyState` 做边沿检测，而不是依赖 `WM_KEYDOWN`，所以在中文输入法处于活动状态时也能稳定工作。
- 游戏窗口没有文本输入功能，窗口初始化时会解除 IME 关联。
- 每局开始时生成一个随机种子（HUD 的 `SEED`）。`T` 用同一种子重开，仪式柱落位与敌方随机序列完全复现；`R` / `Space` 换新种子。
- 模拟采用固定 1/120 秒步长 + 渲染位置插值，同种子结果不受显示器刷新率影响。
- 战斗 HUD 会显示准星、短暂操作提示，以及最近存活仪式柱（或 Boss 战期间的 `THE HOLLOW KING`）的方向和距离；左上状态栏 `TIME` 下方有紧凑昼夜指示；小地图仍显示全部仪式柱（菱形描边区分守卫原型）与敌人。
- 默认开启垂直同步，避免显卡在没有帧率上限时持续满负荷运行；可以在暂停菜单或 `F1` 面板关闭。
- 最佳成绩文件 `bin\best_score.txt` 已升级为 `v2` 格式（首行版本标记）；旧格式记录在首次启动时清零并重写。

### 卡顿时先试什么

1. 按 `Esc` 暂停，在 `SETTINGS` 中确认 **Vertical Sync** 已开启。
2. 如果仍然掉帧，把 **Quality** 改成 `Low`（关闭 Bloom 和阴影）；`F1` 面板也可查看 GPU 帧耗时。
3. 游戏自身的主渲染队列 fence 等待现在最多 30 秒；若 GPU 不再完成渲染工作，游戏会报告设备错误而不是无限期挂住。此提示表示需要进一步检查显卡驱动或设备状态，不代表游戏能自动恢复 GPU。

---

## 规则与节奏

| 项目 | 数值 |
|---|---:|
| 基础最大生命 | 3（可由 IRON HEART 提高） |
| 受击伤害 | 1 |
| 受击无敌时间 | 1.05 秒 |
| 开局安全时间 | 2 秒 |
| 世界活动半径 | 65 米（圆形碰撞覆盖配置的实体道具及存活仪式柱；装饰物不参与） |
| 玩家移动速度 | 8 米/秒 |
| 冲刺持续 / 速度 / 冷却 | 0.22 秒 / 24 米每秒 / 1.6 秒 |
| 冲刺无敌帧 | 0.25 秒 |
| 近战范围 / 扇形 / 冷却 | 2.35 米 / ±55° / 0.45 秒（三段：前摇 0.07 秒、扫掠 0.09 秒、收招 0.29 秒；冷却尾端 0.14 秒输入缓冲） |
| 近战朝向 | 锁定为挥剑瞬间的镜头准星方向；前摇+扫掠+收招前 0.14 秒（共 0.30 秒）锁定朝向，但移动速度保持 100% |
| 魂火弹速度 / 寿命 / 半径 / 冷却 | 20 米每秒 / 1.6 秒 / 0.30 米 / 0.8 秒 |
| 格挡移动倍率 / 判定半径 / 正面夹角 | 0.45 / 1.9 米（先于 1.0 米肉体受击圈结算） / ±60°（面向准星方向） |
| 格挡冷却 / 完美格挡窗口 | 0.9 秒 / 0.18 秒 |
| 招架连发保护窗 | 普通格挡 0.18 秒 / 完美弹反 0.25 秒（窗内后续正面火球直接消散，不扣血不加魂火不重置冷却） |
| 弹反火球速度倍率 | 1.3 倍（命中敌人造成 1 点伤害） |
| 魂火槽满值 / 大招半径 / 伤害 / 无敌 | 1.0 / 9 米 / 2 / 0.6 秒 |
| 魂火槽获取 | 骷髅 +0.16、僵尸 +0.28、墓卫 +0.34、巫妖 +0.40、完美格挡 +0.34、破柱 +0.5 |
| 分数 | `floor(存活秒数 × 10)` + 击杀与破柱奖励 |
| 击杀奖励 | 僵尸 +50，骷髅 +30，墓卫 +80，巫妖 +100，仪式柱 +500，清卫净除 +150 且额外掉 2 碎片，破柱清场 +1000，Boss +2000 |
| 最佳成绩 | `bin/best_score.txt`，三档各记录最佳分数与最佳通关时间 |

### 难度预设

启动菜单（Ready 界面）用鼠标左键点击或 `A`/`D`、`←`/`→` 切换档位，`Space` 或 BEGIN 按钮开始。切换只在菜单中生效，一局开始后难度锁定；重开沿用本局档位。

| 预设 | 定位 | 时间轴 | 骷髅与攻击 | 瞄准提前量 | 僵尸 | 仪式柱 / 柱 HP / 补员延迟 / 守卫僵尸 |
|---|---|---|---:|---:|---|---|
| RELAXED | 熟悉场景 | 档位时间 ×1.35 | 骷髅 -1（最低 2）；火球速度 ×0.88；蓄力 ×1.15；冷却 ×1.20；全局发射间隔 ×1.20 | ×0.70 | 数量 -1；速度 ×0.90 | 4 / 5 / ×1.30 / 1 |
| STANDARD | 设计基准 | ×1.00 | 原始数值 | ×1.00 | 原始数值 | 5 / 6 / ×1.00 / 2 |
| NIGHTMARE | 追求极限 | ×0.80 | 火球速度 ×1.10；蓄力 ×0.85；冷却 ×0.85；全局发射间隔 ×0.82 | ×1.25 | 数量 +1（上限 3）；速度 ×1.10 | 6 / 7 / ×0.80 / 3 |

- “档位时间”直接缩放难度分档的到达时间：RELAXED 下第 2 档在 27 秒、第 4 档在 101 秒才出现；NIGHTMARE 下 16 秒进入第 2 档、60 秒进入第 4 档。
- 白天削弱、冲刺、伤害与计分规则不受难度影响；三档共用同一张分档表，只在分档结果上做上述倍率。
- 最佳成绩按档位分别保存；`best_score.txt` 现为 6 个整数 `分数0 时间0 分数1 时间1 分数2 时间2`（时间=最佳通关秒数×10 取整，0=未通关）。代码只接受带 `v2` 头的文件，其他旧格式会在首次启动时清零并重写。

难度按本局 Playing 时间提升，暂停时间不计入（下表为 STANDARD 基准值）：

| 存活时间 | 骷髅 | 同时蓄力 | 蓄力时间 | 火球速度 | 瞄准提前量 | 僵尸 | 僵尸速度 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 0–20 秒 | 3 | 1 | 0.95 秒 | 9.5 | 0.25 秒 | 0 | – |
| 20–45 秒 | 4 | 1 | 0.88 秒 | 10.5 | 0.35 秒 | 1 | 3.6 |
| 45–75 秒 | 5 | 2 | 0.80 秒 | 11.0 | 0.45 秒 | 2 | 3.8 |
| 75–105 秒 | 6 | 2 | 0.74 秒 | 12.0 | 0.50 秒 | 3 | 4.0 |
| 105 秒以后 | 6 | 2 | 0.68 秒 | 12.5 | 0.55 秒 | 3 | 4.2 |

攻击设计要点：

- 蓄力开始时锁定一次“玩家位置 + 分档提前量”，并把瞄准方向随机旋转 ±3°；之后不再追踪。
- 地面红圈标记锁点，火球严格直线飞行，无爆炸伤害、无追踪。
- 全局攻击调度（`SurvivalGame::UpdateAttacks()` 中的 `mAttackStartCooldown` / `mGlobalFireCooldown` / `mAttackSilence`）限制同时蓄力数量与两次发射的最小间隔。
- 多个敌人同时蓄力时，会约束相对玩家的方位夹角，避免同向重叠或正对夹击。
- 玩家受击后取消所有未发射的蓄力，并进入短暂攻击静默期。
- 无敌期间（含冲刺）撞到火球会消耗火球，但不会扣血。
- 蓄力已满但仍在等待全局发射间隔时，蓄力球与地面红圈会快速闪烁，提示即将开火。
- 火球超时或飞出边界时会在地面炸开一簇火花，靠近玩家时附带轻微震屏（纯视觉，无范围伤害）。

僵尸（Risen）规则：

- 1.6 秒从土里爬出，起身期间不移动、不造成伤害；随后以摆动路线追踪玩家。
- 贴身 1.25 米内造成 1 点伤害，命中后自身后退硬直 2 秒、2.4 秒内不会再次攻击。
- 白天移动速度 ×0.72，夜晚恢复全速；不受骷髅的白天半透明效果影响。
- 僵尸拥有 2 点生命，可被挥剑或魂火弹击杀；死亡后原槽位播放下沉动画，4 秒（STANDARD）后可从土里重新爬出。
- 僵尸之间会互相推挤，但不会把玩家推开；玩家可以穿过僵尸的身体，只有接触攻击会造成伤害。

生命、无敌、移动速度、火球半径/寿命、冲刺、近战、魂火弹与仪式柱常量在 `Demos/C8_LitShapes/SurvivalGame.h` 中，难度阶段数值在 `SurvivalGame::DifficultyAt()`；编队半径、攻击距离带（8–15 米）、方位夹角约束（60–150°）、瞄准散布（±3°）、出生点间距与僵尸摆动等行为参数集中在 `SurvivalGame::Tuning`（`SurvivalGame.h`，F1 可实时调），其余硬编码规则分布在 `SurvivalGame.cpp` 的 `UpdateEnemies()` / `UpdateAttacks()` / `TryStartAttack()` / `IsAttackAngleValid()` 中，僵尸追踪与接触判定在 `UpdateZombies()`，近战与魂火弹判定在 `TryMelee()` / `UpdateBolts()`，仪式柱在 `UpdatePylons()`。

---

## 战斗与仪式柱

### 近战挥剑（左键 / `J`）与格挡弹反

- 朝向统一：挥剑沿**挥剑瞬间的镜头准星方向**（`AttackYaw`）判定，不再取移动方向；静止转镜头后出剑同样准确。
- 三段式时序：`Windup` 0.07 秒（抬手，不结算伤害）→ `Active` 0.09 秒（每个固定步以当前站位做扇形扫掠，同一目标单次挥击至多命中一次）→ `Recover` 0.29 秒（总冷却保持 0.45 秒）。进入前摇即发出挥剑事件与音效；整次挥击首次命中任何目标只触发一次命中反馈。
- 手感与移动：整个挥剑过程保持 **100% 移动速度（8 米/秒）**，边退边砍不减速；仅在 Windup + Active + Recover 前 0.14 秒（共 0.30 秒）内锁定角色与刀光朝向（冲刺/大招/受击会取消挥击并清空缓冲）。
- 输入缓冲：冷却剩余 ≤0.14 秒时再次按下挥剑会记入缓冲，冷却归零的同一固定步自动以当步最新准星方向挥出下一剑。
- 判定为 ±55°、半径 2.35 米的扇形；伤害 1 点；命中僵尸与骷髅附加 4.5 米/秒击退，仪式柱同样受 1 点伤害且**只能被近战摧毁**。
- 演出：`FX_SLASH` 青色弧光随 `WIDE ARC` 强化实时放大（`5.0 × 当前近战范围 / 2.35`），配合蒙皮 `Attack` 动画、whoosh、命中火花/闷响/轻微震屏。前摇与扫掠期间暂不举盾，进入收招后按住格挡键可立即举盾。
- 格挡面向镜头准星：按住 `Q` / 鼠标中键时 `Yaw` 跟随准星，WASD 仍按镜头相对方向移动（移速 ×0.45），实现面向准星举盾横移/后撤。
- 正面护盾拦截半径 `BlockRadius = 1.9 米`（±60° 且火球朝护盾正面飞来），先于 1.0 米肉体受击圈结算；弹反后进入 0.18 秒（普通）/0.25 秒（完美）招架连发保护窗，窗内紧随其后的正面重叠火球直接偏转消散，不扣血、不重复加魂火、不重置冷却。

### 魂火弹（右键 / `K`）

- 沿镜头前向发射，速度 20 米/秒、寿命 1.6 秒、判定半径 0.30 米，冷却 0.8 秒，固定池最多 4 发同屏。
- 可击杀骷髅与僵尸；撞到墓碑、陵墓、石柱、铁栅栏或仪式柱即爆，爆点纯视觉、无范围伤害。
- 墓碑/陵墓因此成为天然掩体：敌人的火球同样会被这些碰撞体拦截。

### 敌人生命、击杀与补员

| 敌人 | HP | 死亡表现 | 分数 |
|---|---:|---|---:|
| 僵尸 | 2（全难度） | 槽位播放 1 秒下沉动画（爬出动画逆放）+ 眼睛熄灭 + 爆点 | +50 |
| 骷髅 | 1；STANDARD 75 秒后（第 4 档）变 2 | 骨骼爆点 + 实例移除 | +30 |
| 墓卫 | 4 | 模型下沉 + 骨屑爆点 + 眼睛熄灭 | +80 |
| 巫妖 | 3 | 模型下沉 + 绿色魂火爆点 + 眼睛熄灭 | +100 |
| 仪式柱 | 5 / 6 / 7（随难度） | 柱体隐藏、留下焦痕、大爆点 + 震屏 | +500 |

### 墓卫与巫妖（M5）

**墓卫**（优先 `Models/warden_skinned/` 蒙皮模型，约 3.7 米重甲精英；缺失时回退静态 `Models/warden/`）在 STANDARD 20 秒后出现，45 秒后保持 1 只、75 秒后 2 只；NIGHTMARE 更快更密，RELAXED 更少更晚。

- 行为：`Stalk` 保持 5–9 米并绕行 → `Windup` 0.7 秒（地面出现 14.5 米冲锋预警条，匹配 14.4 米真实行程）→ `Charge` 16 米/秒直线冲刺最多 0.9 秒 → `Recover` 1.2 秒硬直。
- 冲锋命中造成 1 点伤害并沿冲锋方向强击退；格挡**不能**抵消冲锋，只能侧移或冲刺躲开。
- 撞到墓碑/陵墓/石柱等碰撞体会提前结束冲锋并进入更长硬直（1.7 秒 + 额外冷却），可主动利用地形。
- 可被近战、魂火弹、弹反火球与魂火新星伤害；击杀 +80 分。

**巫妖**（优先 `Models/lich_v2/`，缺失时回退静态 `Models/lich/`，2.66 米悬浮施法者）在 STANDARD 45 秒后出现 1 只，105 秒后 2 只。

- 行为：保持 13–20 米的距离，被逼近时后撤，并在中距离缓慢横移。
- 每 4.5 秒在玩家当前位置（带 0.35 秒提前量）投放诅咒法阵：1.4 秒预警后生效 4 秒，半径 3.2 米；圈内玩家移速 ×0.55 且无法冲刺，不造成伤害。
- 法阵双向影响战场（G2）：生效期圈内追击/硬直中的僵尸移速 ×0.65、游走态墓卫移速 ×0.65；冲锋墓卫踏入法阵时 `PhaseTimer` 以 2 倍速率消耗（冲锋射程约减半），冲锋结束后的 `Recover` 额外 +0.4 秒。骷髅、巫妖与投射物不受法阵减速。
- 每 9 秒发射一枚鬼火弹（7 米/秒、绿色、慢速）；可被格挡弹反，弹回后可击杀巫妖与其他敌人。
- 法阵是地面区域控制，不阻挡敌人；巫妖死亡后已投放的法阵仍会自然到期。
- 可被近战、魂火弹、弹反鬼火与魂火新星伤害；击杀 +100 分。

- 受击反馈：僵尸眼睛骤亮 0.15 秒；骷髅实例用 alpha 抖动到 0.6 表示受击。
- 任一敌人被击杀后进入补员延迟（STANDARD 4 秒、RELAXED ×1.30、NIGHTMARE ×0.80）：期间不补员，给玩家喘息；计时结束按当前档位目标数量找空槽位重激活，僵尸从地里爬出、骷髅淡入，生成点会避开碰撞体。
- 多次击杀会把补员计时重置到当前档位延迟（取剩余时间与新延迟的较大值）。

### 仪式柱、魂火商店与终局 Boss

- 每局按难度生成 4–6 根仪式柱，落位由本局随机种子决定（半径 32–58 米、彼此间距 ≥20 米、距任何碰撞体 ≥ 4 米）；墓园道具与静态碰撞体保持固定布局。HUD 显示的 `SEED` 可用于同种子重开（`T`）。
- 柱顶青色水晶发光，脚下有警戒圈兼 HP 圈（进度=剩余 HP 比例）。
- 每根柱子由本局种子确定性分配一种**守卫原型**（同一局至少覆盖全部 3 类；小地图菱形描边区分）：
  - **BoneVolley 骨阵柱（白边）**：柱周 7–10 米部署 2 只立即进入待发状态（`AttackCooldown = 0.6 秒`）的骷髅；STANDARD/NIGHTMARE 额外 1 只僵尸，RELAXED 仅 2 骷髅。
  - **RisenPack 尸潮柱（琥珀边）**：柱周 5.5–8.5 米破土唤起 2 / 3 / 3 只僵尸（RELAXED / STANDARD / NIGHTMARE），无额外骷髅。
  - **HexWard 咒缚柱（紫边）**：立即在玩家预判脚下与柱体各布下 1 个诅咒法阵（复用 4 个法阵池）+ 柱周 1 只僵尸与 1 只骷髅。
- 玩家进入存活柱子 11 米内触发一次守卫波次；**满槽位远端征调**：若对应兵种槽位已满（例如中后期 6 骷髅 + 3 僵尸常驻），会回收当前距离玩家 >22 米且未处于蓄力中的最远环境槽位，在仪式柱周围重新激活（不计击杀、不掉碎片、取消旧蓄力归属）。守卫不再因满槽而缺席。
- 清卫净除奖励：若该柱的守卫波次全部被击杀（破柱前或破柱后均可），在最后一只守卫位置额外爆出 +2 魂火碎片并奖励 +150 净化加分（`GuardWaveCleared`）；不强制清卫，仍可直接硬拆柱子。
- **完美弹反共鸣（G2）**：达成完美弹反时，若 12 米内有存活仪式柱，最近一根获得 4.5 秒 `ResonanceTimer` 并立即削去 1 HP（最低保留 1 HP，最终击杀必须近战）；柱顶水晶以 14 Hz 脉动放大、地面环亮度翻倍。共鸣期间近战命中该柱会消耗共鸣、额外造成 +1 爆发伤害（一次完美弹反联动总计 +2 进度），并以柱子为中心触发 3.8 米、8.5 米/秒的震退波（僵尸强制 `Recover`，骷髅与非冲锋墓卫被推开）。
- 每摧毁一根**非最终**柱子，模拟立即冻结并打开三选一魂火商店：用 `1/2/3` 或鼠标购买，`Space` 继续；商店期间时间、昼夜、补员全部暂停，选项由本局种子决定。
- 商店规则（G3）：每店**限购 1 张核心强化卡**（买下后其余卡置灰并显示 `CHOSEN FOR THIS PYLON`）；已满级强化自动排除出候选池，绝不刷出废卡。7 项属性强化上限 **Lv 3**（价格 3 / 5 / 7 碎片），3 枚行为符印上限 **Lv 1**（固定 4 碎片）：
  - **HONED EDGE** 近战伤害 +1
  - **WIDE ARC** 近战范围 +0.4 米、扇形 +10°（Lv3 对应半径 3.55 米、±85°）
  - **SOUL CURRENT** 魂火弹冷却 −15%
  - **SWIFT VEIL** 冲刺冷却 −20%
  - **IRON HEART** 生命上限 +1 并回复 1 点
  - **SOUL HARVEST** 魂火槽获取 +30%
  - **BULWARK** 格挡冷却 −25%、完美格挡窗口 +0.05 秒
  - **RIPOSTE SEAL**（4 碎片，Lv1）：完美弹反后 4 秒内剑身魂火灯笼高亮脉动；下一次近战进入扫掠时消耗该状态：本剑伤害 +1、有效半径 ×1.35、击退冲量 ×1.8，并把命中的僵尸与未死亡墓卫强制打入 `Recover` 硬直（与共鸣柱增伤叠加）。
  - **VOLATILE RETURN**（4 碎片，Lv1）：被弹反的火球命中任意敌人或 Boss 时，在命中点引发 2.6 米青色魂火爆破，对半径内所有活动敌人额外造成 1 点伤害（主目标合计 2 点，可直接击杀后期 2 血骷髅/僵尸）。
  - **VEIL CONDUIT**（4 碎片，Lv1）：冲刺期间吞噬未反射的敌方火球时立即 +0.22 魂火（受 SOUL HARVEST 加成），并返还 0.35 秒魂火弹冷却与 0.25 秒冲刺冷却（每次冲刺最多触发 1 次）。
- 碎片消耗副槽（不占核心卡名额）：**重随祭品 `REROLL SPOILS`（快捷键 4）** 仅在未购买本店核心卡且未满级种类 >3 时可用，费用 2 + 已重随次数（2/3/4…），重新抽取 3 张不重复卡片并优先避开重随前卡面；**修补躯壳 `MEND VESSEL`（快捷键 5）** 固定 4 碎片回复 1 点生命，每店限 1 次且需生命未满。
- 全部仪式柱摧毁后不再直接胜利：先播放 1.5 秒清场，随后 Boss 在仪式环中心升起；Boss 战期间普通骷髅/僵尸/墓卫/巫妖补员停止，玩家在进入 Boss 战前回复 1 点生命（不超过上限）。
- Boss「THE HOLLOW KING」：24 HP，按 100–66% / 66–33% / 33–0% 分三阶段，核心颜色随阶段由红→紫→蓝白变化。技能轮转：
  - 环形弹幕（6/8/10 发随阶段）、瞄准三连发、召唤 2 只僵尸、诅咒法阵；
  - 阶段 2/3 追加冲锋（0.65 秒预警条长 12.8 米，0.85 秒 × 15 米/秒 = 12.75 米真实行程）与大范围新星（1.2 秒蓄力期间地面显示真实 14 米直径 `FX_TELEGRAPH` 预警圈，结束后切回 `FX_NOVA` 冲击波）。
  - 撞墙破防：冲锋撞上静态障碍或世界边界时触发 `BossStaggered`，进入 **2.2 秒 `WallStagger`** 硬直（前倾低头、核心与眼睛急促闪烁）；硬直期间玩家近战命中 Boss 额外造成 **+1 破防伤害**。普通冲锋结束仍为 1.0 秒 `Recover`。
- 击败 Boss 后进入 `RunState::Victory` 并记录该难度最佳通关时间；每摧毁一根柱子，雾色与清屏色向“黎明感”微调一档（纯氛围，不影响数值）。
- 魂火碎片：击杀骷髅掉 1、僵尸 2、墓卫 4、巫妖 5，清卫净除额外掉 2；5.5 米内磁吸、1.4 米内自动收集，12 秒未拾取闪烁消失。

### HUD 与小地图

- Playing HUD 显示种子、生命（含强化后的上限）、时间、`CYCLE` 昼夜行、分数、`SHARDS`、最佳分数、`PYLONS k/n`、`KILLS`、骷髅/僵尸/墓卫/巫妖槽位，以及冲刺/挥剑/魂火弹/格挡冷却条与魂火槽；站在生效中的诅咒法阵内会显示紫色 `CURSED`。
- `CYCLE` 昼夜行（`TIME` 下方）：`[0,52s)` 暖白 `DAY (XXs -> DUSK)`、`[52,60s)` 琥珀橙 `DUSK (NIGHT RISING)`、`[60,112s)` 幽蓝紫 `NIGHT (XXs -> DAWN)`、`[112,120s)` 青白 `DAWN (LIGHT BREAKS)`。
- 顶部方位导航条：净化阶段指向最近存活仪式柱（`NEXT PYLON   XX m`，青色）；`BossIntro` 指向 `(0,0)`、`BossFight` 指向 Boss 实时位置（紫红色 `THE HOLLOW KING   XX m`），不再在 Boss 阶段隐藏。
- Boss 战阶段屏幕顶部显示 `THE HOLLOW KING` 血条与 `PHASE n / 3`。
- 右上角小地图（半径约 62 px）显示世界边界、22 米仪式环、玩家白点、仪式柱菱形（存活青底 / 已毁灰 / 守卫触发红闪；存活时描边区分守卫原型：白边 BoneVolley、琥珀边 RisenPack、紫边 HexWard）、骷髅红点、僵尸橙点、墓卫橙红大点、巫妖绿点与 Boss 紫色大点；使用绝对世界坐标，不随镜头旋转。
- 破柱商店界面：卡片显示 `Lv 当前 / 上限`、描述与价格；购买核心卡后其余卡置灰并显示 `CHOSEN FOR THIS PYLON`；下方提供 `REROLL SPOILS (4)` 与 `MEND VESSEL (5)` 按钮，也支持快捷键 `1/2/3/4/5` 与 `Space` 继续。
- Victory 结算显示 `THE HOLLOW RING IS BROKEN`、TIME / KILLS / SCORE、BEST CLEAR 与 NEW BEST 标记。

---

## 昼夜循环

昼夜以 120 秒为一轮，只在 Playing 状态推进（暂停与结算冻结），每次重开都从白天开始。

| 时段 | 时间 | daylight | 表现 |
|---|---|---:|---|
| 白天 | 0–52 秒 | 1 | 明亮天空、太阳、墓园可见；骷髅半透明、攻击变慢 |
| 黄昏 | 52–60 秒 | 1 → 0 | 天空与雾转向橙色，光照变暖 |
| 夜晚 | 60–112 秒 | 0 | 深色星空 + 月亮，骷髅恢复实体与原始节奏 |
| 黎明 | 112–120 秒 | 0 → 1 | 平滑过渡回白天 |

白天骷髅的削弱（用户可选定的“攻击节奏变慢”）：

| 项 | 白天倍率 | 夜晚倍率 |
|---|---:|---:|
| 蓄力时间（`WindupTime`） | ×1.5 | ×1.0 |
| 个体攻击冷却 | ×1.7 | ×1.0 |
| 全局发射间隔 | ×1.6 | ×1.0 |
| 实例不透明度 | 0.35 | 1.0 |

- 白天骷髅仍保留蓄力球与地面红圈预警，只是本体变得半透明，方位信息不会丢失。
- 昼夜参数集中在 `SurvivalGame::GetDaylightFactor()`（时段划分）与 `LitShapesApp::UpdateMainPassCB()`（环境光、方向光、雾、清屏色插值）。
- 天空是一个跟随玩家的大球壳，由 `Shaders/GameFX.hlsl` 的 `FX_SKY` 分支程序化绘制（渐变、太阳/月亮圆盘、星空），不占用任何纹理资源。

---

## 项目结构

```text
.
├─ Common/                      共享 D3D12 应用框架与工具
├─ Demos/
│  └─ C8_LitShapes/
│     ├─ LitShapesApp.h         游戏类声明（成员、池、调参结构体）
│     ├─ LitShapesApp.cpp       入口：WinMain、Initialize、每帧 Update/Draw
│     ├─ AppInternal.h          拆分后的内部共享助手（噪声/旧模型发光分组启发式/UI 缩放/名称表）
│     ├─ Pipeline.cpp           根签名、PSO、Shader/输入布局、FrameResource、描述符堆
│     ├─ PostProcess.cpp        HDR 离屏目标、Bloom、合成、阴影贴图、画质档、GPU 计时
│     ├─ SceneBuilder.cpp       材质（含 manifest 元数据与贴图映射）、竞技场、墓园、天穹、仪式柱落位、模型实例与碰撞体
│     ├─ RenderPools.cpp        所有渲染池构建与实例化绘制
│     ├─ VisualSync.cpp         相机、输入、per-object/材质/PassCB 上传、玩家与天空同步
│     ├─ ActorVisuals.cpp       敌人/投射物/仪式柱/特效的可视同步与拖尾粒子
│     ├─ Hud.cpp                ImGui 菜单、HUD、小地图、商店、Boss 血条、F1 面板
│     ├─ GameFlow.cpp           开局/重开/暂停/热键/事件分派/设置与成绩读写
│     ├─ SurvivalGame.h/.cpp    纯 CPU 游戏模拟，不依赖 D3D12（战斗、碰撞、仪式柱、商店、Boss、昼夜与白天削弱）
│     ├─ SurvivalGameTests.cpp  无头回归测试（不创建窗口或 D3D12 设备）
│     ├─ SurvivalGameTests.h    自测入口声明
│     ├─ ProceduralAudio.h/.cpp XAudio2 程序化音效
│     ├─ FrameResource.h/.cpp   每帧命令分配器、上传缓冲和 fence
│     ├─ LitShapes.sln
│     └─ packages/              Microsoft.Direct3D.D3D12 NuGet 包
├─ External/                    DirectXTK12、Dear ImGui、DXC（不要修改）
├─ Models/
│  ├─ skull/                    哥特骷髅 V2（skull_00.txt，3,756 面；运行时优先）
│  ├─ skull.txt                 书例骷髅高模（60,339 面；新骷髅缺失时回退，永不修改）
│  ├─ player_skinned_v2/        骑士 V2 蒙皮模型 + player_rig.txt（25 骨 / 9 片段；运行时优先）
│  ├─ player_skinned/           骑士 V1 蒙皮回退（22 骨 / 6 片段）
│  ├─ player/                   玩家骑士静态回退模型（7 个色组 + manifest.txt）
│  ├─ zombie_v2/ lich_v2/ boss_v2/  敌人 V2 静态模型（运行时优先，带材质元数据）
│  ├─ warden_skinned/           墓卫蒙皮模型 + warden_rig.txt（24 骨 / 7 片段；运行时优先）
│  ├─ zombie/ warden/ lich/ boss/   旧静态回退模型
│  ├─ props/                    墓园道具（每类含旧目录与 *_v2 目录：headstone_a、tree、crypt…）
│  ├─ car.txt / *.m3d           书例旧资产（当前构建未复制、运行时未引用）
│  ├─ src/                      外部与 Blender 原始文件（.glb 存档，含旧骑士参考）
│  └─ SOURCES.md                资产来源/许可与回退说明
├─ Textures/                    程序化调制贴图（7 张 *_detail.png；构建同步到 bin\Textures\）
├─ Shaders/                     C++/HLSL 共享结构、光照和游戏效果
├─ tools/
│  ├─ gothic_assets.py          新资产管线入口（numpy 直出文本模型 / rig / manifest）
│  ├─ gothic_core.py            几何、SDF、法线、绕序定向、文本格式写出
│  ├─ gothic_models.py          17 个资产定义（骷髅/骑士/墓卫/僵尸/巫妖/Boss/道具）
│  ├─ gen_textures.py           程序化可平铺调制贴图
│  ├─ model_stats.py            只读校验（面数/骨数/片段/权重/绕序/格式）
│  ├─ gothic_preview.py         软件光栅预览（含蒙皮姿态与背面剔除）
│  ├─ blender_assets.py         旧 Blender 程序化建模 + 预览渲染脚本
│  ├─ glb_to_model.py           旧 GLB → 项目文本模型的转换脚本
│  └─ run_selftest.bat          3 档 × 3 种子无头回归矩阵
├─ docs/
│  ├─ PERF_LOG.md               性能/画面基线、各阶段数据与回退测试记录
│  ├─ SSAO_EVALUATION.md        SSAO 可行性评估（结论 no-go）
│  └─ archive/                  历史审查、计划与评审记录（非当前规范）
├─ bin/                         运行时目录：exe、Shader、模型、贴图、Agility SDK DLL
├─ build_C8.bat
├─ fix_toolset.ps1
├─ AGENTS.md                     AI 与开发者共同遵循的项目规范
└─ README.md                    玩家与开发者说明（本文件）
```

### 运行时目录

`build_C8.bat` 会把以下资源放入 `bin\`：

- 全部 `Shaders/*.hlsl` 与 `*.h` → `bin\Shaders\`
- `Models/skull.txt` → `bin\Models\`；`Models/skull/*.txt` → `bin\Models\skull\`
- `Models/player/*.txt` → `bin\Models\player\`
- `Models/player_skinned/*.txt`、`Models/player_skinned_v2/*.txt` → `bin\Models\player_skinned\`、`bin\Models\player_skinned_v2\`
- `Models/zombie/*.txt`、`Models/zombie_v2/*.txt` → 对应目录
- `Models/warden/*.txt`、`Models/warden_skinned/*.txt`、`Models/lich/*.txt`、`Models/lich_v2/*.txt`、`Models/boss/*.txt`、`Models/boss_v2/*.txt` → 对应目录
- `Models/props/**`（每种道具一个子目录，含全部 `*_v2`）→ `bin\Models\props\`
- `Textures/*.png` → `bin\Textures\`
- `dxcompiler.dll`、`dxil.dll` → `bin\`
- `D3D12Core.dll`、`d3d12SDKLayers.dll` → `bin\D3D12\`

`d3dApp.cpp` 导出了 Agility SDK 所需的：

```cpp
D3D12SDKVersion = 614
D3D12SDKPath    = ".\\D3D12\\"
```

因此 Debug 构建不仅需要 `D3D12Core.dll`，还需要调试层的 `d3d12SDKLayers.dll`。

---

## 架构说明

### 分层

- `Common/`：窗口、设备、命令队列、描述符堆、上传批次、几何生成、模型解析、ImGui 接入等公共能力。
- `Demos/C8_LitShapes/`：本游戏的全部逻辑与渲染整合。
- `Shaders/SharedTypes.h`：C++ 与 HLSL 共用的唯一结构布局来源。
- `Shaders/BasicLit.hlsl`：受光照的场景物体、表面族 10–18 程序化细节（地砖/泥土/石/木/金属/骨/布/锈铁/黑曜石）、三平面调制贴图、自发光、逐实例透明度（白天骷髅淡出）和距离雾。
- `Shaders/GameFX.hlsl`：无光照效果（`FX_FIRE_CORE` 到 `FX_GROUND_GLOW` 共 14 种），包括火球核心、光晕、拖尾、蓄力、预警光圈、眼睛、幽魂轮廓、挥剑弧光（`FX_SLASH`）、地面光斑（`FX_GROUND_GLOW`）和程序化天穹（`FX_SKY`）。
- `External/`：第三方源码，保持原样。

### 游戏逻辑与渲染分离

`SurvivalGame` 是纯 CPU 模块，不包含 D3D12、ImGui 或音频引用。它负责：

- `Ready / Playing / Paused / GameOver / Victory` 状态机
- 难度预设（`DifficultyPreset`）与分档倍率
- 玩家移动、冲刺（`TryDash()` / `DashTime`）与 65 米世界边界
- 3–6 个骷髅的编队移动、出生和个体攻击冷却
- 0–3 只僵尸的出生、追踪、接触伤害与击退硬直（`UpdateZombies()`）
- 近战扇形判定（`TryMelee()`）、魂火弹固定池与扫掠碰撞（`TryFireBolt()` / `UpdateBolts()`）
- 敌人生命、受击闪烁、击杀计分与补员延迟（`KillSkull()` / `KillZombie()` / `SpawnReinforcements()`）
- 静态圆形碰撞体、推出式滑移与投射物拦截（`SetStaticColliders()` / `ResolveStaticColliders()`）
- 4–6 根仪式柱的守卫波次、近战伤害、摧毁与通关（`UpdatePylons()`）
- 全局攻击调度（`UpdateAttacks()` 内联实现）
- 固定容量火球池、连续线段碰撞
- 昼夜计时 `mDayTime` 与 `GetDaylightFactor()`，以及白天对蓄力/冷却/发射间隔和僵尸速度的削弱
- 生命、无敌、分数和游戏事件

渲染与操作系统事件只读取 `SurvivalGame` 的公开状态，并通过事件与音效同步（以下为节选，完整列表见 `SurvivalGame.h` 的 `EventType`）：

```text
ChargeStarted / FireballFired / PlayerHit / PlayerDied / ChargeCancelled /
DashStarted / ZombieSpawned / FireballBurst /
MeleeSwung / MeleeHit / BoltFired / BoltBurst / ZombieKilled / EnemyKilled /
PylonDamaged / PylonDestroyed / GuardTriggered / VictoryReached
```

`FireballBurst` / `BoltBurst` / `MeleeHit` / 击杀与仪式柱事件携带世界坐标，供渲染层生成火花、震屏、小地图红闪与音效。`MaxEvents` 为 128。

### 每帧顺序

`LitShapesApp::Update()` 的主流程：

1. 轮询菜单/暂停热键（`PollHotkeys()`）与移动、冲刺、挥剑、魂火弹、格挡、大招输入（`GetAsyncKeyState` 边沿检测）
2. 读取 WASD，Playing 状态下推进 `SurvivalGame::Advance()` 并处理游戏事件
3. 处理游戏事件（音效、受击闪光、震屏、爆点粒子、破柱计数、小地图红闪、最佳成绩）
4. 同步玩家、骷髅实例、僵尸、墓卫、巫妖、Boss、火球、魂火弹、仪式柱、法阵、碎片、挥剑弧光/护盾/新星、拖尾、蓄力球和预警光圈
5. 更新跟随相机（含震屏与冲刺 FOV 冲击）
6. 轮换 `FrameResource` 并等待对应 fence，读取 GPU 时间戳
7. 上传 per-object CB、实例数据、材质和 `PerPassCB`

`Draw()` 的绘制顺序：

```text
阴影 depth-only pass → 天空 → Opaque → Skinned → 骷髅实例 → FxOpaque → FxAdditive → HDR/Bloom 后处理 → ImGui
```

天空单独占一个 `RenderLayer::Sky` 层并位于阴影 pass 之后先绘制，因此半透明骷髅可以正确叠加在天空之上；`RenderLayer::Skinned` 层可同时包含玩家与多只蒙皮墓卫，`DrawRenderItems()` 为每个 `UsesBones` 部件逐项绑定它当帧的骨骼常量缓冲（`SkinnedCB`，每演员一份，随 `GraphicsMemory` 帧生命周期回收）；不透明与蒙皮绘制都先用 `SubmeshGeometry::Bounds` 做 CPU 视锥剔除（阴影通道用光源视锥）。后处理把 HDR 离屏场景 + Bloom 合成到交换链，ImGui 最后直接绘制到后缓冲。

### 渲染资源池

游戏在初始化时一次性创建所有 `RenderItem`，运行中只更新可见性和世界矩阵：

- 玩家骑士的 7 个颜色分组（优先 `Models/player_skinned_v2/`，失败回退 `player_skinned/` → `player/` → 幽灵）
- 跟随玩家的幽火核心与光晕
- 3 个僵尸演员（每个含模型色组部件 + 2 个 FX 眼睛；优先 `zombie_v2`，模型缺失时回退旧模型 → 盒/球简模）
- 3 个墓卫演员与 2 个巫妖演员（墓卫优先 `warden_skinned` 蒙皮模型 + 逐演员骨骼 CB，回退静态 `warden/` → 盒/球简模；巫妖优先 `lich_v2`；非蒙皮路径保留 2 个 FX 眼睛）
- 1 个 Boss 演员（模型色组/核心 + 2 个独立发光眼球；模型缺失时回退为盒/球拼装体）
- 6 个敌人蓄力球
- 6 个地面预警光圈
- 12 个火球核心与 12 个光晕
- 4 个魂火弹核心与 4 个光晕
- 1 个挥剑弧光 quad（`FX_SLASH`，与 0.4 秒挥剑动画同步）
- 3 个墓卫冲锋预警条、1 个 Boss 冲锋预警条、1 个 Boss 新星环、1 个格挡护盾弧光、1 个魂火新星环、4 个诅咒法阵、24 个魂火碎片核心与光晕
- 6 个仪式柱演员：每根含 `ritual_pylon_v2` 模型色组部件（缺失时回退旧模型或石座 + 石柱 + 水晶）、青色水晶发光球、警戒/HP 圈、地面青色光斑和摧毁后的焦痕
- 96 个加法混合拖尾（火球橙 / 冲刺与魂火弹青色魂火共用池，另承载玩家魂灯余烬）
- 6 个石灯笼地面暖色光斑（`FX_GROUND_GLOW`）
- 天空穹顶、仪式场地、16 根仪式石柱、墓园道具（`props/*_v2` 优先，回退旧模型/程序化拼装：圆顶/哥特墓碑、凯尔特十字、枯树、陵墓、铁栅栏、方尖碑、石灯笼、坟丘、远山）和装饰骷髅

墓园道具通过 `AddModelInstance(type, world)` 落位：同一落点的每个颜色分组各创建一个 `RenderItem` 并共享世界矩阵；模型缺失时墓碑/十字/枯树/石柱/仪式柱回退到程序化拼装，其余道具直接跳过，不会崩溃。僵尸演员由 `UpdateZombieVisuals()` 驱动（从地里爬出、行走起伏、朝向平滑、受击眼睛骤亮、死亡下沉与熄灭）；墓卫蒙皮路径由 `UpdateSkinnedWardenAnim()` 驱动 7 片段动画并逐演员绑定骨骼 CB。仪式柱不走 `AddModelInstance`，而由 `BuildPylons()` 建立独立演员，便于逐根切换存活/摧毁状态；`UpdatePylonVisuals()` 每帧更新水晶亮度、HP 圈进度、地面光斑和焦痕可见性。`UpdateBoltVisuals()` / `UpdateSlashVisual()` 分别驱动魂火弹核心光晕和地面斩击弧光。

动态骷髅与装饰骷髅共用 `mSkullInstances` 和一次 `DrawIndexedInstanced` 调用。每只骷髅的材质通过 `InstanceData::MaterialIndex` 选择：

- 普通状态：`enemyBone`
- 蓄力状态：`enemyCharge`

`InstanceData::Alpha` 控制逐实例不透明度，白天骷髅按 `GetDaylightFactor()` 淡到 0.35。

`mSkullInstances` 当前容量为 32，足够 6 个动态敌人加 12 个装饰骷髅。

### 根签名与共享结构

根签名保持 5 个根参数：

| 参数 | 绑定 |
|---|---|
| `GFX_ROOT_ARG_OBJECT_CBV` | CBV `b0`，`PerObjectCB` |
| `GFX_ROOT_ARG_PASS_CBV` | CBV `b1`，`PerPassCB` |
| `GFX_ROOT_ARG_MATERIAL_SRV` | SRV `t0`，`MaterialData` 结构化缓冲 |
| `GFX_ROOT_ARG_INSTANCEDATA_SRV` | SRV `t1`，`InstanceData` 结构化缓冲 |
| `GFX_ROOT_ARG_BONES_CBV` | CBV `b2`，`SkinnedCB`（逐演员骨骼调色板：玩家与墓卫各一份，`DrawRenderItems` 逐项绑定） |

映射枚举位于 `Demos/C8_LitShapes/FrameResource.h`，必须和 `LitShapesApp::BuildRootSignature()` 的参数顺序保持一致。根签名同时启用 `CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED` 与 `SAMPLER_HEAP_DIRECTLY_INDEXED`，Shader 通过 `ResourceDescriptorHeap` / `SamplerDescriptorHeap` 直接索引描述符。

`Shaders/SharedTypes.h` 同时被 C++ 与 HLSL 包含。修改任何结构字段顺序或对齐方式都可能同时破坏 CPU 与 GPU 两端，尤其是：

- `PerObjectCB`
- `PerPassCB`
- `MaterialData`
- `InstanceData`

游戏效果不会新增 cbuffer 字段。`GameFX.hlsl` 通过现有的：

```hlsl
gMiscUint4.x      // 效果类型 / BasicLit 表面族或 FX 类型
gMiscUint4.y      // 程序化材质总开关（F1）
gMiscUint4.z      // BasicLit 自发光标志
gMiscUint4.w      // 贴图细节开关（F1 Texture Detail）
gMiscFloat4.x    // 强度（BasicLit 自发光 / FX 强度）
gMiscFloat4.y    // 随机种子/相位
gMiscFloat4.z    // 蓄力进度 / 光斑色调选择
```

传递每对象效果参数。`BasicLit.hlsl` 的表面族分支：10 地砖（已减弱砖缝并加不规则扰动）、11 泥土、12 风化石、13 木、14 金属、15 骨、16 布、17 锈铁、18 黑曜/仪式石。天空复用同一机制：`gMiscUint4.x == 7` 时，`gMiscFloat4.xyz` 是太阳方向、`gMiscFloat4.w` 是 daylight，因此 `PerPassCB` 的字段完全不需要新增。

### 材质、调制贴图与自发光

- **三平面调制贴图**：`Textures/<name>.png`（512² 线性 RGBA，可平铺；R=明度调制均值 0.5，G=粗糙度偏移均值 0.5，B=高度预留，A=1）由 `tools/gen_textures.py` 生成。`LitShapesApp::Initialize()` 在 `mUploadBatch->Begin/End` 窗口内用 WIC 加载并生成 mip，随后在 `BuildCbvSrvUavDescriptorHeap()` 之后为每张贴图分配 bindless SRV 索引（索引 0 预留给"无贴图"哨兵）。文件缺失时返回索引 0，不阻塞启动。
- **BasicLit 采样**：VS 在蒙皮前把本地位置/法线插值到 PS；PS 在 `gMiscUint4.w != 0 && matData.DiffuseMapIndex != 0` 时，按 `pow(abs(localNormal), 4)` 权重在本地空间做三平面投影（1 张贴图 ≈ 2 个模型单位），`albedo.rgb *= R * 2.0`，`roughness += (G - 0.5) * 0.30`。因为采样在蒙皮前本地空间，动画不会导致"贴图游泳"。
- **自发光**：材质元数据 `emissive=` > 0 时 `Material::EmissiveStrength` 生效；`AddRenderItem()` 把强度写入 `RenderItem::FxParams.x`（非发光材质显式写 0），`UpdatePerObjectCB()` 写 `gMiscUint4.z` 标志，`BasicLit.hlsl` 在光照之后、雾之前累加 `diffuseAlbedo.rgb * gMiscFloat4.x`。发光件保留在受光层，仍吃雾与 Bloom。
- **manifest 可选列**：`<文件> R G B roughness [surface=<id>] [emissive=<强度>] [tex=<贴图名>]`。`TxtModelPart` 新增 CPU 字段 `SurfaceType`（默认 -1 走旧启发式）、`Emissive`、`TextureSet`；两个 manifest 读取器（静态与蒙皮）共用解析逻辑，旧 5 列 manifest 完全兼容。
- **局部点光**：`UpdateMainPassCB()` 在玩家魂灯、骷髅蓄力、最近火球（≤4）之外，把最近的 ≤4 盏石灯笼/存活仪式柱加入点光候选池（按距玩家距离排序，强度随 daylight 衰减），总数保持在 `MaxLights = 16` 内。
- **表面族 17/18**：17 锈铁（栅栏）与 18 黑曜/仪式石（仪式柱石座），细节由 `BasicLit.hlsl` 的程序化分支实现，同时叠加调制贴图。

### Shader 编译与资源暂存

HLSL 不在构建期编译，而是在启动时用 DXC 从 `bin\Shaders\` 读取并编译。

- `build_C8.bat` 会复制所有 HLSL。
- 直接在 Visual Studio 构建时，只有 `CopyFileToFolders` 中列出的文件会被复制。
- 当前已列出的 Shader：
  - `SharedTypes.h`
  - `Common.hlsl`
  - `LightingUtil.hlsl`
  - `BasicColor.hlsl`（仍复制，但当前活跃管线未引用）
  - `BasicLit.hlsl`
  - `GameFX.hlsl`
  - `ShadowDepth.hlsl`
  - `PostProcess.hlsl`

新增 Shader 后，必须同时更新 `LitShapes.vcxproj` 的复制项，或坚持使用 `build_C8.bat`。否则运行时会弹出 “... not found.”。

Debug 构建会为运行时编译的 Shader 写入 `bin\HLSL PDB\`。

### 矩阵约定

项目使用行主序矩阵和 `mul(vector, matrix)`：

- `RenderItem::World` 保存 CPU 端行主序世界矩阵。
- 上传 cbuffer 前在 `UpdatePerObjectCB()` 中统一转置。
- `InstanceData::World` 在上传结构化缓冲前直接转置。
- 任何新增矩阵上传路径都必须确认只转置一次。

### 音效

`ProceduralAudio` 直接使用 Windows SDK 的 XAudio2：

- 启动时合成 22050 Hz / 16-bit / mono PCM
- 环境低鸣、充能、发射、受击、死亡全部为运行时生成
- 最多 2 个并发充能 voice 和 12 个一次性效果 voice
- 根据敌人相对相机右侧的方向做左右声像
- 墓卫（护甲摩擦 + 铁板坍塌）、巫妖（上扬涌音 + 幽魂啸叫）、Boss（次低频咆哮 + 阶段推进音）与魂火碎片拾取各有专属音色（M10-2）
- 初始化失败或无音频设备时自动静音，游戏继续运行

没有 WAV/MP3 资产需要复制。

---

## 调参与扩展建议

### 调整游戏手感

优先修改：

- `SurvivalGame.h`：生命、无敌、移动速度、火球半径/寿命、世界半径、近战/魂火弹/仪式柱常量（含近战三段时间、招架保护窗、共鸣与符印参数、Boss 撞墙硬直）、冲刺与僵尸常量、`DayCycleLength`
- `SurvivalGame::DifficultyAt()`：难度阶段、骷髅/僵尸数量、火球速度、瞄准提前量、冷却、同时蓄力数，以及三档预设的时间轴与倍率（`SetDifficultyPreset()`）
- `LitShapesApp::UpdateImgui()` 的 Ready 分支：启动菜单文案、难度说明与最佳成绩显示
- `SurvivalGame::GetDaylightFactor()`：昼夜时段划分；白天倍率在 `EffectiveWindupTime()`、`FireEnemyProjectile()` 与 `UpdateZombies()` 中
- `SurvivalGame::Tuning`（`SurvivalGame.h`，也可在 F1 面板实时调）：编队半径/漂移/摆动、侧翼分道、后撤半径、攻击距离带与方位夹角、瞄准散布、出生点间距与硬下限、僵尸摆动、墓卫交战距离
- `LitShapesApp::PropTuning`（`LitShapesApp.h`）：每类道具的碰撞半径（构建时生效）
- `LitShapesApp::DayNightKeys`（`LitShapesApp.h`）：环境光、方向光、雾、清屏色的昼夜端点与黄昏权重、夜晚曝光提亮
- `SurvivalGame::UpdateZombies()` / `UpdateWardens()`：接触判定、击退与诅咒法阵双向减速
- `SurvivalGame::TryMelee()` / `UpdateMelee()` / `PerformMeleeSweep()`：近战前摇/扫掠/收招、输入缓冲、范围、扇形、伤害、击退与符印加成
- `SurvivalGame::UpdateFireballs()`：正面护盾拦截、招架连发保护、弹反反弹与 Volatile Return 爆破
- `SurvivalGame::TryFireBolt()` / `UpdateBolts()`：魂火弹速度、寿命、冷却、伤害与碰撞
- `SurvivalGame::OpenShop()` / `DealUpgradeOffers()`：商店候选池、单店限购、重随与修补规则
- `SurvivalGame::UpdatePylons()` / `AssignPylonArchetypes()`：仪式柱数量、HP、种子守卫原型、满池远端征调与清卫奖励
- `LitShapesApp::BuildPylons()`：仪式柱模型/回退外观、水晶、HP 圈与焦痕
- `LitShapesApp::BuildArena()` / `BuildGraveyard()` 中的 `AddStaticCollider()`：道具碰撞半径
- `SurvivalGame::TryStartAttack()`：瞄准提前量与 ±3° 散布
- `LitShapesApp::UpdateMainPassCB()`：昼夜环境光、方向光、雾、清屏色插值
- `LitShapesApp::BuildMaterials()`：材质颜色与粗糙度
- `Shaders/GameFX.hlsl`：脉动、颜色、边缘强度、光圈形态、挥剑弧光、天空渐变与日月
- `ProceduralAudio::GenerateSounds()`：音高、包络和音量

### 新增一种效果

1. 在 `Shaders/GameFX.hlsl` 增加效果常量与分支。
2. 用 `PerObjectCB::gMiscUint4/gMiscFloat4` 传参数，不要随意扩展共享 cbuffer。
3. 在 `LitShapesApp` 的固定池中预建 `RenderItem`。
4. 选择层：
   - 需要在所有不透明物之前铺底 → `RenderLayer::Sky` / `fx_sky`
   - 需要写深度的发光体 → `RenderLayer::FxOpaque` / `fx_opaque`
   - 光晕、拖尾、地面法阵 → `RenderLayer::FxAdditive` / `fx_additive`

### 新增 Shader

1. 放入 `Shaders/`。
2. 在 `build_C8.bat` 路径下构建，或给 `LitShapes.vcxproj` 增加 `CopyFileToFolders`。
3. 通过 `d3dUtil::CompileShader(L"Shaders\\YourShader.hlsl", args)` 运行时编译。
4. 记得把新 `.hlsl` 加入源码管理；`bin/Shaders` 中的副本只是构建产物。

### 修改敌人数

当前常量假设最多 6 个骷髅。若要突破：

- 修改 `SurvivalGame::MaxEnemies`
- 检查 `mChargeItems`、`mTelegraphItems` 数组容量
- 检查 `mSkullInstances` 与 `FrameResource` 的实例容量
- HUD 中的 `SKULLS x / 6` 自动取自 `SurvivalGame::MaxEnemies`，无需手动调整
- 复核攻击调度器、火球池与灯光上限

僵尸数量上限在 `SurvivalGame::MaxZombies`；HUD 的 `RISEN x / 3` 同样自动取值。

### 添加纹理或模型

纹理加载路径已接入：

1. 把可平铺 PNG 放到 `Textures/<name>.png`（`build_C8.bat` 会同步到 `bin\Textures\`）。
2. `LitShapesApp::LoadTextureSet()` 在初始化上传批次内用 `CreateWICTextureFromFile(..., /*generateMips*/ true)` 加载；`RegisterTextureSrvs()` 为每张图分配 `CbvSrvUavHeap` 的 bindless SRV 索引（索引 0 为无贴图哨兵）。
3. manifest 行尾加 `tex=<name>`，`<name>` 是不带 `.png` 的贴图文件名（如 `tex=stone_detail` 对应 `Textures/stone_detail.png`）。
4. `Material::AlbedoBindlessIndex` 在材质构建时填写；`UpdateMaterialBuffer()` 写入 `MaterialData::DiffuseMapIndex`；`BasicLit.hlsl` 用 `ResourceDescriptorHeap[index]` + `GetAnisoWrapSampler()` 做三平面采样。
5. 贴图只是明暗/粗糙度调制，不改变 manifest 的基础色相与基准粗糙度；缺失文件会自动回退纯色 + 程序化细节。

`.m3d` 模型仍可走 `LoadM3d`，但它当前未被游戏代码调用；运行时 `bin\Models` 包含 `skull.txt`、`skull/`、`player/`、`player_skinned/`、`player_skinned_v2/`、`zombie/`、`zombie_v2/`、`warden/`、`warden_skinned/`、`lich/`、`lich_v2/`、`boss/`、`boss_v2/` 与 `props/`（含全部 `*_v2`）。

**7 张程序化调制贴图**：`stone_detail` / `rune_detail` / `crystal_detail` / `metal_detail` / `cloth_detail` / `bone_detail` / `wood_detail`，均由 `tools/gen_textures.py` 生成并通过可平铺校验；全部新模型的 `manifest.txt` 带有 `surface=` / `emissive=` / `tex=` 可选列并在运行时生效。

### 用新资产管线制作 / 替换模型（推荐）

`tools/gothic_assets.py` 不依赖 Blender，直接用 numpy 生成项目文本模型、manifest 与 rig
（含 SDF 建模、倒角、多骨权重、按资产选择的动作表和绕序自动定向）：

```bat
python tools\gothic_assets.py --list                :: 列出 17 个资产与输出目录
python tools\gothic_assets.py --asset all           :: 重新生成全部资产
python tools\gothic_assets.py --asset knight        :: 单个资产
python tools\model_stats.py Models\player_skinned_v2            :: 只读校验
python tools\gothic_preview.py Models\warden_skinned --cull --clip Charge --times 0,0.3
```

- 输出全部落在新目录（`Models/skull`、`Models/*_v2`、`Models/props/*_v2`、`Models/warden_skinned`），旧资产保持不变；
  运行时已优先加载新目录并在缺失时自动回退旧资产；`build_C8.bat` 已同步全部新目录与 `Textures/`。
- manifest 行格式：`文件名 R G B roughness [surface=<id>] [emissive=<强度>] [tex=<贴图名>]`；旧 5 列 manifest 继续有效。
- `tools/model_stats.py` 按 `Common/d3dUtil.cpp` 的解析规则校验面数、骨数（≤96）、关节索引
  （≤255）、权重和、片段时长与绕序体积；`tools/gothic_preview.py` 的 `--cull` 与游戏主通道一致
  （`D3D12_CULL_MODE_BACK`），可直接看出内外翻转问题。
- 资产来源与许可登记见 `Models/SOURCES.md`。

### 用 Blender 制作 / 替换模型（旧管线）

`tools/blender_assets.py` 用 Blender 无头模式程序化生成全部墓园道具、玩家骑士和本项目生成的敌人模型（僵尸、墓卫、巫妖、Boss）：

```bat
blender.exe --background --factory-startup --python tools/blender_assets.py -- ^
  --asset all --out Models/src/blender --preview .screenshots
```

- 每个资产导出一个 GLB，并用 Workbench 渲染 `.screenshots/blender_<asset>.png` 预览图。
- 资产以真实米制建模（`--height 0` 转换时保持尺寸）；角色由转换器归一化身高（骑士 1.8 米、僵尸 1.65 米）。
- 生成后转换到游戏格式：

```bat
:: 道具（保持模型尺寸）
python tools/glb_to_model.py Models/src/blender/tree.glb Models/props/tree --height 0 --prefix tree
python tools/glb_to_model.py Models/src/blender/ritual_pylon.glb Models/props/ritual_pylon --height 0 --prefix ritual_pylon
:: 僵尸 / 骑士（归一化身高）
python tools/glb_to_model.py Models/src/blender/zombie.glb Models/zombie --height 1.65 --prefix zombie
python tools/glb_to_model.py Models/src/blender/knight.glb Models/player --height 1.8 --prefix player
```

- 道具逻辑键名与 `LitShapesApp.cpp` 的 `loadPropSet` 调用一致（如 `headstone_a`、`ritual_pylon`）；新增道具还需同步 `build_C8.bat` 拷贝清单与 `BuildGraveyard()` / `BuildArena()` / `BuildPylons()` 的落位。
- 每个资产按材质拆成多个 `*_XX.txt`，`manifest.txt` 第一行是注释，之后每行 `文件名 R G B roughness`（新管线可附带 `surface=` / `emissive=` / `tex=` 可选列）。
- 旧管线转换器 `glb_to_model.py` 已在 `apply_bake` 中对 X 镜像做三角形绕序翻转；仓库中现有旧资产文件未重新生成，仍保留镜像绕序（仅作回退路径）。

### 玩家骑士与墓卫骨骼动画

玩家骑士优先使用 `Models/player_skinned_v2/`（新管线 `tools/gothic_assets.py` 生成的 25 骨 / 9 片段 rig，2,642 三角面，1.80 m）；`Models/player_skinned/`（旧 Blender 22 骨 / 6 片段）保留为回退。

- `manifest.txt` 与 `player_XX.txt`：每个材质色组一个蒙皮网格，顶点额外带 3 个权重和 4 个骨骼索引（`SkinCount: 4`；第 4 个权重由着色器按 1-和 补齐）。
- `player_rig.txt`：骨骼父级、逆绑定矩阵与 9 个动画片段（Idle / Walk / Run / Attack / Cast / Hit / Dash / Block / Death）的关键帧。
- 运行时 `d3dUtil::BuildSkinnedTxtModelGeometrySet()` 加载几何与骨架；`SkinnedData` 负责片段插值和多片段混合；`UpdateSkinnedPlayerVisuals()` 按移动速度混合 Idle/Walk/Run，并由 `MeleeSwung` / `BoltFired` / `PlayerHit` / `DashStarted` / `PlayerDied` 事件触发 Attack/Cast/Hit/Dash/Death 一次性动作；`Block` 是按住 Q/中键期间的持续层（`mGame.IsBlocking()` 轮询，约 0.08 s 淡入淡出）。
- 动作优先级 Death > Hit > Attack > Dash > Cast；Death 末帧保持且不可被其他动作打断；`TriggerPlayerAction()` 与 `Block` 权重均按 `HasClip` 容错，旧 6 片段 rig 自动跳过缺失片段、不崩溃。
- 渲染走 `RenderLayer::Skinned` + `skinned` PSO；`BasicLit.hlsl` 的 `SKINNED` 分支在 VS 中做蒙皮，骨骼矩阵从根签名 b2（`SkinnedCB`）读取；`DrawRenderItems()` 为每个 `UsesBones` 部件逐项绑定当帧骨骼 CB（玩家与每只墓卫各一份）。
- **墓卫蒙皮（S3）**：`Models/warden_skinned/` 为 24 骨 / 7 片段（Spawn / Stalk / Windup / Charge / Recover / Hit / Death），3,066 三角面、6 色组（含绑定 Head 骨的 `eyes` 与 `rune` 自发光色组）；`UpdateSkinnedWardenAnim()` 按 `WardenPhase` / `PhaseTimer` / `SpawnTimer` / `HitFlash` 驱动片段并带 0.10 s 交叉淡入，蓄力/受击时通过 `FxParams.x` 提升发光部件强度，眼窝对齐运行时 FX 眼位（蒙皮路径不再创建独立眼睛球）。
- 清空/重置：`ResetPlayerAnimation()`、`StartGame()` / `RestartGame()` 会清零动画与 `mWardenAnim` 状态。
- 重新生成（新管线）：

```bat
python tools\gothic_assets.py --asset knight
python tools\gothic_assets.py --asset warden
python tools\model_stats.py Models\player_skinned_v2
python tools\model_stats.py Models\warden_skinned
```

> `--list` 显示的资产名与输出目录不同：`knight` → `Models/player_skinned_v2`，`warden` → `Models/warden_skinned`，`ritual_pylon` → `Models/props/ritual_pylon_v2`。

- 回退顺序：骑士 `player_skinned_v2` → `player_skinned` → `Models/player/` 静态骑士（`UpdateKnightVisuals()`）→ 程序化幽灵；墓卫 `warden_skinned` → 静态 `Models/warden/` → 盒/球简模。
- 当前动画为原地动画，位移/转向/碰撞仍由 `SurvivalGame` 负责；玩家近战判定为三段式（0.07 秒前摇 + 0.09 秒多步扫掠有效窗 + 0.29 秒收招），与 0.40 秒 `Clip Attack` 动画节奏对齐，但伤害在模拟层固定步结算。

---

## 调试

按 `F1` 显示调试面板，包含：

- 当前 RunState
- 昼夜时钟与当前 daylight 系数
- 玩家 XZ 坐标
- 活动火球数、蓄力数、活动魂火弹数与击杀数
- 破柱进度（`PYLONS k/n destroyed`）
- 相机 yaw/pitch
- 音频是否启用
- 每个骷髅敌人的阶段、距玩家距离和攻击冷却
- 每个僵尸的阶段、距玩家距离与攻击冷却
- 每个墓卫的阶段、距离与 HP；每个巫妖的阶段、距离、HP 与法阵冷却
- 玩家蒙皮模式（`SKIN`，显示 `skinned clips=N` 或 `static` / `ghost`）与当前动画片段/移动速度（`ANIM`）
- 渲染面板：Quality 档位（Low / Medium / High）、阴影贴图分辨率、GPU 帧耗时（`Show GPU Timing`）、上一帧场景统计（`Draws` 含主通道+阴影通道、`Visible`、`Triangles`、`Textures n/m`）、垂直同步、Bloom 开关 / 强度 / 阈值、太阳与月亮阴影开关、阴影贴图可视化、曝光、程序化材质开关、`Texture Detail` 调试开关（默认开，不持久化）
- Gameplay Tuning（可折叠）：编队半径、后撤半径、攻击距离带、瞄准散布、方位夹角、出生点间距、僵尸摆动、墓卫交战距离；`Reset Tuning` 恢复默认

### 画质档位

`F1` 面板或暂停菜单里的 `QUALITY` 提供三档，写入 `bin/settings.txt`。垂直同步默认开启，减少无上限渲染造成的 GPU 占用；暂停菜单和 `F1` 都可切换：

| 档位 | Bloom | 阴影 | 阴影贴图 |
|---|---|---|---|
| Low | 关 | 关 | 2048（不渲染） |
| Medium（默认） | 开 | 开 | 2048 × 2048 |
| High | 开 | 开 | 4096 × 4096 |

切换档位会重建阴影贴图（先 `FlushCommandQueue()` 等待在途帧），无需重启。

### GPU 耗时（M0-1）

`PostProcess.cpp` 里用 D3D12 timestamp query 对每帧命令列表做括弧采样（每个 FrameResource 一对时间戳，解析到 readback 缓冲，槽位复用时读取并做指数平滑），结果直接显示在 `F1` 渲染面板的 `GPU frame` 一行。这不是 CPU 帧时间，也不依赖 PIX/Nsight，可长期开着做验证。

无头自测（不创建窗口与 D3D12 设备）：

```bat
cd bin
LitShapes_debug64.exe --selftest --seed=20261209 --seconds=180 --preset=1
```

输出写入 `bin\selftest_result.txt`，包含击杀/破柱/格挡/弹反/大招统计、两次同参数运行的 `StateHash` 对比，以及各阶段定向用例。断言共十项，全部为 `PASS` 时退出码为 0：

| 断言 | 内容 |
|---|---|
| `DETERMINISM` | 同种子同输入两次运行 `StateHash` 一致 |
| `BLOCKTEST` | 正面火球必被弹反且无伤；侧面火球必命中 |
| `INPUTTEST` | 高刷新率下没有固定步的帧里产生的攻击边沿必须保留到下一个固定步 |
| `M5TEST` | 定向放置的墓卫必须预警 + 冲锋并命中；巫妖必须放下法阵并发射鬼火 |
| `M6M7TEST` | 破柱进入商店且模拟冻结、`ContinueShopping` 恢复（`shop`）；Boss 三阶段与击杀进 Victory（`boss`）；Boss 渲染插值快照（`interp`）；BossIntro 清空玩家弹体（`clear`） |
| `COMBATTEST` | G1：静止转向准星后 +Z 挥剑命中与 1.9 米护盾弹反、连发保护窗不扣血（`facing`）；前摇 0.07 秒内不扣血、扫掠窗精确命中一次、冷却尾端缓冲自动续剑、前摇冲刺取消（`melee`）；Boss 撞静态碰撞体进入 WallStagger 且近战 +1 破防伤害（`stagger`） |
| `SYNERGYTEST` | G2：完美弹反削减 12 米内仪式柱 1 HP 并上共鸣，近战命中再扣 2 HP 且震退柱旁僵尸（`resonance`）；生效法阵内僵尸推进距离约为无阵 0.65 倍（`hex`） |
| `SHOPTEST` | G3：单店购 1 张核心卡后二次购买 / 重随被拒、Mend 扣 4 回 1 血且每店限一次（`core`）；重随扣费 2→3、避开前卡面、满级属性卡与符印不再出现（`reroll`）；Riposte / VolatileReturn / VeilConduit 三枚符印定向验证（`riposte`/`volatile`/`veil`） |
| `GUARDTEST` | G4：BoneVolley / RisenPack / HexWard 三种守卫原型与法阵布点（`archetypes`）；满池时回收 22 米外最远槽位在柱周重激活（`conscript`）；清完守卫额外 +2 碎片与 +150 分（`reward`） |
| `THRESHOLDS` | 分数 / 存活时间 / 破柱数 / Boss 击杀数落在按档位写死的上下界内（数值见 `SurvivalGameTests.cpp` 的 `RunSelfTest()` `bounds` 表） |

`THRESHOLDS` 的上下界是 2026-12-10 在 seed 20261209 / 424242 / 777 上实测后回填的：Relaxed 分数 4000–12000、≥40 s、破柱≥3、Boss≥1；Standard 3500–12000、≥30 s、破柱≥3；Nightmare 1000–14000、≥10 s、破柱≥1。G1–G4 玩法改动后该上下界仍全部落在范围内，未放宽阈值。若后续设计改动导致越界，应调整数值或显式放宽阈值，而不是删掉断言。`tools/run_selftest.bat` 会检查上述全部断言关键字。

Debug 构建启用了 D3D12 调试层与 DXGI 调试工厂。若调试层报错，先检查：

- `d3d12SDKLayers.dll` 是否在 `bin\D3D12\`
- Shader 是否存在且位于 `bin\Shaders\`
- 描述符/根参数顺序是否与 `BuildRootSignature()` 一致
- 是否修改了 `SharedTypes.h` 但只重新编译了 C++ 或只替换了 Shader

---

## 常见问题

| 现象 | 原因与处理 |
|---|---|
| 启动弹出 `Shaders\... not found.` | 没有在 `bin\` 运行，或构建时未复制 Shader。使用 `build_C8.bat` 并检查 `bin\Shaders`。 |
| 启动弹出 `Models/skull/skull_00.txt and Models/skull.txt not found.` | 工作目录错误。必须从 `bin\` 启动，并确认 `build_C8.bat` 已复制 `bin\Models\skull\` 与 `skull.txt`。 |
| 找不到 `d3d12SDKLayers.dll` / `D3D12Core.dll` | 运行 `build_C8.bat` 复制 Agility SDK DLL，或手动放入 `bin\D3D12\`。 |
| MSBuild 报工具集不存在 | 工具集与 VS 版本不匹配。运行 `fix_toolset.ps1 -Toolset v143`，或安装对应工具集。 |
| 提示没有 D3D_FEATURE_LEVEL_12_2 GPU | 项目不启用 WARP 回退。换支持 12.2 的显卡或驱动。 |
| 游戏明显掉帧或 GPU 占用很高 | 默认垂直同步已开启；在暂停菜单把 `Quality` 设为 `Low`，并在 `F1` 面板检查 GPU 帧耗时。 |
| 出现主渲染队列 GPU fence 超时 / 设备错误 | 游戏不再无限等待主渲染队列。保留错误提示；更新显卡驱动、降低画质后重试，若仍复现需提供错误文本与显卡型号。 |
| 按键无响应 | 先确认窗口有焦点。游戏失焦会自动暂停，回到窗口后按 `Esc`/`P`/`Space` 恢复。 |
| 没有声音 | 音频设备不可用或 XAudio2 初始化失败时会静音；`F1` 面板的 `AUDIO` 显示 `off`。 |
| 鼠标突然出现/消失 | Playing 会捕获并隐藏鼠标；暂停或结算会释放。切出窗口会触发暂停。 |
| 每次退出后最佳成绩还在 | 这是设计行为，按难度保存在 `bin\best_score.txt`（`v2` 格式）。删除该文件即可重置三档记录。 |
| 启动后三档最佳成绩都是 0 | 旧格式成绩在新规则下作废，`v2` 首次写入时清零属预期行为。 |

---

## 已知限制

- 墓园开放为 65 米半径；墓碑、陵墓、树木、十字架、铁栅栏、方尖碑、石灯笼、竞技场石柱与存活仪式柱使用圆形碰撞体，坟丘、远山和装饰骷髅是装饰物，没有碰撞体。`SceneBuilder.cpp::BuildGraveyard()` 的墓碑采样半径为 24–68 米，可超出玩家 65 米活动边界，落在边界外的碰撞体不可达但无玩法影响。敌人使用「推出式滑移 + 前方探测绕行」而非全局寻路，极端夹角下仍可能短暂贴边。
- 镜头不与墓园道具做碰撞，靠近大型墓碑/陵墓时可能短暂穿入模型。
- 玩家没有跳跃；近战挥剑、魂火弹、格挡弹反与魂火新星是全部战斗手段。
- 仪式柱守卫波次不扩充渲染池：槽位已满时通过“回收 22 米外最远环境槽位并在柱周重激活”的远端征调解决，因此极端情况下（全部环境怪都在 22 米内或正在蓄力）仍可能少刷个别守卫。
- 玩家骑士（Idle / Walk / Run / Attack / Cast / Hit / Dash / Block / Death）与墓卫（Spawn / Stalk / Windup / Charge / Recover / Hit / Death）使用骨骼蒙皮动画；僵尸、巫妖、Boss 与全部道具仍为静态网格，动画感来自程序化起伏、爬出/下沉、冲锋前倾等。
- 结算后模拟（火球、敌人）随游戏逻辑冻结，但已有粒子会继续消散；这是 P9 的当前处理方式。
- 渲染使用 HDR 离屏目标 + 5 级 Bloom + ACES 近似色调映射，并有单张方向光阴影贴图（5×5 高斯加权 PCF，跟随玩家；Medium 2048 / High 4096，Low 不渲染）；没有 SSAO、体积雾或级联阴影。SSAO 评估结论为 no-go（见 `docs/SSAO_EVALUATION.md`），未加入 SSAO 代码。
- 纹理仅用于 7 张程序化调制贴图（R 明度 / G 粗糙度，三平面投影）；模型基础色仍来自 manifest，石材/木材/金属/骨/布料/锈铁/黑曜石等表面族细节由 `BasicLit.hlsl` 程序化分支叠加（F1 可分别关闭 `Procedural Materials` 与 `Texture Detail`）。
- CPU 视锥剔除只作用于带有效 `SubmeshGeometry::Bounds` 的不透明受光网格；蒙皮、FX、天空与骷髅实例化不做 CPU 剔除。
- 没有 Gamepad 支持。
- 最佳分数与最佳通关时间只保存在本地运行目录，没有网络排行榜。
- `build_C8.bat` 只构建 Debug；Release 需要在 Visual Studio 或 MSBuild 中手动构建。
- 仓库没有 CI 或 Lint。验证以 Debug 构建、D3D12 调试层、实际试玩和 `--selftest` 无头回归为主；`tools/run_selftest.bat` 会跑 3 档 × 3 种子的完整矩阵（确定性 / 弹反 / 输入锁存 / 精英 / 商店 + Boss / 战斗时序 / 共鸣与法阵 / 商店符印 / 守卫原型断言）。
- 设置保存在 `bin/settings.txt`（鼠标灵敏度、Y 轴反转、Bloom/阴影/材质开关与强度、垂直同步、画质档位与阴影贴图尺寸）。

---

## 第三方与外部依赖

- **DirectXTK12**：`External/DirectXTK12`，用于 `GraphicsMemory`、`ResourceUploadBatch` 等工具
- **Dear ImGui**：`External/imgui`，HUD/菜单
- **DXC**：`External/dxc`，运行时 Shader 编译
- **Microsoft.Direct3D.D3D12 1.610.4**：通过 `Demos/C8_LitShapes/packages` 引入的 Agility SDK
- **XAudio2**：Windows SDK 系统库

### 美术资源

- **Stylized Gothic Dark Fantasy 升级包（已接入运行时，S0.5–S4）**：由 `tools/gothic_assets.py` 生成，
  覆盖骷髅、骑士、蒙皮墓卫、僵尸、巫妖、Boss 与 11 个道具，另含 7 张程序化调制贴图；全部使用右手系外向绕序（主通道背面剔除下正确）与 manifest 材质元数据；清单与指标见 `Models/SOURCES.md`。
- 旧版资产（`tools/blender_assets.py` + `tools/glb_to_model.py` 生成）保留在新目录旁边作为"缺失即回退"路径；GLB 原件存档于 `Models/src/blender/`。旧 Blender 管线资产因转换器镜像 X 时未翻转绕序，在回退路径下是内外翻转的（见 `Models/SOURCES.md`）。
- 骷髅敌人优先使用项目自有哥特骷髅 `Models/skull/skull_00.txt`（3,756 面），缺失时回退书籍示例资源 `Models/skull.txt`（60,339 面，永不修改）。

#### 升级包指标（`tools/gothic_assets.py`，已接入）

| 资产 | 目录 | 色组 | 三角面 | 骨骼 / 片段 | 备注 |
|---|---|---:|---:|---|---|
| 骷髅 | `Models/skull/` | 1 | 3,756 | 静态 | 面朝 -Z，包围盒与 `skull.txt` 一致 |
| 骑士 | `Models/player_skinned_v2/` | 7 | 2,642 | 25 骨 / 9 片段 | 含 Dash / Block / Death 与披风链骨 |
| 墓卫 | `Models/warden_skinned/` | 6 | 3,066 | 24 骨 / 7 片段 | `eyes` 发光色组绑定 Head |
| 僵尸 | `Models/zombie_v2/` | 4 | 1,984 | 静态 | 眼窝对齐运行时 FX 眼位 |
| 巫妖 | `Models/lich_v2/` | 5 | 2,668 | 静态 | 眼窝对齐运行时 FX 眼位 |
| Boss | `Models/boss_v2/` | 5 | 8,544 | 静态 | 胸腔核心 + 骨翼 + 双层王冠 |
| 道具 ×11 | `Models/props/*_v2/` | 2–4 | 184–1,002 | 静态 | 占地与高度对齐旧道具 |

- 所有新资产使用右手系外向绕序（与 `Common/MeshGen.cpp`、`Models/skull.txt` 一致），
  在主通道背面剔除下渲染正确；**现有旧 Blender 管线资产文件因生成时转换器未翻转镜像绕序，
  在回退路径下仍会被内外翻转渲染**（`tools/glb_to_model.py::apply_bake` 已修复，重新生成后正常；见 `Models/SOURCES.md`）。
- 贴图只做明暗/粗糙度调制，不改变 manifest 决定的基础色与基准粗糙度。

#### 旧静态回退模型（M5 / M7，Blender 管线）

| 资产 | 目录 | 色组 | 三角面 | 尺寸（宽 × 高 × 深，米） | 发光组 |
|---|---|---:|---:|---|---|
| 墓卫 `warden` | `Models/warden/` | 5 | 1234 | 2.26 × 3.66 × 1.19 | `warden_03`（橙色符文） |
| 巫妖 `lich` | `Models/lich/` | 5 | 1024 | 1.34 × 2.66 × 1.29 | `lich_03`（绿色眼窝/法球/符文环） |
| Boss `boss` | `Models/boss/` | 5 | 2460 | 3.82 × 4.63 × 1.62 | `boss_03`（胸腔核心等，按阶段变色；眼睛由 C++ 独立发光球绘制） |

- 以上是 `warden_skinned` / `*_v2` 缺失时的旧静态回退；运行时默认使用新管线的蒙皮墓卫与 V2 敌人（带 manifest 元数据，自发光走 BasicLit）。
- 回退旧模型的色组顺序由 `tools/glb_to_model.py` 按颜色合并后生成，重新导出可能变化；渲染层按「高饱和 + 高亮度 + 低粗糙度」识别发光组，不硬编码 `*_XX.txt` 序号，发光组走 `FX_EYE` 自发光。
- 旧模型材质细节按色组自动归类：金属（粗甲/武器）、布料（袍/战裙）、骨（骸骨面）走 `BasicLit.hlsl` 的程序化材质分支。
- 无模型文件时，墓卫、巫妖和 Boss 会自动回退为盒/球拼装体，游戏不会因此崩溃。

重新生成旧回退资产（在仓库根目录执行；Blender 脚本示例使用 5.1 路径，需按本机安装位置调整）：

```bat
blender.exe --background --factory-startup --python tools/blender_assets.py -- ^
  --asset warden --out Models/src/blender --preview .screenshots
python tools/glb_to_model.py Models/src/blender/warden.glb Models/warden --height 0 --prefix warden
```

把 `warden` 换成 `lich` / `boss` 即可；`--asset all` 一次生成全部已注册资产。`build_C8.bat` 会把 `Models/{warden,lich,boss}` 复制到 `bin/Models/` 供运行时加载。
- 更早的旧版玩家骑士（"Knight" by Vaporworks，[Poly Pizza](https://poly.pizza/m/1TnT5Xc6vq)，CC-BY）已被 Blender 版本及后续新管线版本替换，原始 `.glb` 仍保存在 `Models/src/knight_vaporworks.glb` 作为参考。

修改 `External/` 下的代码会让后续升级和问题定位变得困难，非必要不要改动。
