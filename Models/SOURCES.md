# 资产来源与许可登记

> 覆盖 `Models/` 与 `Textures/`。新增或变更资产必须在加入的同一阶段登记。
> 字段：资产 / 路径 / 来源 / 生成工具与版本 / 许可 / 日期 / 备注。
> 本文件由 `tools/gothic_assets.py` 与 `tools/gen_textures.py` 的产物维护；
> 自 S0.5–S4 起，运行时优先加载新管线资产（详见文末"接入状态"）。

## 已接入：Stylized Gothic Dark Fantasy 资产包

全部由 `tools/gothic_assets.py`（Python 3.11 + numpy，无需 Blender/GLB）生成，
许可均为**项目自有**，日期 2026-12-17。

| 资产 | 路径 | 三角面 | 色组 | 骨骼 / 片段 | 备注 |
|---|---|---:|---:|---|---|
| 哥特骷髅 | `Models/skull/` | 3,756 | 1 | 静态 | 面朝 -Z；包围盒与 `Models/skull.txt` 一致（蓄力光球偏移不变） |
| 骑士 v2 | `Models/player_skinned_v2/` | 2,642 | 7 | 25 骨 / 9 片段 | 含 Dash / Block / Death；披风 3 链骨渐变权重；1.80 m |
| 墓卫 v2 | `Models/warden_skinned/` | 3,066 | 6 | 24 骨 / 7 片段 | `eyes` 发光色组绑定 Head；Spawn/Stalk/Windup/Charge/Recover/Hit/Death |
| 僵尸 v2 | `Models/zombie_v2/` | 1,984 | 4 | 静态 | 眼窝对齐运行时 FX 眼位 (±0.052, 1.462, 0.372) |
| 巫妖 v2 | `Models/lich_v2/` | 2,668 | 5 | 静态 | 眼窝对齐 (±0.085, 2.02, 0.22)；下摆收尖于 y = 0 |
| Boss v2 | `Models/boss_v2/` | 8,544 | 5 | 静态 | 眼窝对齐 (±0.24, 3.82, 0.42)；`core` 满足发光启发式；不自带眼睛 |
| 仪式柱 v2 | `Models/props/ritual_pylon_v2/` | 348 | 4 | 静态 | 倒角基座 + 刃形石鳍 + 符文带；S1 manifest 元数据，S4 石座切到黑曜石表面族 `surface=18` |
| 墓碑 A v2 | `Models/props/headstone_a_v2/` | 296 | 2 | 静态 | 圆顶 + 刻十字 |
| 墓碑 B v2 | `Models/props/headstone_b_v2/` | 192 | 2 | 静态 | 哥特尖拱 |
| 凯尔特十字 v2 | `Models/props/cross_v2/` | 424 | 2 | 静态 | 苔藓基座 + 环 |
| 枯树 v2 | `Models/props/tree_v2/` | 1,002 | 2 | 静态 | 确定性递归分枝（种子 7） |
| 陵墓 v2 | `Models/props/crypt_v2/` | 704 | 3 | 静态 | 补回原转换器丢失的四坡屋顶；占地与高度不变 |
| 铁栅栏 v2 | `Models/props/fence_v2/` | 492 | 2 | 静态 | 矛尖 + 菱形饰 + 锈柱；S4 改用锈铁表面族 `surface=17` |
| 方尖碑 v2 | `Models/props/obelisk_v2/` | 184 | 2 | 静态 | 金字塔尖 + 碎石 |
| 石灯笼 v2 | `Models/props/lantern_v2/` | 264 | 3 | 静态 | `flame` 自发光（emissive=2.0） |
| 石柱 v2 | `Models/props/pillar_v2/` | 896 | 2 | 静态 | 柱础线脚 + 符文带 + 柱头 |
| 断柱 v2 | `Models/props/pillar_broken_v2/` | 256 | 3 | 静态 | 断口 + 碎石 |

| 贴图 | 路径 | 规格 | 备注 |
|---|---|---|---|
| 石 / 符文 / 水晶 / 金属 / 布 / 骨 / 木 调制贴图 | `Textures/*_detail.png`（7 张） | 512²、线性 RGBA、可平铺 | R=明度调制（均值 0.5，限幅 0.25–0.75）、G=粗糙度偏移、B=高度；`tools/gen_textures.py` |

生成与校验链路：

```
tools/gothic_assets.py  ->  tools/gothic_core.py   几何 / SDF / 法线 / 文本模型与 rig 写出 / 绕序定向
                        ->  tools/gothic_models.py 资产定义（17 个）
tools/gen_textures.py   ->  Textures/*.png
tools/model_stats.py    ->  只读校验（面数、骨数、片段、权重、绕序体积、格式）
tools/gothic_preview.py ->  .screenshots/*.png（软件光栅预览，含蒙皮姿态与背面剔除）
```

## 现有资产（未改动，保留为回退路径）

| 资产 | 路径 | 来源 | 许可 | 备注 |
|---|---|---|---|---|
| 骑士（蒙皮 / 静态） | `Models/player_skinned/`、`Models/player/` | `tools/blender_assets.py` + `tools/glb_to_model.py` | 项目自有 | 22 骨 / 6 片段；`player_skinned_v2` 缺失时的回退，再回退静态 `player/` 与简模幽灵 |
| 僵尸 / 墓卫 / 巫妖 / Boss | `Models/zombie/`、`Models/warden/`、`Models/lich/`、`Models/boss/` | 同上 | 项目自有 | 静态网格；`*_v2` / `warden_skinned` 缺失时的回退 |
| 道具 ×11 | `Models/props/<name>/` | 同上 | 项目自有 | 静态网格；`*_v2` 缺失时的回退（墓碑/十字/枯树/石柱/仪式柱回退到程序化图元，其余类型直接跳过，不崩溃） |
| 骷髅（书例高模） | `Models/skull.txt` | 仓库内**无来源 / 许可记录** | 未知 | 60,339 面；新骷髅缺失时的回退，永不修改 |
| `Models/car.txt`、`Models/*.m3d`、`Models/src/knight_vaporworks.glb` | — | 仓库内**无来源 / 许可记录** | 未知 | 未参与运行时加载 |

## 已知问题与说明

1. **旧 Blender 管线资产在游戏里内外翻转（仅回退路径）**：`tools/glb_to_model.py` 的烘焙矩阵镜像 X
   却不翻转三角形绕序（实测有符号体积为负），而主通道使用 `D3D12_CULL_MODE_BACK`。新管线资产使用与
   `Common/MeshGen.cpp`、`Models/skull.txt` 一致的右手系外向绕序，渲染正确；运行时已全部优先加载新
   管线资产，现有旧资产文件未重写、仅作为回退路径（因此回退时仍内外翻转）。`tools/glb_to_model.py`
   的 `apply_bake` 已补上镜像时的三角形绕序翻转，后续重新生成旧资产会自动得到外向绕序。
2. **转换器丢细节**：按 1/20 量化合并色组、丢弃少于 8 个三角面的色组（旧陵墓的四坡屋顶因此丢失）；
   glTF 在粗糙度恰为 1.0 时省略 `roughnessFactor`，会落到转换器的 0.6 默认值。新管线直接写出最终值。
3. **骷髅朝向/锚点**：新骷髅保持 `skull.txt` 的包围盒与 -Z 朝向，运行时蓄力光球（局部 -Z 0.95 m）
   与浮动高度无需改动。
4. **S4 运行调整**：`fence_v2` manifest 改为锈铁表面族 `surface=17`，`ritual_pylon_v2` 石座改为
   黑曜石表面族 `surface=18`；所有模型仍由 `tools/gothic_assets.py` 生成，上面表格已同步备注。

## 旧资产与新增资产回退说明（当前运行行为）

- 加载优先级：`Models/player_skinned_v2` → `Models/player_skinned` → `Models/player` → 幽灵；
  `Models/warden_skinned` → `Models/warden` → 简模；`Models/<enemy>_v2` → `Models/<enemy>`；
  `Models/props/<name>_v2` → `Models/props/<name>`；`Models/skull/skull_00.txt` → `Models/skull.txt`。
- `Textures/` 缺失时 `DiffuseMapIndex = 0`，BasicLit 自动退回纯色 + 程序化细节，不阻塞启动。
- 旧 Blender 管线资产（回退路径）仍带绕序镜像问题；正常路径已全部切到新管线资产。
  `tools/glb_to_model.py::apply_bake` 已补上 X 镜像时的三角形绕序翻转（`flip`），
  后续再用旧管线重新生成资产时自动得到外向绕序；现有旧资产文件不重写。

## 接入状态

- 新资产全部位于**新目录 / 新文件**，旧资产未被覆盖，并按"缺失即回退"保留（遵循 D6）。
- **S0.5**：`Common/d3dUtil.cpp::BuildSkullGeometry` 优先加载 `Models/skull/skull_00.txt`，
  缺失时回退 `Models/skull.txt`；`build_C8.bat` 同步 `Models\skull\*.txt`。
- **S1**：`Textures/*.png` 由 `build_C8.bat` 同步到 `bin\Textures\`；manifest 可选列
  `surface=` / `emissive=` / `tex=` 由 `Common/d3dUtil.cpp` 的两个 manifest 读取器解析；
  `BasicLit.hlsl` 支持三平面调制贴图与自发光；仪式柱先切到 `ritual_pylon_v2`（带回退）。
- **S2**：骑士优先加载 `Models/player_skinned_v2/`（25 骨 / 9 片段），回退
  `player_skinned/` → 静态 `player/` → 程序化幽灵；状态机按 `HasClip` 兼容旧 6 片段 rig。
- **S3**：`Models/warden_skinned/` 蒙皮墓卫接入（逐演员骨骼 CB）；回退静态 `warden/` → 简模。
- **S4**：僵尸 / 巫妖 / Boss 与全部道具切到 `*_v2` / `warden_skinned` 配合回退；
  所有 manifest 元数据（表面族、自发光、贴图）在运行时生效。
- 所有新目录均在 `build_C8.bat` 的拷贝清单中；`bin/` 仍为构建产物，禁止手改。
