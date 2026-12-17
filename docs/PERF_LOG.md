# 性能与画面记录（PERF_LOG）

> 依据视觉升级计划（已归档：[docs/archive/VISUAL_OVERHAUL_PLAN_2026-12-17.md](archive/VISUAL_OVERHAUL_PLAN_2026-12-17.md) §12.1）协议维护。每阶段追加记录，对比使用相同分辨率 / 画质 / 难度 / 场景条件。

## 测量口径与环境

- **机器**：NVIDIA GeForce RTX 4060 Laptop GPU + Intel Core i7-13620H（HP Gaming Laptop 16-r0xxx），Windows 11，Debug 构建（启用 D3D12 调试层），窗口客户区 1280×720（截图含窗口边框约 1296×759）。
- **难度**：Standard 下定点站立脚本难以活过 60 秒（Boss/精英时序），为保证能采集到日/昏/夜三组同条件画面，PERF_LOG 中窗口运行数据统一采用 **Relaxed** 预设 + 自动化脚本（随机/折线移动 + 冲刺 + F1 打开），并在每行记录实际种子与 daylight；无头回归（`tools\run_selftest.bat`）仍覆盖 3 难度 × 3 种子全矩阵。
- **GPU ms**：F1 `Render (F1)` 面板 `GPU frame`（D3D12 timestamp 平滑值）；**CPU 间隔**：窗口标题栏 `mspf`（CPU 帧间隔，与 GPU ms 不可混用）；VSync 保持开启（165 fps 上限，mspf≈6.06）。
- **统计口径**（S0 起）：`Draws` = 主通道 + 阴影通道的 `DrawIndexedInstanced` 调用次数（不含后处理与 ImGui）；`Visible` = 通过可见性/CPU 剔除并实际提交的 RenderItem 数；`Triangles` = Σ(`IndexCount / 3`)（实例化乘实例数，主通道与阴影通道分别计入）；F1 显示的是**上一帧**统计（`UpdateImgui` 在 `Draw()` 起始调用）。
- **截图**：均保存在 `.screenshots/`（被 `.gitignore` 忽略），不提交到版本库；旧版本截图来自临时 S0 工作副本（`git archive HEAD` + 仅 S0 统计补丁）测得的真实旧资产基线。

## 阶段性能记录表

| 阶段 | 日期 | 分辨率 | 画质 | VSync | 种子 | daylight | 敌情（骷髅/僵尸/墓卫/巫妖） | GPU ms（F1） | CPU 间隔 ms（标题栏） | 场景 draw | 可见项 | 三角面/帧 | 截图 | 结论/备注 |
|---|---|---|---:|---|---|---:|---|---:|---:|---:|---:|---:|---|---|
| S0 基线 | 2026-12-17 | 1280×720 | Medium | 开 | 03FBF938 | 1.00 | 2/0/0/0 | 1.141 | 6.06 | 502 | 502 | 1,782,484 | `s0_medium_t10.png` | 旧骷髅（60,339 面）+旧全量资产；与第二次采样 `s0_medium_t8.png`（seed FA634EDF，GPU 1.013 ms，Draws 511，Triangles 1,789,324）一致 |
| S0 基线 | 2026-12-17 | 1280×720 | Medium | 开 | F6BC7374 | 0.68 | 3/0/1/0 | 1.687 | 6.06 | 525 | 525 | 1,915,196 | `s0_medium_n_t54.png` | 黄昏（Day 55.0 s），玩家存活 |
| S0 基线 | 2026-12-17 | 1280×720 | Medium | 开 | F6BC7374 | 0.00 | 4/1/1/0 | 1.434 | 6.06 | 545 | 545 | 2,047,368 | `s0_medium_n_t63.png` | 夜晚（Day 64.0 s），玩家存活；夜战更多敌人/阴影使 GPU ms 波动 |
| S0 基线 | 2026-12-17 | 1280×720 | Low | 开 | 56323A4D | 0.00 | 3/0/1/0 | 0.774 | 6.06 | 263 | 263 | 955,103 | `s0_low_n_t63.png` | 夜晚；玩家在 60.0 s 阵亡瞬间采集（无 Bloom/阴影） |
| S0 基线 | 2026-12-17 | 1280×720 | High | 开 | B69E556A | 0.00 | 4/1/1/0 | 1.486 | 6.06 | 521 | 521 | 2,028,370 | `s0_high_n_t63.png` | 夜晚（Day 64.0 s），High 4K 阴影；玩家存活 |
| S1（S0.5+S1） | 2026-12-17 | 1280×720 | Medium | 开 | A38CBC4D | 1.00 | 2/0/0/0 | 0.730 | 6.06 | 511 | 511 | 206,440 | `s1_medium_t8.png` | 新骷髅（3,756 面）+贴图 7/7；三角面较 S0 降约 88%，GPU ms 降约 36% |
| S1（S0.5+S1） | 2026-12-17 | 1280×720 | Medium | 开 | A38CBC4D | 0.51 | 5/0/1/0 | 0.808 | 6.06 | 526 | 526 | 234,172 | `s1_medium_t55.png` | 黄昏；玩家在 55.9 s 阵亡（画面仍为 S1 完整黄昏场景）；贴图 7/7 |
| S2–S4 集成 | 2026-12-17 | 1280×720 | Medium | 开 | 6DB71584 | 1.00 | 2/0/0/0 | 0.894 | 6.06 | 283 | 283 | 179,894 | `s4_medium_t10.png` | 新骑士 25 骨/9 片段 + 全部 V2 资产 + 贴图 + CPU 剔除；Draws 较 S1 降约 45%（剔除生效） |
| S2–S4 集成 | 2026-12-17 | 1280×720 | Medium | 开 | 6DB71584 | 0.69 | 3/0/1/0 | 0.971 | 6.06 | 275 | 275 | 197,906 | `s4_medium_t54.png` | 黄昏；蒙皮墓卫在场；玩家存活（1/3 血） |
| S4 集成 | 2026-12-17 | 1280×720 | Medium | 开 | 7E421865 | 0.00 | 4/1/1/0 | 1.053 | 6.06 | 304 | 304 | 206,182 | `s4_medium_n_t63.png` | 夜晚（Day 61.1 s）；玩家在 61.1 s 阵亡瞬间采集（`ANIM Death (action)` 末帧保持）；相对 S0 夜（2.047M 三角面）降约 90% |
| S4 集成 | 2026-12-17 | 1280×720 | Low | 开 | BFFB2F57 | 0.00 | 4/1/1/0 | 0.880 | 6.06 | 121 | 121 | 101,136 | `s4_low_n_t63.png` | 夜晚（Day 64.0 s），玩家存活（3/3 血）；纯主通道、CPU 剔除后仅 121 draw |
| S4 集成 | 2026-12-17 | 1280×720 | High | 开 | C8B56BB5 | 0.00 | 5/1/1/0 | 1.355 | 6.06 | 345 | 345 | 237,520 | `s4_high_n_t63.png` | 夜晚（Day 64.0 s），玩家存活（1/3 血）；4K 阴影 + 5×5 PCF，GPU ms 与 S0 High（1.486 ms）持平略低 |

> 说明：
> 1. **S0.5 与 S1** 在上一次独立构建中验证：S0.5 把骷髅从 60,339 面降到 3,756 面（18 个实例 × 2 通道约 217 万面 → 约 13.5 万面，叠加常规场景后总三角面约 1.8M → 0.21M）；S1 叠加 7 张调制贴图、自发光、仪式柱点光与 F1 `Texture Detail`。
> 2. **S2 / S3 / S4** 的代码在 S1 验证后合并为一次集成构建（`build_C8.bat` 成功），并一起完成无头回归、回退测试与实机截图；功能上分别对应：S2 骑士 V2 + Dash/Block/Death 状态机；S3 逐演员骨骼 CB + 蒙皮墓卫；S4 局部光/PCF/表面族 17–18/地面/环境 FX/CPU 剔除/V2 敌人与道具/SSAO 评估。GPU 波动范围约 ±0.15 ms（同一画质连续采样）。
> 3. **CPU 间隔**：所有实机运行窗口标题栏均为 `165.000000 fps / mspf 6.060606`（Vsync 开启、Debug 构建），因此表中统一记 6.06 ms；它只代表展示帧间隔，不表示逻辑耗时。

## 回退测试记录（§12.3）

| 缺失/异常 | 期望行为 | 验证方式与结果 |
|---|---|---|
| `bin/Models/skull/`（新骷髅） | 回退旧 `skull.txt` 高模 | 改名 `bin/Models/skull` → 启动正常，F1 三角面回到约 1.9M（旧骷髅实例化仍在）；恢复后回到 3,756 面新骷髅 |
| `bin/Textures/`（S1 贴图） | 索引 0 → 纯色 + 程序化 | 改名 `bin/Textures` → 启动正常、无报错弹窗，F1 `Textures 0/7`，画面回退纯色 + 程序化细节 |
| manifest 可选列（元数据） | 旧启发式 / 默认材质 | 改名 `bin/Models/props/ritual_pylon_v2` → 回退旧 5 列 manifest 的 `ritual_pylon`，启动与渲染正常（无自发光/贴图元数据，走旧表面族回退） |
| `bin/Models/player_skinned_v2/` | 回退 `Models/player_skinned/`（6 片段旧 rig） | 改名后启动 → F1 `SKIN skinned clips=6`，Block/Dash/Death 因 `HasClip` 跳过、不崩溃 |
| `player_skinned` 也缺失 | 静态 `Models/player/` → 程序化幽灵 | 同时改名 `player_skinned_v2` 与 `player_skinned` → `SKIN static`；再改名 `Models/player` → `SKIN ghost`，均正常启动 |
| `bin/Models/warden_skinned/` | 静态 `Models/warden/` → 盒/球简模 | 改名后启动并跑 33 s 脚本（`WARDENS 1/3`，截图 `fb_s3_static_move_t33.png`，未崩溃）；再同时改名 `Models/warden` → 盒/球简模启动正常（`fb_s3_primitive_warden.png`）；均已还原 |
| 全部 `*_v2` 敌/道具目录 | 回退旧目录 | 批量改名后启动正常，旧资产渲染（绕序镜像问题仅存在于回退路径） |
| `Texture Detail` 关闭（F1） | 不采样调制贴图，其余行为不变 | F1 面板已加入 `Texture Detail` 复选框；关闭时 `UpdatePerObjectCB()` 写 `gMiscUint4.w=0`，`BasicLit.hlsl` 跳过三平面采样分支。测试脚本的鼠标键盘点击可操作菜单（见 `click_test.png`），但自动化滚轮/拖拽未能滚动 F1 渲染面板到该复选框，因此该项为**代码路径验证 + 面板项接入**，未取得交互式关闭 A/B 截图 |
| 新片段缺失（旧 rig） | 状态机按 `HasClip` 跳过 | 同 `player_skinned_v2` 缺失行（旧 6 片段 rig 启动并运行） |

> 回退测试仅临时改名 `bin/` 下副本并已全部还原；游戏代码层面无需改动，符合"缺失即回退"约定。

### 附加交互 / 画面证据（`.screenshots/`）

| 截图 | 内容 |
|---|---|
| `s2_block.png` | 按住 Q 的格挡姿态与护盾弧（Block 持续层，Draws 319 / 194,840 三角面） |
| `s2_dash.png` | 按 Shift 冲刺中：HUD `ANIM Dash (action) spd=24.0`，青色魂火余烬（Draws 409 / 265,222 三角面） |
| `s4_medium_n_t63.png` | 夜晚 + 玩家阵亡瞬间：HUD `ANIM Death (action)`，末帧保持；远处可见暖色灯笼地面光斑 |
| `s4_medium_t10.png` / `s4_check_t20.png` | 新骑士（clips=9）、V2 道具/贴图、F1 统计与 `Textures 7/7` |
| `s4_high_n_t63.png` / `s4_low_n_t63.png` | S4 High/Low 夜晚实机画面（画质档对比） |
| `fb_s05_oldskull.png` | 隐藏 `Models/skull` 回退旧骷髅：F1 三角面回到 1,891,882 |
| `fb_s1_notex.png` | 隐藏 `Textures`：F1 `Textures 0/7`，纯色 + 程序化回退正常 |
| `fb_s2_v1rig.png` / `fb_s2_static.png` / `fb_s2_ghost.png` | 骑士三级回退：`skinned clips=6` → `static` → `ghost` |
| `fb_s3_static_move_t33.png` / `fb_s3_primitive_warden.png` | 墓卫蒙皮缺失 → 静态模型；再缺失 → 盒/球简模（启动正常） |
| `fb_s4_legacy.png` | 隐藏全部 `*_v2` 敌/道具目录，旧资产回退启动正常 |
| `click_test.png` | F1 菜单自动点击验证（Paused 菜单 Invert Y 被勾选，证明输入注入可用） |

## 阶段备注

- **S0**：新增 `mStatDrawCalls / mStatVisibleItems / mStatTriangles` 只读统计与 F1 显示；不改变任何绘制状态、PSO 或 Shader。
- **S0.5**：`BuildSkullGeometry` 优先 `Models/skull/skull_00.txt`，回退 `Models/skull.txt`；两者都缺失时保留原有提示框行为。
- **S1**：bindless 索引 0 在 `BuildCbvSrvUavDescriptorHeap()` 中预留给"无贴图"；7 张贴图经 WIC 在 upload batch 内加载并在堆建立后注册 SRV（索引 ≥2）；manifest 元数据解析、三平面采样与自发光（`gMiscUint4.z/.w`、`gMiscFloat4.x`）、最近仪式柱点光、F1 `Texture Detail`。
- **S2**：`Models/player_skinned_v2/` 加载；Block 持续层（`IsBlocking()` 轮询 0.08 s 淡入淡出）、Dash 一次性动作（`DashStarted`）、Death 最高优先级末帧保持（`PlayerDied`）；优先级 Death > Hit > Attack > Dash > Cast；旧 6 片段 rig 自动跳过缺失片段。实机截图验证：`s2_block.png`（格挡持盾）、`s2_dash.png`（`ANIM Dash (action)` + 余烬）、`s4_medium_n_t63.png`（`ANIM Death (action)` 末帧）。
- **S3**：`RenderItem::MemHandleToBonesCB/UsesBones` 逐项绑定（`SharedGraphicsResource` 共享同一帧分配）；移除主通道/阴影通道一次性 `mPlayerBonesCB` 绑定；`Models/warden_skinned/` 加载与三级回退；7 片段状态机（0.10 s 交叉淡入、HitFlash 上升沿触发 Hit），`eyes/rune` 发光改用 `FxParams.x` 脉冲，蒙皮路径不再创建独立眼睛 FX。
- **S4**：最近 4 盏灯笼/仪式柱点光（夜间权重，总点光 ≤11 + 1 方向光）；5×5 高斯加权 PCF；表面族 17 锈铁 / 18 黑曜石；地面砖缝减弱与不规则扰动；灯笼/仪式柱地面光斑（`FX_GROUND_GLOW`）与魂灯余烬（复用拖尾池）；CPU 视锥剔除（主相机与阴影光源视锥各自判断，仅作用于带有效包围盒的不透明网格）；僵尸/巫妖/Boss 与全部道具 V2 接入；SSAO 评估见 `docs/SSAO_EVALUATION.md`（结论 no-go，零代码改动）。
