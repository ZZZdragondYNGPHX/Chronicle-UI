# Modern UI v2.0 for Dwarf Fortress

面向 Steam Dwarf Fortress `v53.17` / DFHack `53.17-r1`（`ABI=2`）的现代界面全接管 MOD。从标题页、读档、选址、七矮人出发整备到要塞日常经营全流程替换原版界面，提供纯净离屏世界地形画布、RimWorld / Prison Architect 风格底部行动坞、中文术语词表与拼音检索、双主题与多分辨率缩放。所有游戏数据读写严格在 DFHack 模拟线程完成，SDL 渲染线程只消费只读快照并提交命令。

## 核心模块总览（M1–M10）

- **全屏接管与纯净地形画布（`TakeoverScope::Fortress`）**：拦截原版界面瓦片与指针状态，保留无原版遮挡的纯世界地形离屏画布；支持全屏键鼠相机平移/缩放/Z 层翻页、点选单位与建筑、模拟倍速与现代 ESC 进退档系统菜单。
- **M1 顶部生存状态条与警报流**：实时显示人口、食物、饮品、木材、燃料、床位、伤员、情绪压迫与可定位事件警报，内置全局设置抽屉（主题、缩放、术语模式与热键录制）。
- **M2 劳动分配矩阵**：支持 82 项工种标准/专家双视图、工作组（Work Details）成员与模式编辑、儿童家务开关与 `autolabor` 冲突保护。
- **M3 生产工单管理**：支持工单排序、数量与循环周期、车间绑定、暂停/恢复、复制、重检、删除及常用补货模板。
- **M4 军事小队与排班**：支持本要塞军团排班切换、12 月份日程涂刷与缺口装备一键补造（自动扣减在途同款工单）。
- **M5 空间叠加层**：高亮储藏区、活动区域、医院补给、跨 Z 层供需连线与孤立储藏区定位。
- **M6 底部挖掘、地形与建造蓝图坞**：涵盖 25 种挖掘/平滑/雕琢/砍伐/采摘/轨道雕凿/交通权重/物品标记工具、选材弹窗与建筑蓝图放置、机关拉杆/压力板连线工作台及矿车货运路线管理。
- **M7 储藏区、活动区域、场所与防区**：支持框选绘制/擦除储藏区（17 类开关、品质与容器配额、双向 Give/Take 链接）、活动区域与医院/神殿/酒馆/图书馆/行会场所绑定、牧场动物与兵营小队配置、三维防区涂刷与紧急限行。
- **M8 实体深度检视与全局库存/厨房/石材**：支持单位深度检视（属性/技能/伤病/情绪/装备/昵称/驱逐/屠宰/阉割）、建筑与车间队列/工人档位/农田四季种植配置、全局库存分组批量操作、厨房食材许可与经济石材保护。
- **M9 贵族内政、商贸易物、外交请愿、世界远征、司法地牢、神器与日志**：
  - 贵族职位任命/更换（严格校验资格、种姓/种族与替代标记）与账房总管精度档位；
  - 贸易站标志、递归安全搬运标记、商队以物易物/赠礼/扣押（含单次到访独立令牌防跨批次误赠、毫克级载重与模糊估价一致）；
  - 外交联络官进口优先级（`0..4`）与会谈结束、访客居留/入籍/神殿/行会请愿审批；
  - 世界地图军团远征派遣（劫掠/突袭/索贡/寻回神器，校验地表出口连通性）与离图前取消；
  - 司法地牢容量、证人审讯排程与嫌疑人宣判定罪；
  - 本地传世神器展示台陈列绑定与多行续接战报日志检索定位。
- **M10 标题、进退档、选址与七矮人出发准备流（`TakeoverScope::SystemLifecycle`）**：
  - 全屏现代标题主页（存档时间线与存档卡检索载入、既有世界列表进入、创建新世界/模组/原生设置透传入口、现代界面设置与退出）；
  - 读档/存盘/世界展开现代进度卡片与游戏模式选择（要塞/冒险者/编年史）；
  - 交互式世界地形选址地图（点击/拖拽选点、气候与警告徽章、出发地块 `1×1..16×16` 调节与母国文明选择）；
  - 七矮人出发整备工作台（快速启程或自定义七矮人姓名与 10 点技能分配、补给采购清单、随行牲畜采购与精确预算扣减、要塞/远征队命名与预设档案应用）。

## 热键与 CLI 配置

| 动作 | CLI action | 默认热键 |
| --- | --- | --- |
| HUD 显隐 | `toggle_hud` | `F10` |
| 中文术语/原文切换 | `toggle_glossary` | `F9` |
| 劳动矩阵（M2） | `toggle_labor` | `Ctrl+1` |
| 生产工单（M3） | `toggle_orders` | `Ctrl+2` |
| 军事军团（M4） | `toggle_military` | `Ctrl+3` |
| 空间叠加层（M5） | `toggle_overlay` | `Ctrl+4` |

在 DFHack 控制台执行：

```text
modern-ui status --json
modern-ui legacy-passthrough on
modern-ui legacy-passthrough off
modern-ui hotkey toggle_labor Alt+L
modern-ui hotkey toggle_overlay none
modern-ui hotkey reset
modern-ui theme slate
modern-ui lang auto
modern-ui glossary lookup
modern-ui scale 1.25
modern-ui disable
modern-ui enable
```

- `modern-ui lang <auto|zh_CN|en_US>`（或在设置抽屉切换“界面语言”）可实时切换中英双语界面；`auto` 会在检测到 DFCN 或中文系统环境时默认使用简体中文，否则使用纯英文界面与游戏原文。
- `modern-ui legacy-passthrough <on|off>`（或在 M10 标题/选址/出发页点击“原版界面”）可在不卸载插件的前提下随时临时切回原版 DF 界面。
- 热键接受 `F1`–`F12` 或带 `Ctrl`/`Alt` 的单个英文字母/数字，可组合 `Shift`；`none` 解绑，配置文件中用 `""` 解绑。拒绝重复绑定、无 `Ctrl`/`Alt` 的字母数字、`Escape`、`Super`/`Win`，以及含 `Shift+F1/F5/F6/F8` 的全部组合（保留给 DFCN 汉化）。配置保存于游戏目录 `dfhack-config/modern-ui.json`。
- 与汉化资产严格解耦：自动只读挂载 DFCN 创意工坊项目 `3811193379` 词库、模板规则与字体资源，支持复合词/品质标记/工单短语动态解析，不修改也不附带任何 DFCN 文件。
- Windows 使用 DFCN core ABI 4 时，全屏接管会临时暂停 DFCN 的原版译文覆盖层，避免菜单叠字；返回原版界面或关闭 Modern UI 后恢复此前启用的译文。现代界面的词库和字体仍正常使用。

## 安装与卸载

先关闭游戏并安装匹配的 DFHack `53.17-r1`。选择 `linux-x86_64` 或 `windows-x64` 发布包解压后执行脚本；`SHA256SUMS` 列出包内文件校验和（Linux 可执行 `sha256sum -c SHA256SUMS`）。

Linux（独立 DFHack Steam 应用）：

```bash
bash ./install_mod.sh --install \
  --game-dir "$HOME/.local/share/Steam/steamapps/common/Dwarf Fortress" \
  --dfhack-dir "$HOME/.local/share/Steam/steamapps/common/DFHack"
bash ./install_mod.sh --status
bash ./install_mod.sh --uninstall
```

Windows PowerShell（DFHack 集成在游戏目录）：

```powershell
.\install_mod.ps1 -Install -GameDir 'D:\SteamLibrary\steamapps\common\Dwarf Fortress' -DFHackDir 'D:\SteamLibrary\steamapps\common\Dwarf Fortress'
.\install_mod.ps1 -Status -GameDir 'D:\SteamLibrary\steamapps\common\Dwarf Fortress' -DFHackDir 'D:\SteamLibrary\steamapps\common\Dwarf Fortress'
.\install_mod.ps1 -Uninstall -GameDir 'D:\SteamLibrary\steamapps\common\Dwarf Fortress' -DFHackDir 'D:\SteamLibrary\steamapps\common\Dwarf Fortress'
```

对自定义目录，每次操作都传入相同的 `GameDir`/`DFHackDir`；Windows 两个目录须在同一盘符。源码安装使用 `scripts/install_mod.sh --build-dir <构建目录>` 或 `scripts/install_mod.ps1 -BuildDir <构建目录>`。安装与卸载后均需重启游戏；卸载保留 `dfhack-config/modern-ui.json`，只清理本 MOD 文件与空目录。

手动部署：将插件复制到 DFHack 根目录下的 `hack/plugins/modern-ui.plug.so`（Windows 为 `.plug.dll`）；将垫片复制到 `hack/libdfhooks_modern_ui.so`（Windows 为 `hack/dfhooks_modern_ui.dll`）；词表放到游戏目录 `data/modern-ui/i18n/zh_CN_glossary.json`。游戏根目录 `dfhooks_modern_ui.ini` 仅写垫片相对游戏目录的路径及换行（如 `hack/libdfhooks_modern_ui.so` 或 `hack/dfhooks_modern_ui.dll`，分离安装改为 `../DFHack/hack/...`，Windows 使用正斜杠）。垫片须放在 `hack/` 子目录避免重复加载。

## 源码编译与双端发布

需要 CMake 3.20+、C++20 编译器、Python 3、fmt 头文件、SDL2、FreeType，以及匹配平台与 ABI 的 DFHack 源码/生成头文件与库。若未生成结构头文件，先执行 `scripts/generate_df_headers.sh`。

Linux x86_64：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DDFHACK_RUNTIME_DIR="$HOME/.local/share/Steam/steamapps/common/DFHack/hack"
cmake --build build -j4
ctest --test-dir build --output-on-failure
bash scripts/package_release.sh --platform linux-x86_64 --build-dir build --out-dir dist
```

Windows x64：使用 Visual Studio 2022 的 **MSVC x64** 工具链。DFHack `53.17-r1` 的虚函数钩子无法识别 clang-cl 生成的跳板；旧交叉构建包虽能通过静态 PE 检查，加载时仍会中止。请使用原生 MSVC 构建。

在 x64 Native Tools Command Prompt 的 PowerShell 中执行。先准备匹配的 DFHack 结构头文件、Dear ImGui `v1.91.9b`、fmt `12.2.0`、SDL2 开发包及 FreeType（静态库使用 `/MD`）。下面假定依赖安装在 `reference/win-deps`：

```powershell
$gameDir = 'D:/SteamLibrary/steamapps/common/Dwarf Fortress'
$hackDir = 'D:/SteamLibrary/steamapps/common/DFHack/hack'
python scripts/generate_windows_import_libs.py --runtime-dir $hackDir --out-dir reference/import-libs
cmake -S . -B build-win -G 'Visual Studio 17 2022' -A x64 `
  "-DDFHACK_RUNTIME_DIR=$hackDir" `
  "-DMODERN_UI_RUNTIME_DLL_DIRS=$gameDir" `
  "-DDFHACK_LIBRARY=$PWD/reference/import-libs/dfhack.lib" `
  "-DDFHACK_LUA_LIBRARY=$PWD/reference/import-libs/lua53.lib" `
  "-DCMAKE_PREFIX_PATH=$PWD/reference/win-deps/SDL2;$PWD/reference/win-deps/freetype" `
  "-DMODERN_UI_FMT_INCLUDE_DIR=$PWD/reference/win-deps/fmt/include"
cmake --build build-win --config Release --parallel 4
Copy-Item "$gameDir/SDL2.dll" build-win/SDL2.dll
# 坐标回归使用与 Linux 相同的 DejaVu Sans；无需安装到系统字体目录。
$env:MODERN_UI_TEST_LATIN_FONT = 'C:/path/to/DejaVuSans.ttf'
ctest --test-dir build-win -C Release --output-on-failure
.\scripts\install_mod.ps1 -Install -BuildDir build-win -GameDir $gameDir -DFHackDir (Split-Path $hackDir)
```

- Windows 构建会在独立子进程中实际加载插件并检查构造器与 ABI；失败或超过 30 秒即终止构建，不弹出阻塞式 CRT 错误对话框。分离安装时用 `MODERN_UI_RUNTIME_DLL_DIRS` 指定游戏的 SDL2 所在目录。
- `scripts/package_release.sh` 固定文件顺序、时间戳、权限与压缩参数，双端发布包 `dist/modern-ui-linux-x86_64.tar.gz` 与 `dist/modern-ui-windows-x64.zip` 均字节级可复现。
- Linux 插件使用基线符号适配器，所需 `GLIBC`/`GLIBCXX`/`CXXABI` 版本不高于官方 `libdfhack.so`（`<= GLIBC 2.34 / GLIBCXX 3.4.30`）。Windows 原生 MSVC 构建已在 DF `53.17` / DFHack `53.17-r1` 上验证启动和基本菜单操作，并通过值边界与前端回归测试；不代表长期要塞游玩验证。

## DFHack MCP

`tools/dfhack-mcp/server.py` 是仅依赖 Python 标准库的专用 MCP 服务，通过本机 DFHack RPC 获取状态、检查界面和执行命令。Codex CLI 可注册：

```text
codex mcp add dfhack-gameplay --env PYTHONUTF8=1 -- python -u /absolute/path/to/tools/dfhack-mcp/server.py
```

Windows 使用实际的 `python.exe` 和脚本绝对路径。也可用 `python tools/dfhack-mcp/call_tool.py dfhack_status` 独立验证 MCP 初始化与调用；`list` 列出工具，`--arguments args.json` 传入 UTF-8 JSON 参数。游戏需已启动并启用本机 DFHack RPC。

可见窗口游玩可使用 `dfhack_launch`（`game_dir` 为游戏目录）、`dfhack_input` 和 `dfhack_capture`，无需桌面自动化。输入经 DFHack RPC 进入 Modern UI 的 SDL 队列；`action` 支持 `move`、`down`、`up`、`keydown`、`keyup`、`text`、`wheel`，`values` 为字符串参数数组。例如 `down` 使用 `["200","100","1"]`（坐标与 SDL 鼠标按钮），`keydown` 使用 `["Escape"]`，`keyup` 释放按键。文本每次最多 31 个 UTF-8 字节。截图 `path` 使用尚不存在的绝对 PNG 路径，读取游戏渲染目标，不读取桌面；截图发生在外部 `SDL_RenderPresent` 覆盖层之前，因此不能凭此证明原版 DFCN 后绘制译文的显示效果。窗口模式遵循游戏自身 `prefs/init.txt` 的 `WINDOWED` 设置。

## 第三方许可声明

本软件包含 Dear ImGui 与 {fmt}，适用下述 MIT License：

```text
The MIT License (MIT)

Copyright (c) 2014-2025 Omar Cornut

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

Copyright (c) 2012 - present, Victor Zverovich and {fmt} contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
DEALINGS IN THE SOFTWARE.
```

Windows 发布包静态包含 FreeType 2.13.3，使用 FreeType Project License (FTL)。本软件部分基于 FreeType Team 的工作。

Portions of this software are copyright © 2024 The FreeType Project (www.freetype.org). All rights reserved.
