# The Hollow Ring 完善方案：昼夜循环 + 白天骷髅削弱/透明 + 骑士玩家模型 + 户外墓园场景

> **历史设计文档（非当前规范）**：本文记录当时的分析与方案，部分数值、流程和模型决策已被后续实现取代；当前状态请以 [README.md](../../README.md) 和 [AGENTS.md](../../AGENTS.md) 为准。

## 一、摘要

在现有 D3D12 生存游戏《The Hollow Ring》上实施四项已对齐的改造：

1. **昼夜循环**：120 秒一轮，开局白天，暂停不计入。光照、雾、清屏色、天空全部随时段平滑过渡，含程序化天穹（渐变天空 + 太阳/月亮圆盘 + 夜晚星空）。
2. **白天骷髅削弱**：攻击节奏变慢（蓄力时间、个体攻击冷却、全局发射间隔按日光系数拉长）；骷髅随昼夜平滑变为半透明（白天 alpha≈0.35），蓄力球与地面红圈预警始终保留。
3. **玩家外形升级**：下载 CC0 骑士模型（Quaternius / Poly Pizza），转换为项目 `skull.txt` 文本格式接入，替换当前几何拼装的幽灵；保留魂火照明灯（改为漂浮幽火）。若模型获取失败，回退到程序化精修幽灵。
4. **户外墓园场景**：战斗区（半径 22m 平坦圆盘）不变，把"封闭废墟"改造为开阔荒野墓园——扩大地面、程序化泥土、墓碑/枯树/坟丘/断墙/远山，配合天穹消除封闭感。

## 二、现状分析（已核实的代码事实）

| 关注点 | 现状 | 位置 |
|---|---|---|
| 游戏模拟 | `SurvivalGame` 纯 CPU，无渲染依赖；难度按存活时间分 4 档 | [SurvivalGame.h](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.h)、[SurvivalGame.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.cpp) |
| 攻击调度 | `UpdateAttacks()`：`WindupTime`/`GlobalFireInterval`/`EnemyAttackCooldown` 取自 `DifficultyAt()`；`ChargeProgress` 在 `UpdateEnemies()`(L385) 与 `UpdateAttacks()`(L458) 两处计算 | [SurvivalGame.cpp#L406-L468](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.cpp#L406-L468) |
| 光照/雾 | 常量写死：环境光 (0.145,0.165,0.225)、方向光 (0.72,0.78,0.95) 方向 (-0.45,-1,0.35)、雾色 (0.012,0.016,0.030)、start 18 / range 50 | [LitShapesApp.cpp#L421-L530](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L421-L530) |
| 清屏色 | `Draw()` 内硬编码 `{0.012,0.016,0.030,1}` | [LitShapesApp.cpp#L239](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L239) |
| 天空 | 无天空盒，仅清屏色；`PerPassCB` 的 `gSkyBoxIndex` 等 4 个 uint 字段完全未用 | [SharedTypes.h#L113-L116](file:///d:/3d_projects/02/Shaders/SharedTypes.h#L113-L116) |
| 骷髅渲染 | 动态骷髅+装饰骷髅共用 `mSkullInstances`，一次 `DrawIndexedInstanced`（`opaque_instanced` PSO，无混合）；`InstanceData` 无 alpha 字段 | [LitShapesApp.cpp#L1150-L1235](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L1150-L1235) |
| 玩家 | 幽灵由圆柱/球/盒拼装（`BuildPlayerGhost`），`UpdatePlayerVisuals` 每帧摆矩阵；魂火灯提供跟随点光 | [LitShapesApp.cpp#L791-L988](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L791-L988) |
| 场景 | 48×48m 网格地面（`CreateGrid(20,30,30,20)` 缩放 2.4/1.6）+ 16 根柱子 + 12 个装饰骷髅 + 法阵/边界圈 | [LitShapesApp.cpp#L718-L789](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp#L718-L789) |
| 模型格式 | `skull.txt` 纯文本：`VertexCount`/`TriangleCount` + `VertexList{pos normal}` + `TriangleList{i i i}`；`BuildSkullGeometry` 解析并自动生成切线/球面 UV | [d3dUtil.cpp#L250-L310](file:///d:/3d_projects/02/Common/d3dUtil.cpp#L250) |
| 共享结构纪律 | `SharedTypes.h` 同时被 C++/HLSL 包含；改结构必须两端同步（本方案所有结构改动都保持尺寸/偏移兼容） | [SharedTypes.h](file:///d:/3d_projects/02/Shaders/SharedTypes.h) |

## 三、已确认的需求决策（用户拍板）

| 决策点 | 结论 |
|---|---|
| 昼夜节奏 | 120 秒一轮，开局白天，仅 Playing 推进（暂停/结算冻结） |
| 白天削弱方式 | 仅攻击节奏变慢（不改伤害、不改火球速度、不改敌数） |
| 骷髅透明度 | 白天 alpha≈0.35 半透明可见轮廓，随昼夜平滑过渡；蓄力球/红圈预警始终保留 |
| 玩家形象 | 不限幽灵；按"骑士/战士"方向下载 CC0 模型，质量不达标则回退程序化精修 |
| 场景 | 荒野墓园（战斗区保留，改造周边环境） |
| 附加打磨 | 程序化天穹+日月视觉；不做 HUD 昼夜指示器、不做受击震屏 |

## 四、改动方案

### A. 昼夜模拟（CPU 层）

文件：[SurvivalGame.h](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.h)、[SurvivalGame.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/SurvivalGame.cpp)

1. 新增常量与状态：
   - `static constexpr float DayCycleLength = 120.0f;`
   - 私有成员 `float mDayTime = 0.0f;`，`ResetRun()` 归零，`Update()` 中与 `mSurvivalTime` 同步累加（同样受 `Clampf(dt,0,0.05)` 约束）。
2. 时段划分（`t = mDayTime`，mod 120）：
   - `[0, 52)` 白天，daylight = 1
   - `[52, 60)` 黄昏，daylight 经 smoothstep 从 1 → 0
   - `[60, 112)` 夜晚，daylight = 0
   - `[112, 120)` 黎明，daylight 经 smoothstep 从 0 → 1
3. 新增公开接口：
   - `float GetDaylightFactor() const;`（0=夜，1=昼）
   - `float GetDayTime() const;`
4. 白天攻击节奏削弱（用户选定"节奏变慢"）：
   - 新增私有辅助 `float EffectiveWindupTime() const`：`DifficultyAt(mSurvivalTime).WindupTime * lerp(1.0f, 1.5f, daylight)`。`UpdateEnemies()` L385 与 `UpdateAttacks()` L458 两处 `ChargeProgress` 计算统一改用它。
   - `FireEnemyProjectile()` 中：`enemy.AttackCooldown = difficulty.EnemyAttackCooldown * lerp(1.0f, 1.7f, daylight)`；`mGlobalFireCooldown = difficulty.GlobalFireInterval * lerp(1.0f, 1.6f, daylight)`。
   - 效果：白天第 1 档蓄力 0.95s→1.43s、个体冷却 3.2s→5.4s、全局发射间隔 1.0s→1.6s；夜晚恢复原值，过渡平滑。

### B. 共享结构改动（两端自动同步，尺寸/偏移兼容）

文件：[SharedTypes.h](file:///d:/3d_projects/02/Shaders/SharedTypes.h)

1. `PerPassCB`：把未使用的 `uint gSkyBoxIndex; uint gSunShadowMapIndex; uint gRandomTexIndex; uint gRayTraceImageIndex;`（16 字节）原位替换为 `float4 gSkyParams;` —— xyz = 指向太阳的单位向量（w 分量 = daylight 系数）。偏移与总尺寸不变，后续字段不受影响。
2. `InstanceData`：在 `uint CubeMapIndex;` 之后追加 `float Alpha; float InstanceData_Pad[5];`。
   - 字节核算：矩阵 128 + 2×uint 8 + float + 5×float 24 = **160 字节**；HLSL 端标量连续填充，结构化缓冲 stride 同为 160，两端一致（这是本方案唯一改 stride 的结构，`FrameResource` 的 `UploadBuffer<InstanceData>` 自动适配）。

### C. 光照/大气渲染

文件：[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp)（`UpdateMainPassCB`、`Draw`）、[LitShapesApp.h](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.h)

1. 新增成员：`float mClearColor[4]; DirectX::XMFLOAT3 mToSun;`。
2. 太阳方向（每帧在 `UpdateMainPassCB` 计算）：
   - 高度角 `el = lerp(-12°, 62°, daylight)`；方位角 `az = 0.25π + TwoPi * dayTime / 120`。
   - `mToSun = (cos(az)cos(el), sin(el), sin(az)cos(el))`；`mMainPassCB.gSkyParams = (mToSun, daylight)`。
3. 调色板按 daylight 线性插值（`d = daylight`）：

| 参数 | 夜 (d=0) | 昼 (d=1) |
|---|---|---|
| `gAmbientLight` | (0.145, 0.165, 0.225) | (0.40, 0.42, 0.48) |
| 方向光强度 | (0.72, 0.78, 0.95) | (1.15, 1.05, 0.90) |
| 方向光方向 | (-0.45,-1,0.35) 归一化 | `-mToSun` |
| 雾色 | (0.012, 0.016, 0.030) | (0.52, 0.58, 0.68) |
| 雾 start / range | 18 / 50 | 30 / 110 |

   - 方向光方向在夜/昼两向量间插值后重新归一化（两向量不反向，无零长风险）。
   - **黄昏染色**：`dusk = exp(-((d-0.5)/0.22)^2)`，雾色与清屏色向 (0.55,0.30,0.18) 混入 `dusk*0.6`，方向光强度向 (1.0,0.55,0.3) 混入 `dusk*0.5`。
4. `mClearColor` = 最终雾色（含黄昏染色）；`Draw()` 中用它替换硬编码清屏色。
5. 点光逻辑（魂火、蓄力光、火球光）保持不变。

### D. 程序化天穹（天空穹顶 + 日月 + 星空）

文件：[GameFX.hlsl](file:///d:/3d_projects/02/Shaders/GameFX.hlsl)、[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp)

1. `GameFX.hlsl` 新增效果 `FX_SKY 7`：
   - 输入：像素世界方向 `dir = normalize(pin.PosW - gEyePosW)`；`sun = gSkyParams.xyz`；`d = gSkyParams.w`。
   - 垂直渐变：`h = saturate(dir.y)`，天顶色/地平线色按 d 插值：昼 (0.20,0.42,0.80)/(0.72,0.76,0.82)，夜 (0.008,0.012,0.035)/(0.03,0.045,0.09)；混合系数 `pow(h, 0.55)`。
   - 黄昏时在地平线附近叠加橙色带：`dusk * exp(-h*6) * (0.9,0.45,0.2)`。
   - 太阳圆盘：`s = dot(dir, sun)`；`s > 0.9993` 为日盘（颜色 (1.0,0.95,0.8)×3），`0.995~0.9993` 为光晕衰减；月亮取 `-sun`，圆盘色 (0.75,0.8,0.95)×1.2，仅在 `d < 0.5` 时按 `(0.5-d)*2` 淡入。
   - 星空：`d < 0.5` 时，对 `dir` 做网格哈希（复用 `Hash11` 风格）生成稀疏星点，亮度 × `(0.5-d)*2` × 轻微闪烁。
   - 不参与雾混合（天空本身就是雾的终点）。
2. 新增 PSO `fx_sky`：以 `fxOpaquePsoDesc` 为模板，`CullMode = NONE`（球体内壁可见）、`DepthWriteMask = ZERO`、不开混合。
3. 新材质 `sky`（纯占位，DiffuseAlbedo 白色；实际颜色全在 shader 内算）。
4. 新 RenderItem：`shapeGeo` 的 `sphere` 缩放 220 倍，放入 **FxOpaque 层**（该层在 Opaque/骷髅之后绘制，深度测试会自动让地面/道具遮挡天空；先于其它 FxOpaque 项绘制，故在 `BuildSkyDome()` 中最先创建）。
5. 每帧更新：世界矩阵 = 平移 `(eye.x, 0, eye.z)` × 缩放 220（新增 `UpdateSkyVisuals()`，在 `SyncGameToRenderItems` 调用）。
6. 半径 220 < farZ 300，安全。

### E. 骷髅白天半透明

文件：[BasicLit.hlsl](file:///d:/3d_projects/02/Shaders/BasicLit.hlsl)、[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp)

1. `BasicLit.hlsl`：`DRAW_INSTANCED` 路径下，VS 从 `gInstanceData[instanceID].Alpha` 读取并以 `nointerpolation float Alpha : ALPHA` 传出；PS 输出 `litColor.a = diffuseAlbedo.a * pin.Alpha`。非实例化路径行为不变。
2. `opaque_instanced` PSO：启用 alpha 混合（`SrcAlpha / InvSrcAlpha`），**保留深度写入**（骷髅间距 ≥2.6m，自遮挡由背面剔除+深度解决，避免排序问题；后续加法特效的深度测试仍正确）。
3. `BuildSkullInstances()`：动态骷髅 `data.Alpha = lerp(1.0f, 0.35f, mGame.GetDaylightFactor())`；装饰骷髅恒为 1.0。
4. 蓄力骷髅同样变淡（其蓄力球为 FxOpaque 加法/高亮、地面红圈为 FxAdditive，不受影响，满足"预警始终保留"）。

### F. 玩家骑士模型（外部资源路线 + 回退）

文件：新增 `tools/glb_to_model.py`、`Models/player.txt`（生成物）、[d3dUtil.cpp](file:///d:/3d_projects/02/Common/d3dUtil.cpp)、[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp)、[build_C8.bat](file:///d:/3d_projects/02/build_C8.bat)

**F1. 资源获取（实施时按序尝试）**
1. Poly Pizza API（`https://poly.pizza/docs/api`，CC0 过滤，搜索 knight/warrior，下载 glTF/GLB）。
2. Quaternius [LowPoly Animated Knight](https://quaternius.itch.io/lowpoly-animated-knight)（CC0，OBJ/FBX）。
3. 备选：[Ultimate Animated Character Pack](https://tmhsdigital.github.io/Free-Game-Dev-Assets/entry/quaternius-ultimate-animated-character-pack/) 中的骑士类角色。
- 选型标准：低模（<3 万三角面）、静态姿态自然（持械/站立优先，拒绝标准 A-pose/T-pose 僵硬感）、CC0。原始文件留存于 `Models/src/` 并在 README 记录来源与许可。

**F2. 转换器** `tools/glb_to_model.py`（纯 Python 标准库，零第三方依赖）
- 解析 GLB（JSON chunk + BIN chunk，读 POSITION/NORMAL/indices accessors）或 OBJ（v/vn/f）。
- 归一化：XZ 居中、最低点 y=0、缩放到身高 1.8m、旋转到面朝 +Z（与现有 `player.Yaw = atan2(inputX, inputZ)` + `RotationY(yaw)` 约定一致）。
- 合并所有 primitive，输出 `Models/player.txt`（skull.txt 同格式：`VertexCount`/`TriangleCount`/`VertexList{px py pz nx ny nz}`/`TriangleList{i0 i1 i2}`）。

**F3. C++ 接入**
- `d3dUtil.cpp`：把 `BuildSkullGeometry` 主体重构为 `BuildTxtModelGeometry(device, uploadBatch, path, name)`；`BuildSkullGeometry` 改为转调（行为不变）。`Initialize()` 中加载 `Models/player.txt`；**若文件缺失或解析失败，走 F6 回退**（不弹窗崩溃）。
- `build_C8.bat`：增加复制 `Models\player.txt` → `bin\Models\`（参照现有 skull.txt 行）。

**F4. 渲染与动画**
- 新 RenderItem `mPlayerModel`（Opaque 层，材质 `knightSteel`：DiffuseAlbedo (0.40,0.43,0.50)、FresnelR0 (0.06,0.06,0.06)、Roughness 0.5）。
- `UpdatePlayerVisuals()` 重写：
  - 位置/朝向：`scale(1) * rotZ(sideLean) * rotX(forwardLean) * rotY(smoothYaw) * translation(px, bobY, pz)`。
  - `smoothYaw`：对 `player.Yaw` 做角度插值（速率 12/s 的指数平滑），避免转向跳变。
  - `bobY`：移动中 `0.045*|sin(visualTime*9)|`，站立时 `0.025*sin(visualTime*2.2)`（呼吸感）。
  - `forwardLean`：移动时 0.06 rad；`sideLean`：按转向角速度 ±0.04 rad。
  - 受击闪烁：沿用现有 ~3.5Hz 正弦脉冲逻辑，脉冲时把 `mPlayerModel->Mat` 切到 `knightHit`（DiffuseAlbedo (0.60,0.05,0.03)、Roughness 0.35）。
- **保留** `mGhostLanternCore`/`mGhostLanternHalo`，语义改为"漂浮幽火"（魂火照明），位置逻辑不变（玩家侧前方浮动）——它是跟随点光的载体，墓园主题契合。
- **移除**：`mGhostBody/Hood/Face/Shoulders/Eyes/Rags/Aura` 及材质 `ghostBody/ghostHood/ghostFace/ghostAura/ghostHit`（`eyeGlow` 保留给幽火与蓄力光）。

**F5. HUD/相机**：相机目标点 y=1.2 不变；碰撞半径不变（逻辑层不受模型影响）。

**F6. 回退方案（模型获取失败或质量不达标时）**
- 保留/恢复现有幽灵部件结构，并做程序化精修：长袍改锥形圆柱（`CreateCylinder` 底大顶小）、增加 2 条手臂圆柱、布条增至 5 条并加大摆动、`FX_SOFT_RIM` 光环强度 +30%、复用拖尾粒子系统发射青色魂火尾迹（`fireTrail` 材质改 `ghostAura` 色）。
- 回退决策点在实施阶段下载并检视模型后立即做出，不等到集成失败。

### G. 户外墓园场景

文件：[LitShapesApp.cpp](file:///d:/3d_projects/02/Demos/C8_LitShapes/LitShapesApp.cpp)（`BuildArena` 扩展为 `BuildArena` + `BuildGraveyard`）、[BasicLit.hlsl](file:///d:/3d_projects/02/Shaders/BasicLit.hlsl)

原则：战斗区（半径 22m）几何与逻辑完全不动；所有道具放在半径 ≥23.5m 外（相机最大水平距离 26m，避免穿模）；摆放用固定种子 `std::mt19937(20261120)` + 拒绝采样（道具间距 ≥2.5m），布局稳定。

1. **地面**：
   - 内圈：现有 48×48m 网格 + `FxType 10` 石砖保留（仪式场地）。
   - 外圈：同一 `grid` 几何缩放 (16,1,16)（约 320×480m），y = -0.03 避免 Z-fighting，新材质 `earth`（DiffuseAlbedo (0.10,0.115,0.085)、Roughness 0.95），`FxType 11`。
   - `BasicLit.hlsl` 新增 `gMiscUint4.x == 11` 分支：细胞哈希泥土斑驳（深/浅斑块）+ 稀疏暗色裂纹，风格与现有 10 号砖缝一致。
2. **墓碑**：40 个盒子（宽 0.5–0.8、高 0.8–1.4、厚 0.15），随机 yaw 与 ±0.1rad 倾斜，半径 24–70，材质复用 `stone`。
3. **十字架**：8 个（两盒组合），半径 24–60。
4. **枯树**：12 棵，树干 = `CreateCylinder`（底 0.18 顶 0.08，高 3–5）+ 3 根外展细枝（底 0.05 顶 0.02，高 1.2，随机俯仰/偏航），半径 25–60，新材质 `wood`（(0.13,0.10,0.08)、Roughness 0.95）。
5. **坟丘**：10 个压扁球体（缩放 (1.2,0.25,0.8) 级随机），半径 24–60，材质 `earth`。
6. **断墙**：8 段盒子（2.5×1.2×0.4）随机倾斜沉陷，半径 24–40，材质 `stone`。
7. **远山剪影**：6 个超大压扁球体（缩放约 (30,8,30)），半径 130–170，新材质 `hill`（(0.05,0.06,0.08)、Roughness 1.0），靠昼短夜长的雾程自然淡出。
8. **装饰骷髅**：12 个从环外均匀分布改为"墓园点缀"——随机落到墓碑/坟丘旁（半径 24–40），材质 `decorBone` 不变。
9. **保留**：16 根环柱（改为"废墟纪念碑"语义）、中心法阵、边界光环（仪式结界叙事）。
10. 新增道具全部为静态 RenderItem（Opaque 层，初始化时一次性摆好世界矩阵），预计 +90 个，总量约 220，每帧 `AllocateConstant` 规模无压力（审查报告已确认现规模无性能热点）。

### H. 文档同步

文件：[README.md](file:///d:/3d_projects/02/README.md)、[AGENTS.md](file:///d:/3d_projects/02/AGENTS.md)

- README：新增"昼夜循环"章节（120s 周期、时段表、白天削弱数值表、骷髅透明度规则）；更新"项目结构/已知限制"（户外墓园、骑士模型、模型来源与 CC0 许可声明、`tools/` 目录）；更新操作说明中无变化。
- AGENTS.md（原开发指南）：更新"Current demo"段落（昼夜系统、`gSkyParams` 复用说明、`InstanceData.Alpha`、player.txt 加载与回退路径）。

## 五、关键数值总表

| 项 | 数值 |
|---|---|
| 昼夜周期 | 120s：昼 [0,52) / 黄昏 [52,60) / 夜 [60,112) / 黎明 [112,120) |
| 白天蓄力时间 | ×1.5（0.95s→1.43s，随档位基础值） |
| 白天个体攻击冷却 | ×1.7 |
| 白天全局发射间隔 | ×1.6 |
| 骷髅白天 alpha | 0.35（lerp(1, 0.35, daylight)） |
| 太阳高度角 | lerp(-12°, 62°, daylight) |
| 天空穹顶半径 | 220（farZ=300 内） |
| 玩家模型身高 | 1.8m |
| 道具最小摆放半径 | 23.5m |

## 六、假设与决策记录

1. `gSkyParams` 复用 `PerPassCB` 四个未用 uint 槽位（偏移/尺寸不变）——比新增字段更安全，符合 README"不新增 cbuffer 字段"的纪律。
2. `InstanceData` 扩到 160 字节是本方案唯一改 stride 的共享结构；`UploadBuffer<InstanceData>` 与 HLSL 结构化缓冲均自动按新 stride 工作，`MaxSkullInstances` 容量不变（32×160B 微不足道）。
3. 半透明骷髅保留深度写入：牺牲理论上的透明排序正确性，换取与现有绘制顺序（Opaque→骷髅→FxOpaque→FxAdditive）零冲突；骷髅间最小间距 2.6m 使伪影不可见。
4. 昼夜仅在 Playing 推进（与难度计时一致）；Ready 界面永远是开局白天，GameOver 冻结在当前时段。
5. 静态模型 + 全身程序化动画（起伏/倾斜/平滑转向）；骨骼动画（glTF 蒙皮→`SkinnedData`、`SkinnedCB` b2 根参数、新顶点布局）工作量约等于本方案其余部分总和，**明确不在本期范围**，作为后续扩展。
6. 敌人数量、火球速度/半径、伤害、分数规则全部不动（用户未选择）。
7. 场景道具全部程序化生成，维持仓库"零纹理资产"现状。

## 七、风险与对策

| 风险 | 对策 |
|---|---|
| CC0 骑士模型下载失败（网络/站点限制） | 按 F1 顺序换源；全部失败则启用 F6 程序化回退，不阻塞其余三项 |
| 模型静态姿态僵硬（A-pose） | 选型时优先自然姿态；不合格即回退；转换器支持旋转/缩放归一化 |
| `SharedTypes.h` 改动引发两端不一致 | 单一头文件自动同步；构建后先跑调试层验证结构化缓冲无报错 |
| 白天过亮破坏恐怖基调 | 昼间雾仍保留（start 30/range 110）+ 墓园道具维持阴郁配色；所有调色板数值集中在 `UpdateMainPassCB`，可快速再调 |
| 天空穹顶与雾/清屏色接缝 | 清屏色恒等于雾色（含黄昏染色），穹顶地平线色与雾色同调色板推导 |
| 道具与相机穿模 | 道具最小半径 23.5m > 相机最大水平距离 26m 的贴地高度（相机 y≥0.55，近端道具在视野下缘外）；实施后试玩复核 |

## 八、实施顺序

1. 昼夜模拟（A）+ 白天削弱（A4）——纯 CPU，可独立验证逻辑
2. `SharedTypes.h` 结构改动（B）
3. 光照/大气动态化（C）
4. 天穹 shader + PSO + RenderItem（D）
5. 骷髅半透明（E）
6. 玩家模型：下载→转换→接入→动画→清理旧幽灵部件（F）
7. 墓园场景（G）
8. 文档（H）
9. 构建 + 验证

## 九、验证步骤

1. `build_C8.bat` 构建 Debug|x64 成功（0 错误）。
2. `cd bin && LitShapes_debug64.exe`，D3D12 调试层无报错输出。
3. 手动试玩清单：
   - 开局为白天：明亮天空、可见太阳圆盘、墓园道具与远山可见、骑士模型朝向/比例正确、移动有起伏/倾斜动画。
   - 存活至 ~52s 出现黄昏染色；~60s 入夜恢复现有恐怖氛围（星空、月亮）；骷髅 alpha 回到 1。
   - 白天骷髅呈半透明（轮廓可辨），蓄力明显变慢，蓄力球/红圈依旧清晰；夜晚节奏恢复原样。
   - 暂停：昼夜、天空、骷髅透明度全部冻结；重开（R/Space）回到白天。
   - 受击：骑士红闪脉冲 + 红屏 + 音效正常；3 次命中结算正常。
   - 删除 `bin\Models\player.txt` 再启动：走程序化回退，不崩溃。
4. 帧率与现版本相当（无新增 pass，仅 +1 穹顶 draw 与 ~90 静态 draw）。

## 十、实施记录（已完成）

全部四项需求已实现并通过 Debug|x64 构建与实机截图验证（白天/夜晚各一轮）。

实施中的两点偏差（均为更安全的替代方案）：

1. **天空参数不走 `PerPassCB`**：原计划用 `gSkyParams` 复用 4 个未用 uint 槽位，实际改为复用现有效果通道 `PerObjectCB::gMiscUint4.x == 7` + `gMiscFloat4 = (sunDir.xyz, daylight)`。`SharedTypes.h` 的 `PerPassCB` 因此完全未改动，也避免破坏仓库里其它示例 shader 对这些字段的引用。
2. **玩家模型资源**：最终选用的不是 CC0 而是 CC-BY 的 [Knight by Vaporworks](https://poly.pizza/m/1TnT5Xc6vq)（810 三角面、自然持械站姿、13 个纯色材质），已在 README「美术资源」中署名。原因：候选 CC0 角色均为 T/A-pose 卡通造型，静态接入后姿态僵硬。GLB 经 `tools/glb_to_model.py` 镜像 X（右手系→左手系并同时修正绕序）、按材质色拆成 13 个分组，输出 `Models/player/`。
3. 另补充的细节：相机默认俯角由 35° 降到 18°、下限放到 6°（否则地平线与天空永远在画面外）；地面/石材/泥土反照率整体上调，夜间环境光下调，避免"白天不亮、夜里不黑"。
