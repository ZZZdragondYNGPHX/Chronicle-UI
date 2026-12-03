# Chronicle UI（《编年史界面》）—《矮人要塞》界面重制设计文档

> **适用基线**：Steam 版 `Dwarf Fortress v0.53.17` + `DFHack 53.17-r1`（开发与验证环境：CachyOS Linux x86_64，架构天然兼容 Windows x64 / Steam Deck）  
> **核心目标**：在 **100% 保留原版模拟深度、数值规则与存档兼容性** 的前提下，以 *RimWorld* 与 *Prison Architect* 级别的信息架构、视觉清晰度、因果诊断反馈和直接操纵体验，系统性重塑《矮人要塞》的前端交互。

---

## 一、设计理念与交互原则（Design Philosophy）

### 1.1 原版 Steam 界面的三层结构性瓶颈
通过对本机游戏渲染层源码（`g_src/`）与界面资产（`data/vanilla/vanilla_interface/`）的拆解，原版 Steam UI 的痛点并非“贴图不够精致”，而是源于三层底层架构约束：
1. **点阵网格束缚（Tile-Grid Lock-in）**：原版 UI 乃至 DFHack 内置 `gui.lua` 组件均建立在固定瓦片网格（如 `8×12` 界面格，`graphics_interface.txt` 中连一个面板圆角边框都由 `4×3` 个独立瓦片拼接而成）之上，无法实现现代比例字体排版、像素级紧凑表格、平滑进度条与矢量曲线。
2. **深层嵌套与上下文丢失（Modal Menu Maze）**：管理职责、工单条件、军团换装与储藏区联动分散在多级全屏/半屏遮挡弹窗中；玩家在配置规则时看不见地图空间关系，也无法在一屏内横向对比全局数据。
3. **只报结果、不报根因（Opaque Failure States）**：工单静默卡死、士兵迟迟不换装、储藏区配置失误不再收货、上百名矮人中有人濒临精神崩溃——原版只呈现离散状态，玩家必须跨四五个菜单手动排查原因。

### 1.2 四大核心设计支柱
1. **原版模拟内核零侵入（Simulation Purity & Save Safety）**
   - 绝不修改《矮人要塞》底层的寻路、心情检定、战斗结算、工单调度或存档序列化格式。
   - 所有 UI 写操作均严格映射为原版内存结构（`df-structures`）的合法状态变更并遵循原版派生重算规则；玩家随时可在同一存档中开关本 MOD 或切回原版面板，杜绝坏档风险。
2. **双层态势信息架构（Dual-Layer Colony IA）**
   - 借鉴 *RimWorld* 与 *Prison Architect* 的经典分工：**常驻轻量态势外壳（HUD Shell）** 负责“一秒扫视全局健康度与危机警报”，**按需展开的工作台与底部检查卡（Contextual Inspector & Matrix）** 负责“一屏完成批量决策”，告别遮挡全屏的层叠弹窗。
3. **二维矩阵与涂刷式直接操纵（Matrix & Brush Manipulation）**
   - 将一对多关系全面拉平为可排序、可筛选、可左键拖拽涂刷的二维矩阵（*RimWorld* `Work Tab` 矮人×工种矩阵、*Prison Architect* `Regime` 军团×12个月排班网格、士兵×装备槽位矩阵），大幅降低重复点击负担。
4. **因果诊断优先与原生高清中文排版（Diagnostics First & Native Vector CJK）**
   - 每个核心管理视图内置“阻塞原因直接提示”（如缺何种原料、哪个车间设了技能门槛、哪条物流链断了上游）。
   - 采用矢量几何批次与 FreeType 动态字形图集，原生支持高清中英文混排、中文输入法（IME）实时拼音/汉字检索，以及 1080p / 1440p / 4K / Steam Deck 多分辨率自适应缩放。

---

## 二、功能规划与核心视图蓝图（Feature Planning）

以下五大核心模块的字段映射均已对照本地部署的 `df-structures`（`DFHack 53.17-r1`，含 **3,329 个具名类型定义与 182 个全局对象**，共 3,511 项 XML 定义）及 DFHack 模块源码逐项核实。

### 1. 全局态势 HUD 外壳与警报信封栈（HUD Shell & Alert Letters）
*对标：RimWorld 顶栏资源/情绪条 + 右侧彩色折叠信封栈 + 左下实体速查卡*

| 子模块 | 核心功能与交互设计 | 底层 DF 数据源映射（`df::global::*`） |
| :--- | :--- | :--- |
| **顶栏生存态势条** | 单行紧凑展示：总人口（市民/儿童/访客/宠物）、**四段式群体压力分布色条**（崩溃红/高压橙/平稳灰/愉悦绿，点击直接筛选高压矮人）、核心生存物资（酒水/食物/种子/木炭燃料/空床位/待诊伤员）、当前季节日历进度条、FPS 与倍速/暂停控制。 | `world.units.active`、`plotinfo`、`unit.status.current_soul.personality.stress`（模拟线程节流聚合快照） |
| **右侧警报信封栈** | 替代原版易被忽略的零散图标：按严重度分为 **红色危机**（入侵/狂暴/死亡/奇异情绪倒计时）、**琥珀警告**（断酒/工单取消/孤立储藏区/重伤）、**灰蓝通知**（商队抵达/移民波次/传世神器）。短时间内相同 `report.type` 自动合并显示 `×N`；**左键点击跨 Z 层平滑定位至 `report.pos`**，右键静默消隐（仅标记 UI 已读，不破坏原版 `reports` 历史）。 | `world.status.announcements`、`world.status.reports`、`world.status.popups`、`report.pos`、`report.repeat_count` |
| **左下实体速查卡** | 鼠标点选地图上的矮人、工作坊或储藏区时，在左下角弹出无遮挡紧凑卡片（*RimWorld* Pawn Card 风格）：矮人卡直显当前任务、生理/心理需求条、最高三项技能、最近三条核心思绪及「跟随 / 查看详情 / 调整职责」快捷按钮。 | `cursor` / 视口命中反查 `unit`、`building`、`unit.job.current_job` |
| **底栏指令坞** | 居中紧凑排列核心入口：`建造`、`区域与储藏`、`职责矩阵`、`生产工单`、`军团防务`、`人口档案`、`世界与外交`，附清晰热键角标与异常待办红点。 | 触发本 MOD 现代工作台面板或桥接 `ui_sidebar_mode` |

---

### 2. 矮人职责矩阵与人口工作台（RimWorld-Style Work Tab）
*对标：RimWorld Work Tab 技能热力矩阵 + Dwarf Therapist 高密度批处理*

- **痛点与原版派生机制约束**：Steam v50+ 引入了 `Work Details`（劳动组 `plotinfo.labor_info.work_details`），原版与 DFHack 在成员或组规则变动后会调用 `Units::setAutomaticProfessions(unit)` 根据劳动组重算 `unit.status.labors`，直接裸写被劳动组托管的 `unit.status.labors` 槽位会在下次重算时被清除；同时 `unit_labor` 静态数组长度虽为 94，但其中包含 12 个保留空槽（`UNUSED_13` 及 `UNUSED_20..UNUSED_30`），实际有效工种为 **82 项**。
- **核心功能**：
  1. **遵循原版持久化的双视图架构**：
     - **标准模式（劳动组矩阵）**：行=本要塞市民，列=`plotinfo.labor_info.work_details`，直观显示组模式（`EverybodyDoesThis` / `NobodyDoesThis` / `OnlySelectedDoesThis`），支持左键拖拽批量增删 `assigned_units`；单人/多人成员变更后对受影响市民调用 `Units::setAutomaticProfessions(u)`，组模式或工种范围变更后遍历全体本要塞市民逐人调用 `Units::setAutomaticProfessions(u)` 同步生效。
     - **专家模式（82 项有效精细工种矩阵）**：过滤全部 `UNUSED_*` 保留槽，按行业折叠展开 82 项有效工种；鉴于原版在不关闭 `automatic_professions_disabled` 时 `Units::setAutomaticProfessions(u)` 会按 `work_details` 重算传入市民的 `unit.status.labors`（直接裸写 `unit.status.labors` 仅属临时派生状态，重算即丢失），专家模式的全部持久化编辑统一通过维护/自动拆分 `plotinfo.labor_info.work_details` 条目并对受影响（拆分/改组范围时为全体）市民逐个调用 `Units::setAutomaticProfessions(u)` 落地，确保与原版规则及存档重载 100% 一致。
  2. **视觉多重编码**：单元格底色采用低饱和度技能等级热力色阶（无经验透明 -> 熟练浅青 -> 大师琥珀 -> 传奇亮金），叠加启用勾选态；矮人行首固定显示昵称、职业、压力迷你色条、服役/伤病/搬运中图标。
  3. **大规模人口掌控**：基于虚拟滚动（`ImGuiListClipper`）承载数百名矮人；列头点击按对应技能等级或空闲状态排序，支持按移民波次、高压人群、空闲人口一键过滤。

---

### 3. 集中式生产工单看板与车间流水线（Work Orders & Bills）
*对标：RimWorld Workbench Bills（Do until X / 暂停恢复阈值）+ 现代看板诊断*

- **痛点解决**：原版工单条件编辑器充斥抽象比较符与多级子窗口，工单因缺料、未任命管理员或车间限制卡住时缺乏直观反馈，且调整工单优先级极其繁琐。
- **核心功能**：
  1. **状态药丸与流水线总览**：一屏展示 `world.manager_orders.all` 的执行进度（`已完成 / amount_total`）、周期标签及五态药丸（`未验证［需管理员办公室］` / `执行中` / `等待前置条件` / `原料缺口` / `已完成`）。
  2. **RimWorld 式快捷模板与自然语言条件**：新建工单时直接提供高频预设——「制作 N 件」「维持可用库存 ≥ X 件」，底层自动生成合法的 `manager_order_condition_item` 与频率参数；既有复杂条件与 `order_conditions` 前置依赖链直接渲染为可读中文短句与缩进树。
  3. **阻塞根因实时诊断**：自动比对工单所需反应/原料与当前可用库存及同类工作坊 `workshop_profile`（如 `min_level` 技能门槛过高、`permitted_workers` 无人匹配、`block_general_orders` 开启），直接在工单行右侧标出具体卡点。
  4. **拖拽重排与即时检索**：支持鼠标拖拽调整工单队列顺序，支持中英文/拼音子串即时搜索物品与反应配方。

---

### 4. 军团指挥、12 月排班网格与装备诊断（Squads, Regime & Loadouts）
*对标：Prison Architect Regime 时间块涂刷矩阵 + RimWorld Assign 装备策略表*

- **痛点与归属边界**：`world.squads.all` 包含整个世界所有文明的军团，必须严格按 **`squad->entity_id == plotinfo->group_id`**（并与当前要塞实体 `historical_entity::find(plotinfo->group_id)->squads` 对齐）过滤本要塞可控军团，严禁展示或误改外部文明军团。
- **核心功能**：
  1. **Prison Architect 式 12 月排班涂刷网格**：横轴为矮人历 12 个月（按春/夏/秋/冬四色分组并高亮当前月），纵轴为本要塞军团；选择画笔（`全员训练` / `轮班驻守 min_count` / `巡逻` / `自由休整`）后左键拖拽即可涂刷全年防务排班（`squad.schedule.routine`），防务空窗期一目了然。
  2. **士兵×装备槽位三色诊断矩阵**：按武器、盾牌、头盔、胸甲、护手、护腿、战靴、箭袋/水壶列出每位队员的 `squad_position.equipment.uniform` 状态：
     - **绿色（已就绪）**：已穿戴在身且符合制服规范；
     - **琥珀（调配中）**：`assigned` 已绑定具体物品但尚未穿戴（悬停显示物品所在坐标及矮人当前任务）；
     - **红色（缺口/冲突）**：库中无合格装备或与便服替换标志（`uniform_flags`）冲突，右侧提供**「一键补造缺口装备」**按钮，自动按缺口数量向 `manager_orders` 追加对应锻造工单。

---

### 5. 空间区域、储藏区与物流连线图层（Spatial Overlays & Flow Graph）
*对标：Prison Architect 房间完备度叠层 + 储藏区供应链可视化拓扑*

- **核心功能**：
  1. **可切换空间态势图层（基于当前 `window_z`）**：
     - **储藏区图层**：半透明色块标识储藏区大类，顶部悬浮胶囊显示「格位占用率 + 桶/箱/手推车使用数」（读取 `world.buildings.other.STOCKPILE` 中的 `building_stockpilest`）。
     - **功能房间与医院物资完备度图层**：高亮卧室、餐厅、酒馆、神殿、医院、兵营边界（读取 `building_civzonest`）；针对医院区域，床位/手术台/牵引床统计自区域内关联建筑（`contained_buildings`），缝合线、布料、夹板、石膏粉与桶的目标配额与已存数量则关联查询所属 `abstract_building_hospitalst.contents`，在地图上直接给出缺料气泡提示。
  2. **动态物流矢量连线（Supply Flow Lines）**：
     - 选中或悬停任一工作坊、储藏区或货运站点时，实时绘制带流向箭头的平滑贝塞尔曲线：**冷色流入线**（`take_from_pile` / `take_from_workshop`、关联货运站点 `linked_stops` 以及轨道站 `building_trapst` 开启 `use_dump` 按 `dump_x_shift/y_shift` 指向本堆的矿车倾倒输入）与 **暖色流出线**（`give_to_pile` / `give_to_workshop` 及矿车装货输出）。
     - 对端位于其他楼层时，在连接点渲染可点击的 `Z+2` / `Z-1` 徽章，点击即刻切层聚焦对端建筑。
     - **精准孤立链接告警**：仅当储藏区开启了 `stockpile_flag.use_links_only`，且同时满足 **`take_from_pile` 为空、`take_from_workshop` 为空、遍历 `linked_stops` 各站点的 `stop->stockpiles` 均不存在 `link->building_id == stockpile->id && link->mode.bits.give` 的向本堆供货记录、且附近无轨道站通过 `use_dump` + `dump_x_shift/y_shift` 落点覆盖本储藏区** 时，才标红告警“孤立仅链接储藏区”，杜绝误报量子矿车卸货堆或漏报仅对外取货堆。

---

## 三、技术路线探索与可行性实证分析（Feasibility Analysis）

我们已在当前 CachyOS 环境中对真实游戏二进制（`dwarfort v0.53.17` + `DFHack 53.17-r1`）完成了源码级时序审计与无头沙箱探针实测（结果保存在 [poc_results.json](/home/henry/Projects/Games/Dwarf%20Fortress/poc/poc_results.json)）。

### 3.1 五条候选技术路线横向对比

| 评估维度 | 路线 A：纯原版 Raw / 贴图替换 | 路线 B：纯 DFHack Lua `gui` + `overlay` | 路线 C：DFHack C++ 插件 + Lua `gui` | **路线 D（推荐）：DFHack C++ 插件数据层 + 进程内 SDL2 像素级矢量 UI 层** | 路线 E：进程外独立窗口 / Web（经 RPC 5000） |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **渲染精度上限** | 仅改固定瓦片贴图 | 受限于 `gps` 字符网格（如 `128×64` 格） | 同左，仍受困于字符格 | **原生逻辑/物理像素分辨率（矢量几何、圆角、平滑曲线、任意缩放）** | 原生像素分辨率，但脱离主游戏窗口 |
| **高清中文与 IME** | 不支持 | 不支持（受 CP437 / 瓦片字体限制） | 不支持 | **原生支持（FreeType 动态字形 + SDL2 `SDL_TEXTINPUT` 中文输入法）** | 支持，但窗口焦点频繁切换割裂 |
| **地图空间连线叠层** | 无法实现 | 仅能拼粗糙字符框，无跨格斜线/曲线 | 同左 | **支持（基于 `viewport_zoom_factor` 精确投影 + 抗锯齿连线）** | **无法直接绘制在游戏主地图视口上** |
| **高频大规模数据架构** | 无逻辑开销 | 每帧 Lua 全量遍历易触发 GC 与帧率抖动 | C++ 聚合快，但网格重绘受限 | **模拟线程 C++ 增量快照原子发布 + 渲染线程只读 `ImGuiListClipper` 虚拟列表** | RPC 序列化开销高（实测 Lua RPC 约 `19~20 ms`/次） |
| **跨平台兼容** | 全平台 | 全平台 | Linux / Windows 需随 DFHack 编译 | **Linux / Steam Deck / Windows 统一走 `SDL_Renderer`，无需维护多套图形 API 后端** | 全平台，但玩家端体验割裂 |
| **综合结论** | 仅可做辅助图标美化 | 适合轻量小工具，撑不起现代化重制 | 前端上限不足，淘汰 | **唯一同时满足视觉上限、空间融合、架构吞吐与原版安全的主路线** | 定位为 AI 开发调试与自动化巡检底座（`dfhack-dev` MCP） |

### 3.2 关键底层机制与本机 PoC 实证边界

1. **动态链接符号作用域实证（决定插件形态）**
   - **实测发现**：`g_src/dfhooks.cpp:45` 通过 `dlopen("./libdfhooks.so", RTLD_LAZY)` 加载钩子链，默认处于 **`RTLD_LOCAL` 局部符号作用域**。探针 [sdl_render_probe.cpp](/home/henry/Projects/Games/Dwarf%20Fortress/poc/sdl_render_probe.cpp) 实测确认：外部独立预加载库用 `dlsym(RTLD_DEFAULT, ...)` 可见 `libg_src_lib.so` 的 `enabler`、`gps`、`hooks_sdl_event`、`hooks_sdl_loop_fn`，但**不可见 `DFHack::Core` 符号**。
   - **架构结论**：采用 **「标准 DFHack C++ 主插件（`chronicle-ui.plug.so` / `.dll`）+ 轻量 `dfhooks` 链式加载事件垫片（`dfhooks_chronicle_ui.ini` $\rightarrow$ `libdfhooks_chronicle_ui.so` / `.dll`）」** 双件协同结构：
     - 主插件由 `libdfhack` 的 `PluginManager` 加载并显式链接 `libdfhack`，合法访问 `plugin_onupdate`、`df::global::*`、`enabler`/`gps` 与 `SDL2`；
     - 由于 `PluginManager` 不分发底层 `dfhooks_sdl_event`，由游戏根目录既有的官方 `libdfhooks` 链式加载器按 `dfhooks_chronicle_ui.ini`（设 `dfhooks_priority = 200`）加载极薄事件垫片导出 `dfhooks_sdl_event(SDL_Event*)`，通过进程内注册的函数指针直接转发给主插件的 `InputArbiter`，跨 Linux / Windows 双端干净接管键鼠与中文 IME 事件消费。

2. **严格的双线程无死锁边界（严禁在渲染线程使用 `CoreSuspender`）**
   - **源码铁律**：核查 `reference/dfhack/library/include/Core.h:394` 与 `docs/dev/CoreSuspender.rst:193`，`CoreSuspenderBase`（含 `CoreSuspender` 与 `ConditionalCoreSuspender`）构造函数明确断言 `df_render_thread != std::this_thread::get_id()`！在 SDL 主线程/渲染线程尝试获取 `CoreSuspender` 会直接触发断言中止，或与等待主线程渲染同步的模拟线程形成死锁。
   - **架构结论**：
     - **SDL 渲染线程严禁构造任何 `CoreSuspender`，也严禁直接解引用 `df::global::world` / `plotinfo` 等模拟内存或调用 Lua**；渲染线程仅通过原子共享指针读取已发布的不可变 `FortressSnapshot` 值快照，并将玩家操作推入线程安全 `UiCommandQueue`。
     - **所有快照采集与游戏内存写回统一放在模拟线程回调（插件 `plugin_onupdate` / `dfhooks_update`，此时 `Core::Update` 已合法持有核心执行权）中完成**；`CoreSuspender` 仅限外部独立工作线程或自定义 RPC 方法在非渲染线程上使用。

3. **零穿透输入拦截与“原生虚函数鼠标悬停屏蔽”机制**
   - **点击与中文输入拦截**：`enabler.cpp:928-932` 在调用 `hooks_sdl_event(&event)` 前已执行 `pause_async_loop()` 暂停模拟线程；`libdfhooks_chronicle_ui` 垫片转发的 `dfhooks_sdl_event` 在现代 UI 捕获键鼠或中文 `SDL_TEXTINPUT` 时返回 `true`，即可阻断事件向 DFHack 热键及原版地图透传。
   - **为什么只清 `gps.mouse_x/y` 或在 `hooks_sdl_loop` 改写不够**：
     1) 图形模式下 `Gui::getMousePos()`（`Gui.cpp:3010`）直接读取 **`gps->precise_mouse_x/y`** 计算地图悬停格，根本不看 `enabler.tracking_on`；
     2) `enabler.cpp:1061-1064` 在进入 `hooks_sdl_loop_fn()` **之前**已经调用 `unpause_async_loop()` 恢复了模拟线程并发运行，此时在主线程直接裸写 `gps` 存在数据竞争！
   - **零竞争根治方案（包装虚函数 `renderer::get_precise_mouse_coords`）**：
     核查 `enabler.h:830` 与 `enabler.cpp:1038-1058`，`get_precise_mouse_coords(int &px, int &py, int &x, int &y)` 是 `enabler.renderer` 上的**纯虚函数**！当现代 UI 判定 `wantCaptureMouse == true` 时，包装后的 `get_precise_mouse_coords` 直接返回 `false`（不修改调用方初值 `-1`）；此时**引擎自身**会在 `enabler.cpp:1049-1058` 自动调用 `pause_async_loop()` 暂停模拟线程，并原子地将 `enabler.tracking_on = 0`、`gps.mouse_x = -1`、`gps.mouse_y = -1`、`gps.precise_mouse_x = -1`、`gps.precise_mouse_y = -1` 全部复位！既无需 `CoreSuspender`，又无并发竞争，同时让原版界面与 `Gui::getMousePos()` 彻底停止底层悬停响应。

4. **精确的图形地图视口坐标投影公式（区分界面格与 `main_viewport` 地图格）**
   - 核查 `renderer_2d.hpp:1438-1441, 4448` 与 `Gui.cpp:3013`：`dispx_z / dispy_z` 仅代表 **UI 字符网格** 的格尺寸；而在 Steam 图形模式下，要塞主地图视口 **`gps.main_viewport`**（注意与固定 `16×16` 格的 `main_map_port` 区分）每个世界格的逻辑像素尺寸由 **`tile_px = viewport_zoom_factor * 32 / 128`（即 `viewport_zoom_factor / 4`）** 决定，逻辑坐标起点为 `dst.x = (viewport_zoom_factor * 32 * (world_x - window_x)) / 128 + origin_x`、`dst.y = (viewport_zoom_factor * 32 * (world_y - window_y)) / 128 + origin_y`，并需与 `SDL_RenderWindowToLogical` / `SDL_RenderLogicalToWindow` 对齐（因全屏桌面模式下 `cur_w/cur_h` 逻辑尺寸可与窗口实际物理输出像素 `SDL_GetRendererOutputSize` 不同）。

5. **单帧翻页前叠加挂载与 Phase 0 PoC 实测范围界定**
   - **已验证事实（Phase 0 无头基线）**：在真实主菜单态（`title/Default`，`world_loaded: false`，`SDL_VIDEODRIVER=dummy` 纯软件渲染后端）下，拦截 `SDL_RenderPresent` 并在 `renderer->display()` 之后执行 60 帧零错误（`failed_frames: 0`，60 个完整绘制样本）Alpha 混合纹理 `SDL_RenderGeometry + SDL_RenderFlush`，像素回读确认合成生效（`pixels_changed: true`），单三角形叠加渲染中位耗时为 `50.79 µs`（均值 `54.35 µs`）。
   - **待实测性能门禁（列入 Phase 1 / Phase 2 验收）**：Phase 0 无头软件探针仅证明 `SDL_RenderPresent` 挂载链路与软件几何合成可行，**尚未覆盖桌面硬件加速 GPU 后端及 300 人存档下复杂 ImGui 多表渲染与快照构建耗时**；因此在 Phase 1 与 Phase 2 设立明确的桌面实机真档帧耗预算（模拟线程单次增量快照构建 `< 0.5 ms`，桌面 GPU 下复杂表格单帧 UI 提交 `< 1.0 ms`）。

---

## 四、系统技术架构（Technical Architecture）

```mermaid
flowchart TD
    subgraph MainThread["主线程 / SDL2 渲染线程（严禁构造 CoreSuspender 或直读 df::*）"]
        A["SDL_PollEvent 输入流"] --> B["libdfhooks_chronicle_ui 垫片 -> InputArbiter（dfhooks_sdl_event 消费键鼠与 IME）"]
        B -- "wantCaptureMouse" --> C["RendererVtableHook::get_precise_mouse_coords 返回 false"]
        C --> D["引擎原生 pause_async_loop 安全清零 tracking_on 与 precise_mouse_x/y"]
        D --> E["原版 renderer->display() 绘制地图与精灵"]
        E --> F["RendererVtableHook::render()（SDL_RenderPresent 翻页前）"]
        G["Dear ImGui + FreeType2 矢量排版与主题引擎"] -- "SDL_RenderGeometry 批次提交" --> F
        H["ViewportProjector（main_viewport: viewport_zoom_factor * 32 / 128 + Logical 换算）"] --> G
        F --> I["SDL_RenderPresent 最终屏幕输出"]
    end

    subgraph SnapshotBoundary["跨线程快照与命令交换边界（纯值对象，零裸指针）"]
        J["原子共享指针发布只读 FortressSnapshot"]
        K["UiCommandQueue 线程安全操作队列"]
    end

    subgraph SimThread["模拟线程（plugin_onupdate / dfhooks_update，已持有 Core 执行权）"]
        L["SnapshotCollector（按 Tick 节流增量提取市民/工单/军团/储藏区值快照）"]
        M["CommandExecutor（校验实体 ID 与阵营归属后写回，并调 setAutomaticProfessions）"]
        N["DF 内存结构（df::global::world / plotinfo / ui）"]
        M --> N
        N --> L
    end

    L -- "原子发布新快照" --> J
    J -- "只读获取快照引用" --> G
    J -- "视口快照参数" --> H
    B -- "生成用户意图命令" --> K
    G -- "生成用户意图命令" --> K
    K -- "批量出队执行" --> M
```

### 4.1 四层模块职责
1. **模拟态快照与命令执行层（`src/sim/`，仅运行于模拟线程 `plugin_onupdate`）**
   - `SnapshotCollector`：将高频视口状态（`window_x/y/z`、`viewport_zoom_factor`、暂停态、新警报）与按需节流的业务表（82 项有效工种与 `work_details`、工单阻塞诊断、`entity_id == plotinfo->group_id` 的本要塞军团、储藏区及关联轨道站倾倒落点、医院建筑与 `abstract_building_hospitalst.contents` 物资统计）打包为不可变纯值结构 `FortressSnapshot`，通过原子指针发布给渲染线程。
   - `CommandExecutor`：在模拟线程集中消费 `UiCommandQueue`，二次校验目标实体存活与归属权后执行写回，所有职责编辑统一落地到 `work_details` 并显式调用 `Units::setAutomaticProfessions` 保持与原版完全一致。
2. **渲染器虚表与 `dfhooks` 事件垫片层（`src/bridge/`，运行于主线程）**
   - `libdfhooks_chronicle_ui` 垫片库（经 `dfhooks_chronicle_ui.ini` 由 `libdfhooks` 链式加载）导出 `dfhooks_sdl_event` 并转发给主插件 `InputArbiter` 消费键鼠与中文 IME；主插件包装 `enabler.renderer` 虚表处理 `get_precise_mouse_coords` 悬停坐标原生复位与 `render()` 翻页前叠加绘制（严格保存并恢复 SDL 渲染器的 `Scale`、`Viewport`、`ClipRect` 与 `BlendMode`）。
3. **现代矢量 UI 与主题设计系统（`src/ui/`，运行于主线程）**
   - 基于 **Dear ImGui（Tables 分支）+ `imgui_impl_sdl2` + `imgui_impl_sdlrenderer2` + `ImGuiFreeType`**。
   - 建立去工程感的定制视觉 Token 系统（做旧羊皮纸配色、手绘木刻插画、圆角卡片、语义状态色阶、开源 OFL 中英文字体动态字形烘焙）与 `ImGuiListClipper` 虚拟化大表。
4. **配置持久化与 DFHack 命令桥（`src/config/`）**
   - 注册 `chronicle-ui` DFHack 控制命令（开关、缩放倍率、主题切换、性能计时面板），配置持久化至 `dfhack-config/chronicle-ui.json`。

---

## 五、已部署开发环境与工具清单（Workspace Inventory）

当前 `/home/henry/Projects/Games/Dwarf Fortress` 工作区已完成全套开发基础设施部署与验证：

1. **引擎与框架源码资料库（`reference/`，已在 `.gitignore` 中忽略）**
   - `reference/dfhack`：官方 `DFHack 53.17-r1`（提交 `3bc63a22`）及 `library/xml`（`df-structures` 提交 `611369f`）。
   - `reference/g_src` / `reference/dfhack-runtime` / `reference/df-game`：指向本机 Steam 安装目录的只读参考软链接。
2. **专用开发 MCP 服务（[tools/dfhack-mcp/server.py](/home/henry/Projects/Games/Dwarf%20Fortress/tools/dfhack-mcp/server.py)）**
   - Python 3.14 标准库零依赖实现，已注册至 [.mcp.json](/home/henry/Projects/Games/Dwarf%20Fortress/.mcp.json)、[.codex/config.toml](/home/henry/Projects/Games/Dwarf%20Fortress/.codex/config.toml) 及 `~/.gemini/config/mcp_config.json`。
   - 提供静态结构/源码检索（`df_search_structures`、`df_inspect_type`、`df_search_modding_api`）与在线游戏 RPC 调试（`dfhack_status`、`dfhack_run_command`、`dfhack_eval_lua`、`dfhack_inspect_ui`），实测 `dfhack_status` / `dfhack_eval_lua` / `dfhack_inspect_ui` 往返中位延迟约 `19.5~20.5 ms`（含完整 Lua 异常传播校验）。
3. **AI 专用开发 Skill（[.agents/skills/df-ui-modding/SKILL.md](/home/henry/Projects/Games/Dwarf%20Fortress/.agents/skills/df-ui-modding/SKILL.md)）**
   - 含引擎线程/鼠标/渲染时序红线手册 [engine-and-hooks.md](/home/henry/Projects/Games/Dwarf%20Fortress/.agents/skills/df-ui-modding/references/engine-and-hooks.md)、竞品机制映射规范 [ux-ia-patterns.md](/home/henry/Projects/Games/Dwarf%20Fortress/.agents/skills/df-ui-modding/references/ux-ia-patterns.md) 与环境自检脚本 [dfhack_dev.sh](/home/henry/Projects/Games/Dwarf%20Fortress/.agents/skills/df-ui-modding/scripts/dfhack_dev.sh)（同步软链接至 `.claude/skills/df-ui-modding`）。
4. **无头沙箱验证套件（[poc/run_poc.sh](/home/henry/Projects/Games/Dwarf%20Fortress/poc/run_poc.sh) / [poc/run_poc.py](/home/henry/Projects/Games/Dwarf%20Fortress/poc/run_poc.py)）**
   - 使用 `bwrap` 只读根挂载与 `systemd` 内存限额隔离验证真实 `dwarfort + DFHack` 副本，确保本机 Steam 目录零改动。

---

## 六、分阶段开发路线图（Phased Roadmap）

采用**“渐进式接管（Progressive Takeover）”**策略，每阶段均可独立在真实存档中游玩与回退验证：

| 阶段 | 核心交付目标 | 关键模块与技术里程碑 | 阶段验收标准（Definition of Done） |
| :--- | :--- | :--- | :--- |
| **Phase 0**<br>*(已完成)* | **工具链、MCP、Skill 与无头挂载验证** | 部署 `DFHack 53.17-r1` 源码、`dfhack-dev` MCP、`df-ui-modding` Skill；完成无头 `SDL_RenderPresent` 几何合成与实时 RPC 实测。 | MCP 单测全过；无头游戏满 60 帧零错误完成 Alpha 几何合成与像素回读校验，Steam 原目录零改动。 |
| **Phase 1** | **双件桥接底座、DFCN 联动与全局态势外壳** | 1. 搭建链接 `DFHack 53.17-r1` 的 CMake C++ 工程（产出 `chronicle-ui.plug.so` 与 `dfhooks_chronicle_ui.ini` + `libdfhooks_chronicle_ui.so` 事件垫片）。<br>2. 落地模拟线程快照原子发布、`dfhooks_sdl_event` 输入/中文 IME 消费（避让 DFCN `Shift+F1/F5/F6/F8`）、`get_precise_mouse_coords` 原生悬停复位与 `gps.main_viewport` 投影器。<br>3. 落地**古籍羊皮纸主题**、FreeType 中英文字体烘焙，以及**内置核心词表 + 运行时零拷贝自动挂载工坊 `3811193379`（DFCN）词库**（`F9` 切换词表/原文）。<br>4. 交付**自适应顶栏 + 右侧警报信封栈 + 左下速查卡**。 | 在真实游戏环境下验证：插件与垫片无警告加载、DFCN 词库自动识别、点击/热键/悬停零穿透、跨 Z 层点击信封准确定位、中英文清晰锐利。 |
| **Phase 2** | **矮人职责矩阵（Work Tab）与大规模人口压测** | 1. 实现 `Work Details` 标准矩阵与 `82 项有效精细工种` 专家矩阵双视图。<br>2. 统一通过维护/拆分 `work_details` + 调用 `Units::setAutomaticProfessions` 实现原版持久化，落地技能热力色阶、左键涂刷批选与 `ImGuiListClipper` 虚拟滚动。 | 在 200~300 人要塞大档实测：增量快照构建 `< 0.5 ms`、滚动满帧无抖动；职责修改与原版规则严格一致，重算与保存重载后 100% 保持。 |
| **Phase 3** | **集中式工单看板与本要塞军团排班/装备诊断** | 1. 交付工单五态看板、维持库存快捷模板、拖拽重排与缺料/车间门槛根因诊断。<br>2. 交付按 `entity_id == plotinfo->group_id` 过滤的 12 月军团排班涂刷网格与三色装备诊断 + 一键补造工单。 | 准确识别工单阻塞与换装缺口根因；绝不混入外部文明军团；排班涂刷与一键补单准确写回游戏状态。 |
| **Phase 4** | **空间区域叠层与物流供应链矢量连线** | 1. 交付储藏区占用率图层与结合 `contained_buildings`（床位等建筑）及 `abstract_building_hospitalst.contents`（线/布/夹板等物资）的医院/房间完备度气泡。<br>2. 交付基于 `gps.main_viewport`（`viewport_zoom_factor * 32 / 128`）精确投影的动态流向曲线、跨 Z 层跳转徽章，以及同时排除 `linked_stops` 与轨道站 `use_dump + dump_x_shift/y_shift` 倾倒落点后的孤立储藏区告警。 | 不同地图缩放与 UI 缩放比例下叠层严丝合缝对齐；量子矿车倾倒堆零误报，真实断链储藏区准确标红。 |
| **Phase 5** | **体验打磨、多分辨率适配与跨平台发布构建** | 1. 完善热键自定义、1080p/1440p/4K/Steam Deck 逻辑与物理像素缩放适配、中英双语词条覆盖。<br>2. 完成长时稳定性压测及 Linux (`x86_64`) / Windows (`x64`) 双端打包与一键安装/卸载脚本。 | 长时游玩无崩溃、无内存泄漏；双端安装包可一键部署并在移除后 100% 恢复原版体验。 |

---

## 七、已评审锁定的核心决策与 DFCN 协同规范（Confirmed Design Decisions）

1. **默认视觉主题**：锁定采用 **「奇幻石刻暖色主题（Dwarven Carved-Stone Warm Theme）」** 为默认主视觉（深黑曜石暖灰石板底 `#1C1815` / `#25201B` + 锻打黄铜古金边框 `#B88942` + 暖羊皮纸高对比正文 `#F0E6D2`，兼顾矮人史诗石刻质感与高密度阅读舒适度；同步提供深色石板备用主题可切换）。
2. **语言策略与 DFCN（工坊 `3811193379`）协同方案**：
   - 采用 **「原生简体中文静态界面 + 内置精简核心词表 + 运行时零拷贝自动挂载工坊 `3811193379`（`pokemonchw/dfcn`）词库与字体」** 三层架构（避免硬拷复制 83MB 词库与 `CC BY-NC-SA 4.0` 协议污染，且随 Steam 工坊自动同步更新）；
   - 游戏内动态专有名词支持按 **`F9`** 或顶栏按钮在 **「词表译名」** 与 **「英文原文」** 间实时切换；
   - **钩子与热键零冲突共生**：完整避让 DFCN 使用的 `Shift+F1 / F5 / F6 / F8` 热键（本 MOD 使用 `F10` 显隐 HUD、`F9` 切换词表/原文）；事件垫片安置于 `hack/libdfhooks_chronicle_ui.so`（由根目录 `dfhooks_chronicle_ui.ini` 引用以避免根目录重复扫描）并设 `dfhooks_priority = 200`（`libdfhooks` 按优先级降序执行：`200 chronicle-ui -> 100 DFHack -> 0 DFCN`），命中现代面板时消费输入，未重制的原版全屏页面（世界生成、贸易、传说等）与保留热键 100% 透传给下游 DFCN。
3. **原版顶/底栏自适应边缘接管策略**：
   - 将生存指标、四级情绪条、日历倍速与现代管理入口整合为**顶部石刻铜金主栏**，在 `dwarfmode/Default` 常态下自然覆盖原版冗余状态顶栏，进入原版子菜单（`focus != "dwarfmode/Default"`）时自动折叠避让为右上角迷你胶囊；
   - **完整保留原版底部挖矿/砍伐/建造/区域空间工具条完全不遮挡**，左下选中实体速查卡锚定于原版底栏上方安全边距之上，支持 `F10` 一键显隐切换。
