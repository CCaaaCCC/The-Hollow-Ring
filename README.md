# The Hollow Ring

一个基于 DirectX 12 的恐怖动作生存小游戏原型。玩家是一名持剑骑士，可以探索整座荒野墓园：左键 / `J` 挥剑近战，右键 / `K` 发射魂火弹；骷髅与僵尸都拥有生命值、可被击杀并计入分数。墓园中散落着 4–6 根仪式柱，靠近会触发守卫波次，用近战摧毁全部仪式柱即可通关。骷髅会环绕、蓄力并发射火球，随存活时间增至最多 6 个；死者会从土里爬起，化作 0–3 只追击的僵尸（Risen），被击杀后经过补员延迟重新爬出。玩家按 Shift 可以魂火冲刺，短暂无敌并拉开距离。启动菜单可选择 RELAXED / STANDARD / NIGHTMARE 三档难度并开始游戏，各档有独立的最佳分数与最佳通关时间。场景有 120 秒一轮的昼夜更替：白天骷髅攻击节奏变慢并变得半透明，僵尸也会减速；夜晚恢复凶性。玩家承受 3 次命中后结束本局，分数由存活时间、击杀和破柱奖励组成。

项目源自 Frank Luna《Introduction to 3D Game Programming with DirectX 12》风格的示例框架，`Common/` 是可复用的应用与渲染基础设施，`Demos/C8_LitShapes/` 是当前完整游戏。全部场景模型（骑士、僵尸、墓碑、十字架、枯树、陵墓、铁栅栏、方尖碑、石灯笼、仪式石柱、仪式柱）都由 `tools/blender_assets.py` 在 Blender 中程序化建模，仓库不依赖任何外部美术下载。

更具体的引擎约定和构建注意事项见 [CODEBUDDY.md](CODEBUDDY.md)。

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

> 所有 Shader、模型和 Agility SDK 路径都是相对路径。从其它工作目录启动会找不到 `Shaders\...`、`Models\skull.txt` 或 `D3D12\D3D12Core.dll`。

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
| 鼠标左键点击 / `A` `D` / `←` `→` | 启动菜单切换难度档位 |
| `WASD` / 方向键 | 相对镜头方向在地面移动 |
| 鼠标左键 / `J` | 近战挥剑（沿移动/冲刺朝向的 110° 扇形，冷却 0.45 秒） |
| 鼠标右键 / `K` | 发射魂火弹（沿镜头前向，冷却 0.8 秒，最多 4 发） |
| `Shift` | 冲刺闪避（0.22 秒、约 5.3 米、附带 0.25 秒无敌帧，冷却 1.6 秒） |
| 鼠标移动 | 环绕第三人称镜头；Playing 时自动捕获并隐藏光标 |
| `Esc` / `P` | 暂停 / 恢复 |
| `R` | Paused / GameOver / Victory 时立即重开 |
| `M` | Paused / GameOver / Victory 时返回启动菜单，可重新选择难度 |
| `F1` | 显示 / 隐藏调试面板 |
| 窗口关闭 / Alt+F4 | 退出 |

补充说明：

- 失去窗口焦点或最小化会自动暂停，重新回到窗口后需要手动恢复。
- 开始 / 暂停 / 结算三个界面都提供 QUIT 按钮，可以直接退出游戏。
- Paused / GameOver 界面的 CHANGE FATE（`M`）会回到启动菜单重新选难度；暂停时返回会把当前分数计入该难度最佳成绩（与 `R` 重开一致）。
- Esc 的 `WM_KEYUP` 被游戏消费，因此不会触发基类示例程序的“按 Esc 退出”行为。
- `Space`、`R`、`P` 使用 `GetAsyncKeyState` 做边沿检测，而不是依赖 `WM_KEYDOWN`，所以在中文输入法处于活动状态时也能稳定工作。
- 游戏窗口没有文本输入功能，窗口初始化时会解除 IME 关联。

---

## 规则与节奏

| 项目 | 数值 |
|---|---:|
| 最大生命 | 3 |
| 受击伤害 | 1 |
| 受击无敌时间 | 1.05 秒 |
| 开局安全时间 | 2 秒 |
| 世界活动半径 | 65 米（墓园道具均可达并有碰撞） |
| 玩家移动速度 | 8 米/秒 |
| 冲刺持续 / 速度 / 冷却 | 0.22 秒 / 24 米每秒 / 1.6 秒 |
| 冲刺无敌帧 | 0.25 秒 |
| 近战范围 / 扇形 / 冷却 | 2.35 米 / ±55° / 0.45 秒 |
| 魂火弹速度 / 寿命 / 半径 / 冷却 | 20 米每秒 / 1.6 秒 / 0.30 米 / 0.8 秒 |
| 分数 | `floor(存活秒数 × 10)` + 击杀与破柱奖励 |
| 击杀奖励 | 僵尸 +50，骷髅 +30，仪式柱 +500，通关 +1000 |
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
- 最佳成绩按档位分别保存；`best_score.txt` 现为 6 个整数 `分数0 时间0 分数1 时间1 分数2 时间2`（时间=最佳通关秒数×10 取整，0=未通关）。旧版 3 值文件按分数迁移、时间置 0；更旧的单值文件作为 STANDARD 记录读入。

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

生命、无敌、移动速度、火球半径/寿命、冲刺、近战、魂火弹与仪式柱常量在 `Demos/C8_LitShapes/SurvivalGame.h` 中，难度阶段数值在 `SurvivalGame::DifficultyAt()`；编队半径、攻击距离带（8–15 米）、方位夹角约束（60–150°）、瞄准散布（±3°）等细节数值内联在 `SurvivalGame.cpp` 的 `UpdateEnemies()` / `UpdateAttacks()` / `TryStartAttack()` / `IsAttackAngleValid()` 中，僵尸追踪与接触判定在 `UpdateZombies()`，近战与魂火弹判定在 `TryMelee()` / `UpdateBolts()`，仪式柱在 `UpdatePylons()`。

---

## 战斗与仪式柱

### 近战挥剑（左键 / `J`）

- 判定为玩家朝向 ±55°、半径 2.35 米的扇形；朝向取移动/冲刺方向，静止时保持最后一次朝向。
- 伤害 1 点，冷却 0.45 秒；命中僵尸与骷髅会附加 4.5 米/秒的击退冲量。
- 命中仪式柱同样造成 1 点伤害；仪式柱**只能被近战摧毁**，魂火弹命中柱体只产生爆点。
- 演出：骑士 0.22 秒程序化挥砍（急转 + 前倾）、身前青色 `FX_SLASH` 弧光、挥空 whoosh、命中火花/闷响/轻微震屏。

### 魂火弹（右键 / `K`）

- 沿镜头前向发射，速度 20 米/秒、寿命 1.6 秒、判定半径 0.30 米，冷却 0.8 秒，固定池最多 4 发同屏。
- 可击杀骷髅与僵尸；撞到墓碑、陵墓、石柱、铁栅栏或仪式柱即爆，爆点纯视觉、无范围伤害。
- 墓碑/陵墓因此成为天然掩体：敌人的火球同样会被这些碰撞体拦截。

### 敌人生命、击杀与补员

| 敌人 | HP | 死亡表现 | 分数 |
|---|---:|---|---:|
| 僵尸 | 2（全难度） | 槽位播放 1 秒下沉动画（爬出动画逆放）+ 眼睛熄灭 + 爆点 | +50 |
| 骷髅 | 1；STANDARD 75 秒后（第 4 档）变 2 | 骨骼爆点 + 实例移除 | +30 |
| 仪式柱 | 5 / 6 / 7（随难度） | 柱体隐藏、留下焦痕、大爆点 + 震屏 | +500 |

- 受击反馈：僵尸眼睛骤亮 0.15 秒；骷髅实例用 alpha 抖动到 0.6 表示受击。
- 任一敌人被击杀后进入补员延迟（STANDARD 4 秒、RELAXED ×1.30、NIGHTMARE ×0.80）：期间不补员，给玩家喘息；计时结束按当前档位目标数量找空槽位重激活，僵尸从地里爬出、骷髅淡入，生成点会避开碰撞体。
- 多次击杀会把补员计时重置到当前档位延迟（取剩余时间与新延迟的较大值）。

### 仪式柱与通关

- 每局按难度生成 4–6 根仪式柱，固定种子落位在半径 32–58 米、彼此间距 ≥20 米、距任何碰撞体 ≥ 4 米的位置；同一难度每局布局相同，便于练习与速通。
- 柱顶青色水晶发光，脚下有警戒圈兼 HP 圈（进度=剩余 HP 比例）。
- 玩家进入存活柱子 11 米内会触发一次守卫波次：柱子周围 6–9 米立即重激活至多 1–3 只僵尸 + 1 个骷髅空槽（无视补员延迟；没有空槽位时跳过对应兵种）。
- 摧毁全部仪式柱即通关：`RunState::Victory`，额外 +1000 分，并记录该难度最佳通关时间（取多次通关的最小值）。
- 每摧毁一根柱子，雾色与清屏色向“黎明感”微调一档（纯氛围，不影响数值）。

### HUD 与小地图

- Playing HUD 显示生命、时间、分数、最佳分数、`PYLONS k/n`、`KILLS`、骷髅/僵尸槽位，以及冲刺/挥剑/魂火弹冷却条。
- 右上角小地图（半径约 62 px）显示世界边界、22 米仪式环、玩家白点、仪式柱菱形（存活青 / 已毁灰 / 守卫触发红闪）、骷髅红点与僵尸橙点；使用绝对世界坐标，不随镜头旋转。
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
│     ├─ LitShapesApp.h/.cpp    游戏整合：相机、输入、场景、战斗/仪式柱渲染池、HUD、小地图、昼夜光照
│     ├─ SurvivalGame.h/.cpp    纯 CPU 游戏模拟，不依赖 D3D12（战斗、碰撞、仪式柱、昼夜与白天削弱）
│     ├─ ProceduralAudio.h/.cpp XAudio2 程序化音效
│     ├─ FrameResource.h/.cpp   每帧命令分配器、上传缓冲和 fence
│     ├─ LitShapes.sln
│     └─ packages/              Microsoft.Direct3D.D3D12 NuGet 包
├─ External/                    DirectXTK12、Dear ImGui、DXC（不要修改）
├─ Models/
│  ├─ skull.txt                 骷髅模型（书例资源）
│  ├─ player/                   玩家骑士静态回退模型（Blender 生成，7 个色组 + manifest.txt）
│  ├─ player_skinned/           玩家骑士骨骼蒙皮模型 + player_rig.txt（6 个动画片段）
│  ├─ zombie/                   僵尸（Blender 生成，4 个色组 + manifest.txt）
│  ├─ props/                    墓园道具（每类一个目录：headstone_a、tree、crypt…）
│  └─ src/                      外部与 Blender 原始文件（.glb 存档）
├─ Shaders/                     C++/HLSL 共享结构、光照和游戏效果
├─ tools/
│  ├─ blender_assets.py         Blender 程序化建模 + 预览渲染脚本
│  └─ glb_to_model.py           GLB → 项目文本模型的转换脚本
├─ bin/                         运行时目录：exe、Shader、模型、Agility SDK DLL
├─ build_C8.bat
├─ fix_toolset.ps1
└─ CODEBUDDY.md
```

### 运行时目录

`build_C8.bat` 会把以下资源放入 `bin\`：

- 全部 `Shaders/*.hlsl` 与 `*.h` → `bin\Shaders\`
- `Models/skull.txt` → `bin\Models\`
- `Models/player/*.txt`（骑士模型分组与 `manifest.txt`）→ `bin\Models\player\`
- `Models/player_skinned/*.txt`（蒙皮骑士 + `player_rig.txt`）→ `bin\Models\player_skinned\`
- `Models/zombie/*.txt` → `bin\Models\zombie\`
- `Models/props/**`（每种道具一个子目录）→ `bin\Models\props\`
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
- `Shaders/BasicLit.hlsl`：受光照的场景物体、程序化地面砖缝/泥土、逐实例透明度（白天骷髅淡出）和距离雾。
- `Shaders/GameFX.hlsl`：无光照效果，包括火球核心、光晕、拖尾、蓄力、预警光圈、眼睛、幽魂轮廓、挥剑弧光（`FX_SLASH`）和程序化天穹（`FX_SKY`）。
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

渲染与操作系统事件只读取 `SurvivalGame` 的公开状态，并通过事件与音效同步：

```text
ChargeStarted / FireballFired / PlayerHit / PlayerDied / ChargeCancelled /
DashStarted / ZombieSpawned / FireballBurst /
MeleeSwung / MeleeHit / BoltFired / BoltBurst / ZombieKilled / EnemyKilled /
PylonDamaged / PylonDestroyed / GuardTriggered / VictoryReached
```

`FireballBurst` / `BoltBurst` / `MeleeHit` / 击杀与仪式柱事件携带世界坐标，供渲染层生成火花、震屏、小地图红闪与音效。`MaxEvents` 为 48。

### 每帧顺序

`LitShapesApp::Update()` 的主流程：

1. 轮询 Space/R/P 热键与 Shift 冲刺（`GetAsyncKeyState` 边沿检测）
2. 读取 WASD，Play 状态下更新 `SurvivalGame`
3. 处理游戏事件（音效、受击闪光、震屏、爆点粒子、破柱计数、小地图红闪、最佳成绩）
4. 同步玩家、骷髅实例、僵尸、火球、魂火弹、仪式柱、挥剑弧光、拖尾、蓄力球和预警光圈
5. 更新跟随相机（含震屏与冲刺 FOV 冲击）
6. 轮换 `FrameResource` 并等待对应 fence
7. 上传 per-object CB、实例数据、材质和 `PerPassCB`

`Draw()` 的绘制顺序：

```text
天空 → Opaque → 骷髅实例 → FxOpaque → FxAdditive → ImGui
```

天空单独占一个 `RenderLayer::Sky` 层并最先绘制，因此半透明骷髅可以正确叠加在天空之上。

### 渲染资源池

游戏在初始化时一次性创建所有 `RenderItem`，运行中只更新可见性和世界矩阵：

- 玩家骑士的 7 个颜色分组（优先加载 `Models/player_skinned/manifest.txt`，失败时回退到 `Models/player/manifest.txt`）
- 跟随玩家的幽火核心与光晕
- 3 个僵尸演员（每个含模型色组部件 + 2 个 FX 眼睛；模型缺失时回退为盒/球简模）
- 6 个敌人蓄力球
- 6 个地面预警光圈
- 12 个火球核心与 12 个光晕
- 4 个魂火弹核心与 4 个光晕
- 1 个挥剑弧光 quad（`FX_SLASH`，与 0.4 秒挥剑动画同步）
- 6 个仪式柱演员：每根含模型色组部件（缺失时回退为石座 + 石柱 + 水晶）、青色水晶发光球、警戒/HP 圈和摧毁后的焦痕
- 96 个加法混合拖尾（火球橙 / 冲刺与魂火弹青色魂火共用池）
- 天空穹顶、仪式场地、16 根 Blender 仪式石柱、墓园道具（圆顶/哥特墓碑、凯尔特十字、枯树、陵墓、铁栅栏、方尖碑、石灯笼、坟丘、远山）和装饰骷髅

Blender 道具通过 `AddModelInstance(type, world)` 落位：同一落点的每个颜色分组各创建一个 `RenderItem` 并共享世界矩阵；模型缺失时墓碑与枯树回退到旧的程序化拼装，其余道具直接跳过，不会崩溃。僵尸演员由 `UpdateZombieVisuals()` 驱动（从地里爬出、行走起伏、朝向平滑、受击眼睛骤亮、死亡下沉与熄灭）。仪式柱不走 `AddModelInstance`，而由 `BuildPylons()` 建立独立演员，便于逐根切换存活/摧毁状态；`UpdatePylonVisuals()` 每帧更新水晶亮度、HP 圈进度和焦痕可见性。`UpdateBoltVisuals()` / `UpdateSlashVisual()` 分别驱动魂火弹核心光晕和地面斩击弧光。

动态骷髅与装饰骷髅共用 `mSkullInstances` 和一次 `DrawIndexedInstanced` 调用。每只骷髅的材质通过 `InstanceData::MaterialIndex` 选择：

- 普通状态：`enemyBone`
- 蓄力状态：`enemyCharge`

`InstanceData::Alpha` 控制逐实例不透明度，白天骷髅按 `GetDaylightFactor()` 淡到 0.35。

`mSkullInstances` 当前容量为 32，足够 6 个动态敌人加 12 个装饰骷髅。

### 根签名与共享结构

根签名保持 4 个根参数：

| 参数 | 绑定 |
|---|---|
| `GFX_ROOT_ARG_OBJECT_CBV` | CBV `b0`，`PerObjectCB` |
| `GFX_ROOT_ARG_PASS_CBV` | CBV `b1`，`PerPassCB` |
| `GFX_ROOT_ARG_MATERIAL_SRV` | SRV `t0`，`MaterialData` 结构化缓冲 |
| `GFX_ROOT_ARG_INSTANCEDATA_SRV` | SRV `t1`，`InstanceData` 结构化缓冲 |

映射枚举位于 `Demos/C8_LitShapes/FrameResource.h`，必须和 `LitShapesApp::BuildRootSignature()` 的参数顺序保持一致。

`Shaders/SharedTypes.h` 同时被 C++ 与 HLSL 包含。修改任何结构字段顺序或对齐方式都可能同时破坏 CPU 与 GPU 两端，尤其是：

- `PerObjectCB`
- `PerPassCB`
- `MaterialData`
- `InstanceData`

游戏效果不会新增 cbuffer 字段。`GameFX.hlsl` 通过现有的：

```hlsl
gMiscUint4.x      // 效果类型
gMiscFloat4.x    // 强度
gMiscFloat4.y    // 随机种子/相位
gMiscFloat4.z    // 蓄力进度
```

传递每对象效果参数。地面砖缝通过 `gMiscUint4.x == 10` 在 `BasicLit.hlsl` 中识别，墓园泥土用 `gMiscUint4.x == 11`。天空复用同一机制：`gMiscUint4.x == 7` 时，`gMiscFloat4.xyz` 是太阳方向、`gMiscFloat4.w` 是 daylight，因此 `PerPassCB` 的字段完全不需要新增。

### Shader 编译与资源暂存

HLSL 不在构建期编译，而是在启动时用 DXC 从 `bin\Shaders\` 读取并编译。

- `build_C8.bat` 会复制所有 HLSL。
- 直接在 Visual Studio 构建时，只有 `CopyFileToFolders` 中列出的文件会被复制。
- 当前已列出的 Shader：
  - `SharedTypes.h`
  - `Common.hlsl`
  - `LightingUtil.hlsl`
  - `BasicColor.hlsl`
  - `BasicLit.hlsl`
  - `GameFX.hlsl`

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
- 最多 2 个并发充能 voice 和 8 个一次性效果 voice
- 根据敌人相对相机右侧的方向做左右声像
- 初始化失败或无音频设备时自动静音，游戏继续运行

没有 WAV/MP3 资产需要复制。

---

## 调参与扩展建议

### 调整游戏手感

优先修改：

- `SurvivalGame.h`：生命、无敌、移动速度、火球半径/寿命、世界半径、近战/魂火弹/仪式柱常量、冲刺与僵尸常量、`DayCycleLength`
- `SurvivalGame::DifficultyAt()`：难度阶段、骷髅/僵尸数量、火球速度、瞄准提前量、冷却、同时蓄力数，以及三档预设的时间轴与倍率（`SetDifficultyPreset()`）
- `LitShapesApp::UpdateImgui()` 的 Ready 分支：启动菜单文案、难度说明与最佳成绩显示
- `SurvivalGame::GetDaylightFactor()`：昼夜时段划分；白天倍率在 `EffectiveWindupTime()`、`FireEnemyProjectile()` 与 `UpdateZombies()` 中
- `SurvivalGame::UpdateEnemies()`：编队半径、转向速度、蓄力期移动倍率
- `SurvivalGame::UpdateZombies()`：追踪摆动幅度、接触判定与击退
- `SurvivalGame::TryMelee()`：近战范围、扇形角度、伤害、冷却与击退
- `SurvivalGame::TryFireBolt()` / `UpdateBolts()`：魂火弹速度、寿命、冷却、伤害与碰撞
- `SurvivalGame::UpdatePylons()` / `LitShapesApp::GeneratePylonSpots()`：仪式柱数量、HP、守卫波次、落位与通关判定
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

当前游戏没有使用任何纹理。现有 `TextureLib`/`MaterialLib` 依赖仓库中不存在的 `Textures/...` 资产，且 `Texture::BindlessIndex` 尚未接线，不能直接调用。

如果要正式引入纹理，需要至少完成：

1. 添加纹理文件并复制到 `bin\`
2. 初始化 `SamplerHeap` 并在 `Draw()` 中绑定采样器堆
3. 给纹理分配 `CbvSrvUavHeap` bindless index
4. 写入 `MaterialData::DiffuseMapIndex`
5. 在 Shader 中使用 `ResourceDescriptorHeap[index]`

`.m3d` 模型可以走 `LoadM3d`/`SkinnedData`，但目前 `bin\Models` 只暂存 `skull.txt`、`player/`、`player_skinned/`、`zombie/` 与 `props/`。

### 用 Blender 制作 / 替换模型

`tools/blender_assets.py` 用 Blender 无头模式程序化生成全部道具、骑士与僵尸：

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

- 道具目录名需要与 `LitShapesApp.cpp` 中的 `propNames` 列表一致；新增道具还需在 `BuildGraveyard()` 里安排落位。
- 每个资产按材质拆成多个 `*_XX.txt`，`manifest.txt` 第一行是注释，之后每行 `文件名 R G B roughness`。

### 玩家骑士骨骼动画

玩家骑士使用 GPU 骨骼蒙皮：`Models/player_skinned/` 由 `tools/blender_assets.py` 的骨架/动画导出，经 `tools/glb_to_model.py` 转换为项目文本格式。

- `manifest.txt` 与 `player_XX.txt`：每个材质色组一个蒙皮网格，顶点额外带 3 个权重和 4 个骨骼索引（`SkinCount: 4`）。
- `player_rig.txt`：骨骼父级、逆绑定矩阵与 6 个动画片段（Idle / Walk / Run / Attack / Cast / Hit）的关键帧。
- 运行时 `d3dUtil::BuildSkinnedTxtModelGeometrySet()` 加载几何与骨架；`SkinnedData` 负责片段插值和多片段混合；`UpdateSkinnedPlayerVisuals()` 按移动速度混合 Idle/Walk/Run，并由 `MeleeSwung` / `BoltFired` / `PlayerHit` 事件触发 Attack/Cast/Hit 一次性动作。
- 渲染走 `RenderLayer::Skinned` + `skinned` PSO；`BasicLit.hlsl` 的 `SKINNED` 分支在 VS 中做蒙皮，骨骼矩阵从根签名 b2（`SkinnedCB`）读取。
- 重新生成：

```bat
"C:\Program Files\Blender Foundation\Blender 5.1\blender.exe" --background --factory-startup ^
  --python tools/blender_assets.py -- --asset knight --out Models/src/blender --preview .screenshots
python tools/glb_to_model.py Models/src/blender/knight.glb Models/player_skinned --height 1.8 --prefix player
```

- 回退顺序：`player_skinned` 加载成功 → 蒙皮动画；失败 → `Models/player/` 旧静态骑士 + `UpdateKnightVisuals()`；再失败 → 程序化幽灵。
- 当前动画为原地动画，位移/转向/碰撞仍由 `SurvivalGame` 负责；攻击判定保持即时结算，不等待动画命中帧。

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
| 启动弹出 `Models/skull.txt not found.` | 工作目录错误。必须从 `bin\` 启动。 |
| 找不到 `d3d12SDKLayers.dll` / `D3D12Core.dll` | 运行 `build_C8.bat` 复制 Agility SDK DLL，或手动放入 `bin\D3D12\`。 |
| MSBuild 报工具集不存在 | 工具集与 VS 版本不匹配。运行 `fix_toolset.ps1 -Toolset v143`，或安装对应工具集。 |
| 提示没有 D3D_FEATURE_LEVEL_12_2 GPU | 项目不启用 WARP 回退。换支持 12.2 的显卡或驱动。 |
| 按键无响应 | 先确认窗口有焦点。游戏失焦会自动暂停，回到窗口后按 `Esc`/`P`/`Space` 恢复。 |
| 没有声音 | 音频设备不可用或 XAudio2 初始化失败时会静音；`F1` 面板的 `AUDIO` 显示 `off`。 |
| 鼠标突然出现/消失 | Playing 会捕获并隐藏鼠标；暂停或结算会释放。切出窗口会触发暂停。 |
| 每次退出后最佳成绩还在 | 这是设计行为，按难度保存在 `bin\best_score.txt`。删除该文件即可重置三档记录。 |

---

## 已知限制

- 墓园开放为 65 米半径；墓碑、陵墓、树木、栅栏、石柱与存活仪式柱都有圆形碰撞体，但敌人使用推出式滑移而非寻路，可能贴着大型道具边缘移动。
- 镜头不与墓园道具做碰撞，靠近大型墓碑/陵墓时可能短暂穿入模型。
- 玩家没有跳跃、格挡或火球弹反；近战挥剑与魂火弹是全部攻击手段。
- 仪式柱守卫波次按固定槽位生成；槽位已满时会跳过对应兵种，不会为守卫额外扩容。
- 玩家骑士已使用骨骼蒙皮动画（Idle / Walk / Run / Attack / Cast / Hit）；僵尸与全部道具仍为静态网格，动画感来自程序化起伏、僵尸爬出/下沉等。
- 结算后火球、僵尸和粒子会随游戏逻辑一起冻结。
- 没有 HDR、Bloom、阴影贴图、SSAO 或体积雾；氛围由距离雾、加法混合、动态点光和程序化天穹构成。
- 没有纹理资产，模型颜色来自 GLB 的材质基色分组。
- 没有 Gamepad 支持。
- 最佳分数与最佳通关时间只保存在本地运行目录，没有网络排行榜。
- `build_C8.bat` 只构建 Debug；Release 需要在 Visual Studio 或 MSBuild 中手动构建。
- 仓库没有自动化测试、Lint 或 CI。验证以 Debug 构建、D3D12 调试层和实际试玩为主。

---

## 第三方与外部依赖

- **DirectXTK12**：`External/DirectXTK12`，用于 `GraphicsMemory`、`ResourceUploadBatch` 等工具
- **Dear ImGui**：`External/imgui`，HUD/菜单
- **DXC**：`External/dxc`，运行时 Shader 编译
- **Microsoft.Direct3D.D3D12 1.610.4**：通过 `Demos/C8_LitShapes/packages` 引入的 Agility SDK
- **XAudio2**：Windows SDK 系统库

### 美术资源

- 玩家骑士、僵尸（Risen）、仪式柱（ritual_pylon）与全部墓园道具（墓碑、十字架、枯树、陵墓、铁栅栏、方尖碑、石灯笼、仪式石柱）均由本仓库的 `tools/blender_assets.py` 程序化生成，无第三方授权负担。GLB 原件存档于 `Models/src/blender/`，可随时重新生成并转换。
- 骷髅敌人沿用书籍示例资源 `Models/skull.txt`。
- 旧版玩家骑士（"Knight" by Vaporworks，[Poly Pizza](https://poly.pizza/m/1TnT5Xc6vq)，CC-BY）已被 Blender 版本替换，原始 `.glb` 仍保存在 `Models/src/knight_vaporworks.glb` 作为参考。

修改 `External/` 下的代码会让后续升级和问题定位变得困难，非必要不要改动。
