# District Planner — 《Workers & Resources: Soviet Republic》的规划与建造模组

<p align="center">
  <img src="docs/img/logo.png" alt="District Planner" width="160">
</p>

<p align="center"><b>免费模组。如果它对你有帮助，欢迎支持后续开发：</b></p>

<p align="center">
  <a href="https://github.com/sponsors/Jaroslawczyk"><img alt="GitHub Sponsors" src="https://img.shields.io/badge/GitHub%20Sponsors-Sponsor-EA4AAA?style=for-the-badge&logo=githubsponsors&logoColor=white"></a>
  <a href="https://ko-fi.com/jaroslaw_moder"><img alt="Ko-fi" src="https://img.shields.io/badge/Ko--fi-Support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white"></a>
  <a href="https://www.buymeacoffee.com/jaroslaw_moder"><img alt="Buy Me a Coffee" src="https://img.shields.io/badge/Buy%20Me%20a%20Coffee-Donate-FFDD00?style=for-the-badge&logo=buymeacoffee&logoColor=black"></a>
  <a href="https://www.patreon.com/c/Jaroslaw_moder"><img alt="Patreon" src="https://img.shields.io/badge/Patreon-Support-F96854?style=for-the-badge&logo=patreon&logoColor=white"></a>
  <a href="https://www.donationalerts.com/r/jaroslaw_moder"><img alt="DonationAlerts" src="https://img.shields.io/badge/DonationAlerts-Donate-F57D07?style=for-the-badge"></a>
  <a href="https://youtube.com/@jaroslaw-moder"><img alt="YouTube" src="https://img.shields.io/badge/YouTube-Subscribe-FF0000?style=for-the-badge&logo=youtube&logoColor=white"></a>
</p>

**Languages:** English · [Русский](README.ru.md) · [Polski](README.pl.md) · [Français](README.fr.md) · [Español](README.es.md) · [简体中文](README.zh.md)

District Planner 是 *Workers & Resources: Soviet Republic* 的非官方模组。你在地图上圈出一块土地，并选择那里应当建什么。
模组会在游戏世界之上绘制一份完整的方案：住宅、服务设施、街道、车道、人行道、公交站、管线节点和输电线路。
然后它**只需一个按钮，就能在真实的游戏中建造整份方案**。它按你在游戏中选定的建造模式建造，游戏照常扣费。

除住宅区外，模组还能规划公园、带有生产链的工业区、带桥梁、隧道和立交的公路与铁路线路。它还能计算公共交通、
显示区域统计数据，并拆除区域。

界面**默认为英语**。在*设置*中还可以选择另外十种语言：Русский、Polski、Deutsch、Français、简体中文、
Español、العربية、Slovenčina、Čeština、Српски。

> **支持的游戏版本：** 两个启动选项均可，64 位。DirectX 11.1（`SOVIET64.exe`）：1.1.1.13 以及 Steam build 26898154 / 26953348。DirectX 11.0（`SOVIET.exe`）：Steam build 26953348。
> 在其他任何版本上，模组仍可绘制方案，但建造按钮会被关闭。游戏内部函数的地址会随版本变化，
> 调用错误的地址会使游戏崩溃。此时日志中会出现 `direct build calls: this game build is not supported`。

---

## 目录

1. [安装](#安装)
2. [使用方法](#使用方法)
3. [工作原理及设计理由](#工作原理及设计理由)
4. [架构](#架构)
5. [数据来源](#数据来源)
6. [翻译](#翻译)
7. [从源码构建](#从源码构建)
8. [调试与测试标志](#调试与测试标志)
9. [局限](#局限)
10. [许可证与免责声明](#许可证与免责声明)

---

## 安装

**无需编译，无需安装程序** —— 模组只有一个文件。

1. 从 [Releases](https://github.com/Jaroslawczyk/SovietRepubPlanner/releases/latest) 下载 `DistrictPlanner-vX.Y.Z.zip`。
2. 将 `dinput8.dll` 解压到游戏文件夹，与 `SOVIET64.exe` 放在一起。（DirectX 11.0 或 11.1 启动按钮均可。）
   （Steam：右键点击游戏 → *管理* → *浏览本地文件*）。
3. 像平常一样启动游戏并载入存档。右侧会出现模组的 8 个按钮，**F8** 打开规划器。
4. 如需卸载，从游戏文件夹中删除 `dinput8.dll` 即可。

只需要 Windows 10/11（64 位）：不需要 Visual C++ 运行库、.NET 或模组加载器。如果其他模组已经使用 `dinput8.dll`
（某些模组加载器会这样做），两者只能安装其一。
只有开发时才需要自行编译 —— 见[从源码构建](#从源码构建)。

只要显卡能运行游戏即可。界面会按屏幕分辨率缩放，大小可在模组设置中调整。

**Linux / Steam Deck**（未测试）：请在 Steam 的游戏启动选项中加入 `WINEDLLOVERRIDES="dinput8=n,b" %command%`，否则 Proton 不会加载模组的 `dinput8.dll`。

模组会在 exe 旁边写入以下文件：

| 文件 | 用途 |
|---|---|
| `DistrictPlanner.log` | 日志：加载、挂钩、规划和建造了什么，以及错误 |
| `DistrictPlanner.ini` | ImGui 窗口的位置和大小 |
| `DistrictPlanner.settings.txt` | 你的选择（语言、道路类型、标准 …） |
| `DistrictPlanner.metrics.txt` | 用于诊断的耗时和调用计数 |

**建造前请先存档。** 建造和地形平整都无法通过一个按钮撤销。

---

## 使用方法

载入存档后，屏幕右侧会出现一列八个按钮，每个按钮打开一个窗口。
街区按钮（也可用 **F8**）可以拖动。

| 按钮 | 窗口 | 功能 |
|---|---|---|
| 房屋 | **District Planner** | 在任意轮廓内规划住宅区 |
| 树木 | **公园** | 公园、植物拼字、种植画笔 |
| 工厂 | **工业** | 生产链及其配套工业区 |
| 道路 | **基础设施** | 带桥梁、隧道、立交的公路 / 铁路线路 |
| 公交 | **公共交通** | 一条线路需要哪些车辆、需要多少 |
| 图表 | **区域** | 完成一个区域还需要什么，以及其中建筑的消耗与产出 |
| 推土机 | **删除** | 拆除标记区域内的一切 |
| 齿轮 | **设置** | 语言、自动站点、重新读取游戏数据 |

### District Planner（标签页）

- **区域** — 如何标记土地：
  - *矩形*：依次点击两个对角。
  - *多边形*：依次点击每个角点，然后点击第一个点或按 **Enter** 闭合。
  - *画笔*：按住左键涂抹。半径可调。**Enter** 或*完成*结束。
  - 右键取消。*重置*清除区域。*前往方案*将相机移到该处。

  此标签页还包括：布局旋转或与游戏道路对齐、陡坡高亮、建筑下允许的高差、目标人口、密度、布局类型，
  以及沿轮廓的环路。
- **房屋** — 使用哪些住宅建筑，可显示为图标（按游戏建造菜单的顺序）或带搜索、筛选和占比的表格。
  如果什么都不选，模组会自行挑选。
- **服务** — 商店、幼儿园、学校、医疗等。可逐项启用、选择建筑并设置其标准（每 N 名居民一座）。
  服务设施按需求和步行距离布置。
- **道路** — 街道、车道和人行道的类型，以及公交站。站点可按步行覆盖范围自动布置，也可手动放置。
  站点可以在地图上拖动，方案随之重建。
- **管线** — 供水、排水、供暖和供电节点，带有真实的服务半径和负荷。
- **公园 / 预设 / 草图** — 街区内部的公园、现成的街区组合（村庄、聚居点、赫鲁晓夫楼街坊、
  微型街区、老城街坊）以及快速草图视图。

底部的汇总显示房屋、居民、长度、土方工程、到站点和服务设施的距离，以及放不下的部分。

- **平整建筑下的地面** — 即时且免费；绕过游戏的经济系统。
- **一键建造全部** — 顺序：街道、建筑、车道、人行道、入口检查、管线。每一件都由游戏自身检查。
  如果游戏拒绝某一件，模组会尝试其他方案，之后修补缺口。结果会写在面板底部和日志中
  （`instant build summary`）。

### 其他窗口

- **公园** — 九种公园风格（规整式、园林式、运动式、林荫大道、纪念广场 …），可设置密度和随机种子。
  *预设公园*是固定组合。*拼字*用树木或灌木写出文字。*种植*是一组画笔：带状、周边（方形、圆形、多边形）或面状，
  可选择植物种类和占比，还有用植物绘出的图形（符号或你自己的图片）。
- **工业** — 选择产品和年产量。模组会构建完整的供应链（深度优先）、仓库、传送带和物流，并把它们布置到你圈出的
  工业区中。*预设综合体*是固定组合，例如食品厂或钢铁厂。
- **基础设施** — 用点绘制公路或铁路*线路*：道路类型、跨水桥梁、穿山隧道、单行道和并行道路，
  以及按游戏规则拟合的曲线。*立交*提供苜蓿叶形、菱形、喇叭形以及铁路连接（跨线桥、分支、三角线）。
  铁路有自己的规则：像游戏的铁路工具那样，一段段圆弧依次相接；第二条轨道相距 6 米以上；在您设置的中间点
  建车站；以直线进出桥梁；不在道路转弯处跨越道路。
  线路由直线和平缓圆弧组成并考虑高差：在山区以盘山弯道爬升，地面整平为带自然边坡的整齐路基（可选两条车道共用，间距最小 12 米）。
  “直穿”模式走最短路线：深路堑、高路堤，坡度和深度可用滑块调节。
- **基础设施 → 交通** — 在地图上点击，设置游戏自身交通的路口和街道：
  - 路口模式：无标志、主路或红绿灯。每个入口允许的转向以弧线和路面箭头显示。可以对所有车辆禁止转向，
    也可以只对轿车、公交车、卡车、农用车、有轨电车或火车禁止。已在路上的车辆会立即重新寻路。
  - 限速 30–90、按车辆种类和重量禁行、单行道、移除标志、把街道升级为任意道路类型（包括林荫大道）、
    路灯和电杆移到另一侧。
  - **火车上路：**带电车轨道的道路可以用电车门与铁路相连。火车整列在路上行驶，遵守道路限速和标志，红灯停车，
    与前方车辆和其他火车保持距离，汽车和公交车会等待而不会撞入火车。
  - **火车和电车信号机**把带轨道道路上的线路分成区段：只要到下一个信号机的区段被占用，火车或电车就在信号机前等待。
  - 轿车、公交车和卡车在路口前最后 100 米内以及带轨道的道路上不超车。
  - 游戏的红绿灯只有在路口附近有变电站供电时才工作。路口有红绿灯但没有电时，该选项卡会提示。
- **公共交通** — 标记一条线路（A、站点、B）并输入每日客流量。模组会根据游戏自带的车辆列表、价格、年代和国家，
  建议交通类型和车辆数量。
- **区域** — 完成区域内一切所需的资源和资金、在选定负荷下的工人数，以及建筑的消耗与产出。
- **删除** — 标记一个区域并确认。建筑和工地被直接移除。道路、线路和树木则用游戏自带的*拆除*画笔移除。

---

## 工作原理及设计理由

### 为什么是 DLL 而不是脚本模组

游戏内置的脚本语言（`media_soviet/scripts` 中的 Pyrois 脚本）无法放置建筑或绘制道路。
游戏的 ini 文件描述了建筑，却不含任何规划逻辑。因此，模组要*建造*，唯一的办法就是在游戏进程内运行代码，
并调用游戏自己的建造函数。本模组正是这样做的。

### 进入游戏：`dinput8.dll` 代理

游戏会先从自己的文件夹加载 `dinput8.dll`，再考虑系统目录中的那个，这是标准的 Windows DLL 搜索顺序。
模组导出与真实 DirectInput 库相同的函数（`src/dinput8.def`），并把每次调用转发给
`C:\Windows\System32\dinput8.dll`。所以安装只是复制文件，卸载只是删除文件，不会改动任何游戏文件。

### 观察与控制引擎：`C3DDLL64.dll` 上的 IAT 挂钩

游戏引擎 `C3DDLL64.dll` 导出约 2200 个具名 C++ 方法（`C3D_CAMERA`、`C3D_TERRAIN`、`C3D_INPUT`、
`C3D_BUILDING`、`C3D_FOREST` …）。`SOVIET64.exe` 按名称导入它们。模组改写 exe 的**导入地址表**条目，
于是游戏先调用模组，再由模组调用原函数（`src/engine.cpp`）。这在游戏更新之间保持稳定，因为导入名称不会变化，
而代码地址会变。借助这些挂钩，模组读取相机、地形高度、鼠标和键盘、现有建筑和森林。

### 绘制面板：`IDXGISwapChain::Present`

覆盖层使用 DirectX 11 上的 Dear ImGui 绘制。模组挂钩游戏交换链的 `Present`。该挂钩**较晚**安装，
即在游戏创建了自己的设备之后：更早挂钩会让游戏在启动时崩溃。输入通过 `WH_GETMESSAGE` 挂钩获取，
而不是窗口子类化，鼠标和按键字节直接从 `C3D_INPUT` 对象读取。游戏以独占模式使用 DirectInput，
所以普通的窗口消息永远到不了。

### 建造：调用游戏自己的工具

建造逻辑（放置建筑、道路、人行道、管线）位于没有符号的 `SOVIET64.exe` 内部。它是通过逆向工程找到的：
字符串交叉引用、`.pdata` 函数表、反汇编，以及在玩家使用工具时记录游戏自身的调用。模组调用的是游戏工具所调用的同一批函数：

- **建筑** — 建筑工具的更新函数，带“有效则放置”参数，与游戏粘贴复制区域时走的是同一条路径。旋转和镜像直接传入。
- **线路**（道路、人行道、铁路、管道、电线、桥梁、隧道）— 网络管理器的 *start / update / commit* 函数，
  并吸附到现有对象。
- **有效性探测** — 在提交之前，模组读取预览的 *valid* 标志（`mgr+0x315`）。这样它就可以**在不建造任何东西的情况下**
  尝试许多方案（换个角度、换个点、用地下电缆代替架空线），而不必去猜游戏的规则。
- **树木**在引擎自己的 `C3D_FOREST::Refresh` 内、于渲染线程中种植，因为从其他线程种植会使渲染器崩溃。

每一次这样的调用都在**游戏更新线程**上运行。模组通过挂钩 `CommonInterfaceGetButtonPress("TOOL_CANCEL")` 到达那里，
游戏每一帧都会轮询它。从任何其他线程调用都会破坏游戏状态。

由于每一件都由游戏自己接受或拒绝并扣费，模组从不编辑金钱、资源或存档文件。建成的一切都是普通的游戏内建造。
只有*平整地面*会直接写入地形，面板对此有说明。

### 不同的游戏版本

exe 函数的地址和游戏状态对象中字段的偏移会随每次游戏更新而变化。模组为每个版本保留一张表
（`src/engine.cpp` 中的 `kBuilds`），通过 exe 的 `SizeOfImage` 识别。在未知版本上，建造按钮会被禁用，
而不是冒崩溃的风险。移植方法见 [docs/internals.md](docs/internals.md)。

---

## 架构

```
SOVIET64.exe ──loads──▶ dinput8.dll (this mod)
                          │
   main.cpp ──────────────┤  代理导出 → System32\dinput8.dll
                          │  IDXGISwapChain::Present 的晚期挂钩 → ImGui 帧
                          │  WH_GETMESSAGE 挂钩、字体、图标/纹理加载（WIC、DDS）
                          │
   engine.cpp ────────────┤  C3DDLL64 导入上的 IAT 挂钩（相机、地形、输入、建筑、森林）
                          │  按版本的地址表（kBuilds）、游戏状态访问（G）
                          │  在游戏线程上执行的即时建造任务队列
                          │  网络报告（实际连通了什么）、区域扫描、拆除
                          │
   catalog.cpp ───────────┤  建筑类型来自 media_soviet/buildings_types/*.ini + .bbox 及 DLC 文件夹，
                          │  连接、负荷（来自 exe 的供暖/供电公式）、名称来自 soviet<Lang>.btf
                          │
   planner.cpp ───────────┤  纯几何：轮廓 → 街道、街区、住宅排、服务设施、站点，
                          │  人行道、管线节点和线路；步行网络（Dijkstra）
                          │
   ui.cpp ────────────────┤  窗口、标签页、地图拾取、地形上的方案预览、设置
     ├─ parks.inl, plants.inl, plantbrush.inl, plantfigures.inl   公园与种植
     ├─ industry.inl                                              生产链、工业区
     ├─ transport.inl                                             交通计算器、线路、测试标志
     ├─ interchange.inl                                           公路与铁路立交
     ├─ zone.inl, demolish.inl, presets.inl                       区域统计、删除、预设组合
                          │
   i18n.cpp + lang_data.inl  T() 翻译、阿拉伯文字形变换和从右到左排序
   diag.cpp / diag.h         受保护调用、崩溃面包屑、指标、ImGui 断言写入日志
```

### 线程

| 线程 | 其中运行的内容 |
|---|---|
| 渲染线程（`Present` 挂钩） | ImGui 界面、覆盖层绘制、在 `C3D_FOREST::Refresh` 内种树 |
| 游戏更新线程（`TOOL_CANCEL` 轮询挂钩） | 对 exe 建造代码的每一次调用：建筑、线路、拆除、吸附、探测 |
| 方案工作线程 | 重建方案（`ui.cpp` 中的 `RegenStart` / `RegenPoll`），保证游戏不会卡死 |

界面从不直接调用建造代码。它把**即时任务**放入队列（`eng::QueueInstant`），游戏线程每帧执行几个。
每个任务的结果都会与游戏的真实网络核对：管理器向量的长度和建筑连接记录。
因此汇总报告的是真实存在的东西，而不是请求的内容。

### 方案流程

1. **轮廓**（矩形、多边形或画笔）→ 世界坐标中的多边形。
2. **栅格**：从引擎读取地形高度、坡度、现有建筑、道路和水体。
3. **规划器**（`planner.cpp`）：街道骨架（环形 / 网格 / 村庄）、街区、从目录中挑选的住宅排、
   按需求和步行距离布置的服务设施、按覆盖范围布置的站点、人行道网络、位于真实半径内的管线节点。
4. **预览**：在地形上绘制方案（坡度、挖填方、建筑虚影、线路）。
5. **建造**：任务按街道 → 建筑 → 车道 → 人行道 → 管线的顺序排队，逐一检查；
   被拒绝的件会尝试其他方案；缺口会被修补；并写出网络报告。

### 健壮性

- `diag::Guard` / `DIAG_SCOPE` 用 SEH 和 C++ 异常处理器包裹有风险的调用。故障会连同模块 + 偏移以及当时在运行内容的面包屑一起记入日志，
  模组会关闭该功能，而不是让游戏崩掉。
- ImGui 断言被强制写成日志行（`src/imgui_assert.h`）。
- `build\dinput8.map` 可把日志中的偏移转换成函数名。

---

## 数据来源

模组**不包含任何游戏文件**。一切都在运行时从你的安装目录读取：

| 数据 | 来源 |
|---|---|
| 建筑：尺寸、入口、连接、工人、容量、消耗、产出、风格 | `media_soviet/buildings_types/*.ini`、`*.bbox`；DLC：`media_soviet/dlc*/buildings/<id>/building.ini` |
| 建筑图标 | `media_soviet/editor/tool_<id>.png`，DLC `imagegui.png` |
| 建筑、车辆、国家、资源的名称 | `media_soviet/soviet<Language>.btf`（游戏自带的翻译） |
| 车辆：容量、速度、价格、年代、国家、图片 | `media_soviet/{vehicles,trains,helicopters,airplanes}/<id>/script.ini`、`preview.dds` |
| 供暖 / 供电负荷、服务半径、拒绝代码 | 通过逆向工程 `SOVIET64.exe` 得到（记录在 `docs/` 中） |
| 地形、现有对象、建造状态、价格 | 从引擎和游戏状态实时读取 |

关于游戏的一切发现都记录在 [docs/](docs/README.md) 中，每条事实都标注了来源（files / game / code / unverified）：
规则见 `mechanics.md`，exe 地址见 `internals.md`，另有所有建筑和负荷的生成表以及开发路线图。

---

## 翻译

- 代码用俄语书写每条界面字符串，并包裹在 `T("…")` 中。俄语文本就是键。
- `tools/lang/strings.json` 保存每个键及其英文文本。`tools/lang/<code>.json` 保存其他语言，
  `tools/lang/names_ar.json` 保存游戏对象的阿拉伯语名称，因为游戏没有阿拉伯语文件。
- 建筑和车辆的名称来自游戏自己所选语言的 `.btf` 文件。如果那里缺少某个名称，则使用英文名称。
- 阿拉伯语由模组进行字形变换（连写字形、lam-alef）并调整为从右到左的顺序，因为 ImGui 只能从左到右绘制文本。
- 字体为 Segoe UI，并合并了 Tahoma 和 Microsoft YaHei。字形按需加载，因此中文和阿拉伯文无需庞大的字体图集即可工作。

添加或修改字符串的方法：

```bat
python tools\lang_extract.py      :: 从 src\ 收集键到 tools\lang\strings.json
rem   在 tools\lang\*.json 中添加英文文本和翻译
python tools\lang_check.py        :: 每个键都存在、%d/%s 顺序一致、##id 和 \n 一致
python tools\gen_lang.py          :: 写出 src\lang_data.inl
build.bat
```

---

## 从源码构建

要求：Windows、带有“C++ x64”工作负载的 Visual Studio 或 Build Tools、git，以及用于翻译工具的 Python 3。

```bat
git clone git@github.com:Jaroslawczyk/SovietRepubPlanner.git DistrictPlanner
cd DistrictPlanner
build.bat
```

`build.bat` 通过 `vswhere` 找到 Visual Studio。首次运行时，它会把 Dear ImGui 克隆到 `third_party\imgui`，
固定在一个经过测试的提交上。输出：`build\dinput8.dll` 和 `build\dinput8.map`。把 DLL 复制到 `SOVIET64.exe` 旁边。

离线测试工具（无需游戏）：`tools\plan_test.bat` 和 `tools\park_test.bat` 使用桩引擎编译规划器，并把方案渲染成 PNG。

---

## 调试与测试标志

日志是 `SOVIET64.exe` 旁边的 `DistrictPlanner.log`。放在 exe 旁边的标志文件会被模组读取一次后删除：

| 文件 | 内容 | 效果 |
|---|---|---|
| `DistrictPlanner.selftest` | `1` 普通，`3` 密集，`4` 村庄，`5` 带环路的自由轮廓 | 在相机附近的空旷平地上规划一个测试街区 |
| `DistrictPlanner.instant` | — | 建造当前方案 |
| `DistrictPlanner.netreport` | `x z r` | 把某点周围实际连通的情况写入 `DistrictPlanner.report.txt` |
| `DistrictPlanner.uitest` | `set`、`inf`、`tr …`、`park`、`off` | 打开或关闭窗口（用于截图） |
| `DistrictPlanner.lang` | `en`、`de`、`zh` … | 切换界面语言 |
| `DistrictPlanner.hide` | — | 隐藏覆盖层，便于干净截图 |
| `DistrictPlanner.goto` / `.lookat` | `x z` | 移动相机 |
| `DistrictPlanner.stamptest` | `kind idx [x z angle]` | 放置一个预设组合（1 街区，2 公园，3 工业） |
| `DistrictPlanner.tool` | `<tool name>` | 选择一个游戏工具并记录其 start/update/commit 调用（用于逆向工程） |
| `DistrictPlanner.trban` | `x z from to 0\|1 [who]` | 禁止或允许路口转向（角度单位为度；who：`0x10000` 电车，`0x20000` 火车） |
| `DistrictPlanner.trcross` | `x z mode` | 路口模式：0 无标志，1 主路，2 红绿灯 |
| `DistrictPlanner.trsig` | `x z dx dz 0\|1` | 在带轨道的道路上放置或移除火车和电车信号机 |
| `DistrictPlanner.trfuel` | `1` / `0` | 给所有轨道车辆加满油 / 只写入日志 |

`tools\launch.ps1 -Restart` 启动游戏，并在约一分钟内进入最近的存档。`tools\shot.ps1` 对游戏窗口截图。
`tools\*test.ps1` 是一条命令即可运行的游戏内测试。

---

## 局限

- Windows、DirectX 11、64 位；仅在游戏版本 1.1.1.13、26898154 和 26953348 上可建造（规划在任何版本上都可用）。
- 即时建造运行期间，游戏窗口必须位于前台。游戏不会在后台更新世界。
- 在非常密集的布局中，个别街道段、人行道或变电站可能保持未连接。面板和网络报告会用红色显示这些缺口。
- 翻译由机器辅助完成，游戏术语取自游戏自己的语言文件。较长的、自动换行的阿拉伯语提示可能从错误的一端换行。
- 本模组与游戏开发商没有关联。游戏更新可能使其失效，直到添加新的地址表为止。

---

## 支持本项目

本模组免费，并将一直免费。如果它为你节省了时间，自愿捐赠能帮助我在游戏更新后继续维护它。捐赠不会解锁额外功能。 在 GitHub 上提交错误报告同样很有价值。

- [GitHub Sponsors](https://github.com/sponsors/Jaroslawczyk)
- [Ko-fi](https://ko-fi.com/jaroslaw_moder)
- [Buy Me a Coffee](https://www.buymeacoffee.com/jaroslaw_moder)
- [Patreon](https://www.patreon.com/c/Jaroslaw_moder)
- [DonationAlerts](https://www.donationalerts.com/r/jaroslaw_moder)

---

## 许可证与免责声明

- **Dear ImGui** — MIT 许可证，© Omar Cornut。它在构建时下载，不属于本仓库。
- 字体（Segoe UI、Tahoma、Microsoft YaHei）从你的 Windows 安装中加载，不随模组分发。
- 本模组不包含任何游戏文件。*Workers & Resources: Soviet Republic* 的版权归 3Division 所有。
  本项目与 3Division 没有关联，也未获其认可。
- 使用风险自负，请务必备份你的存档。
