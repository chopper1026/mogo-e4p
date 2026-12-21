# 首页多尺寸 Bento 组件自由组合设计 / Home Multi-Size Bento Grid Design

本文档定义 Metalio E-INK4 Plus（ESP32-S31，`684×1216` 逻辑竖屏）首页 **2 列 × 4 行多尺寸 Bento 组件自由组合** 的几何网格、组件规格、首页 1:1 编辑态交互、数据持久化与兼容迁移契约。

This document defines the `2×4` multi-size Bento widget grid, per-widget responsive layouts, 1:1 WYSIWYG inline Home edit mode, NVS/backup persistence and legacy migration contracts for Metalio E-INK4 Plus (`684×1216` logical portrait canvas).

---

## 1. 画布与网格几何 / Canvas And Grid Geometry

- **整屏尺寸 / Screen**: `684 × 1216` px（4bpp 灰度墨水屏）。
- **固定边界 / Fixed chrome**:
  - 顶部题头区 / Header: `y = 0..168`（状态栏、可选 7 日连续阅读打卡、右上头像、可选题头背景）。
  - 底部导航栏 / Bottom nav: `y = 1112..1216`（`UI_NAV_TOP = 1112`，高 `104` px）。
  - 可用组件画布 / Widget canvas: `y = 168..1112`（`684 × 944` px）。
- **网格参数 / Grid metrics（`2 列 × 4 行 = 8 格`）**:
  - 左右外边距 `HOME_GRID_MARGIN_X = 28` px（内宽 `628` px）。
  - 上下外边距 `HOME_GRID_MARGIN_Y = 12` px（内高 `920` px，`y = 180..1100`）。
  - 格间沟槽 `HOME_GRID_GAP = 16` px。
  - 单格尺寸：`cell_w = (628 - 16) / 2 = 306` px，`cell_h = (920 - 3 * 16) / 4 = 218` px。
  - 任意放置项 `(col, row, w, h)` 的卡片外框矩形：
    - `x = 28 + col * (306 + 16)`
    - `y = 180 + row * (218 + 16)`
    - `width = w * 306 + (w - 1) * 16`
    - `height = h * 218 + (h - 1) * 16`

| 尺寸 / Size | 格数 `(w×h)` | 像素矩形 `(W×H)` | 角色 / Role |
| --- | :---: | :---: | --- |
| 小方卡 / Small | `1×1` | `306 × 218` | 高密度核心摘要 / 单项快捷卡 |
| 横条卡 / Wide | `2×1` | `628 × 218` | 宽幅横排信息 / 迷你图表 / 横向书架条 |
| 竖长卡 / Tall | `1×2` | `306 × 452` | 竖版封面 / 纵向详情卡 |
| 大主卡 / Large | `2×2` | `628 × 452` | 完整体验卡（平滑承接现有 `612×446` 内文区） |

- **统一 Bento 卡片容器与可选边框样式 / Unified Bento Card Chrome & Selectable Border Styles**（[ui_home_card.h](../../../main/ui/ui_home_card.h)）：
  - 支持在「首页组件 → 卡片边框」中切换三种样式（持久化至 NVS `read_pico/home_card`，均使用同一像素中心圆方程 `dx²+dy² <= r²+r`，与天气底图裁切无缝对齐）：
    - **细灰圆角（默认，`APP_HOME_CARD_STYLE_SOFT = 0`）**：`radius = 20` px，白底 `0xFF`，`1 px` 淡灰实线描边 `0x90`，无阴影。
    - **墨框纸影（`APP_HOME_CARD_STYLE_PAPER = 1`）**：`radius = 10` px，白底 `0xFF`，`2 px` 深墨实线描边 `0x20`，右下槽内保留 `6 px` 6 阶 4bpp 渐淡自然纸影（`0x60 -> 0xE0`）。
    - **无边框（`APP_HOME_CARD_STYLE_NONE = 2`）**：`radius = 20` px（用于天气底图圆角裁切与编辑态高亮），纯白底 `0xFF`，不绘制边框描边，无阴影。
  - 题头背景 `ui_header_bg` 在首页统一于 `y = 168`（`HOME_REGION_TOP`）收束淡出，避免穿透首行圆角卡片。
  - 正常浏览模式下，空白格子保持**纯净无框留白**；仅当 8 格全部为空时在画布中央显示轻量配置引导提示。

---

## 2. 组件范围、唯一性与多尺寸规格 / Widget Roster And Multi-Size Matrix

### 2.1 范围与约束 / Scope And Constraints

- 一期覆盖现有 4 个核心组件（预留枚举与数据位供后续新组件扩展）：
  1. `APP_HOME_WIDGET_READING`（最近阅读）
  2. `APP_HOME_WIDGET_MINI_LIBRARY`（迷你书库）
  3. `APP_HOME_WIDGET_WEATHER`（天气）
  4. `APP_HOME_WIDGET_JOURNAL`（阅读统计）
- **唯一性 / Uniqueness**：每种组件在首页最多放置 **1 个**实例（复用既有单例缓存、后台扫描、封面池与全局样式配置）。
- **全尺寸支持 / Full 4-Size Support**：上述 4 个组件全部支持 `1×1`、`2×1`、`1×2`、`2×2` 四种尺寸，任意拼图均可自由组合。

### 2.2 分组件多尺寸排版与交互 / Per-Widget Layouts And Interactions

#### A. 最近阅读 / Recent Reading (`APP_HOME_WIDGET_READING`)

- **`2×2`（`628×452`）**：保留现有「书刊 / 画廊 / 叠层」三样式（封面 + 书名 + 作者 + 进度 + CTA + 书摘），自适应缩进至圆角卡片内边距；整卡点按续读。
- **`2×1`（`628×218`）**：单套精炼横排卡——左侧等比封面（`~116×160`），右侧依次排布「正在阅读」眉标、书名（至多 2 行）、作者、进度条 + 百分比；整卡点按续读。
- **`1×2`（`306×452`）**：单套精炼竖版卡——上方居中竖封面（`~156×214`），下方书名（至多 2 行）、作者、进度条 + 百分比、底部黑底胶囊「继续阅读」；整卡点按续读。
- **`1×1`（`306×218`）**：紧凑小方卡——左侧缩略封面（`~96×132`），右侧书名（至多 2 行）+ 进度百分比 + 细进度条（无书时居中提示）；整卡点按续读。

#### B. 天气 / Weather (`APP_HOME_WIDGET_WEATHER`)

- **底图策略 / Background Policy**：
  - `2×2`、`2×1`、`1×2` 直接复用现有 `684×472` 云端 4bpp / 内置 1bpp 天气底图，**按卡片中心居中裁剪**后施加圆角裁切填充卡片（无需后端新增尺寸资源，零额外下载），前景文字与图标带柔和保护。
  - `1×1` 采用**纯白底高对比排版**（无复杂风景底图），大号天气图标 + 当前大温度 + 城市与高低温，保证小卡片墨水屏锐度。
- **卡内交互 / Interactions**：
  - `2×2` / `2×1` / `1×2`：保留今日/明日切换、刷新按钮、点击城市进入选城；其余点击打开天气设置或刷新。
  - `1×1`：顶部城市/刷新热区，主体点击进入天气设置或触发刷新。

#### C. 阅读统计 / Reading Stats (`APP_HOME_WIDGET_JOURNAL`)

- **`2×2`（`628×452`）**：保留「热力图 / 柱状图 / 趋势图」完整卡片与右上样式切换胶囊；点主体进阅读手账。
- **`2×1`（`628×218`）**：延续当前选中的三样式——左侧显示标题、今日时长大字与本周/达标摘要，右侧渲染紧凑宽幅热力带 / 14 日柱状图 / 趋势曲线；点整卡进阅读手账。
- **`1×2`（`306×452`）**：延续当前三样式——上方标题与今日大字/累计摘要，下方渲染紧凑多行热力块 / 7 日柱状图 / 趋势曲线；点整卡进阅读手账。
- **`1×1`（`306×218`）**：核心 KPI 摘要卡——顶部「阅读统计」眉标、居中今日阅读时长大字（如 `42 分钟`）、30 分钟达标进度条、底部连读天数或本周总时长；点整卡进阅读手账。

#### D. 迷你书库 / Mini Library (`APP_HOME_WIDGET_MINI_LIBRARY`)

- **`2×2`（`628×452`）**：保留现有 5 本扇页书匣、左右滑动选书（`APP_HORIZONTAL_LOCAL`）、随机/最近切换与换一批动画。
- **`2×1`（`628×218`）**：横向书架条——顶栏左侧标题+「随机/最近」胶囊、右侧「换一批」图标；下方并排平铺 4 本封面（静态无复杂旋转动画），点击任意封面直接开书。
- **`1×2`（`306×452`）**：竖向精选书匣——顶栏标题+「随机/最近」与「换一批」；中部大封面 + 书名/作者；底部「上一本 / 下一本」切换钮（点击封面直接开书，单帧局刷切换）。
- **`1×1`（`306×218`）**：单书推荐盲盒卡——顶栏小标题 + 右上「换一本」图标，主体左封面 + 右书名/模式提示；点击封面/主体直接开书，点右上角立刻切到下一本/换一批。

---

## 3. 首页 1:1 编辑态与页面导航 / 1:1 WYSIWYG Home Edit Mode

### 3.1 入口与即时保存 / Entry, Exit And Instant Save

- **入口**：
  1. 在首页组件画布（`y = 168..1112`）任意位置长按原地进入编辑态。
  2. 系统设置 → 「首页外观」（原 [app_components.c](../../../main/apps/app_components.c)）顶部点击「编辑首页布局」按钮，经 `app_dashboard_open_edit(ctx)` 跳回首页并自动进入编辑态。
  3. 首页全空状态下点击居中引导按钮进入编辑态。
- **即时保存**：每次改尺寸、移动、互换、添加、移除或套用预设模板，**立即写入 NVS 生效**（无「取消」按钮）。
- **退出方式**：点击顶栏「完成」、左/右边缘返回手势（`edge_back`）、盖板左/右键返回或锁屏（`on_before_lock`）均干净退出编辑态并恢复正常首页。
- **编辑态刷新约束**：编辑态暂停迷你书库多帧动画与天气自动轮询，组件保持 1:1 静态真实渲染；选中切换、尺寸变更与移动优先使用局部刷新（`APP_REDRAW_AREA`）。

### 3.2 界面结构 / Edit Mode Chrome

- **顶栏（复用 `y = 0..168`）**：保留顶部状态栏（`y = 0..72`），下方（`y = 76..164`）显示：左侧「编辑首页」标题，右侧依次排布「模板」「外观」「完成」三个胶囊按钮。
- **画布（`y = 168..1112`）**：
  - 已放置组件 1:1 真实绘制；选中项以 `3 px` 纯黑圆角外框高亮。
  - 空闲格子绘制浅灰虚线圆角框与居中 `+` 图标。
  - 处于「移动模式」时，所有合法目标落点（空位或同尺寸可互换组件）以清晰虚线/双线高亮提示。
- **底栏（复用 `y = 1112..1216`，高 `104 px`）**：变身上下文操作工具条：
  - **未选中组件**：提示「点选组件调整尺寸或位置，点 + 添加组件」。
  - **已选中组件（常规）**：左侧 `1×1` / `2×1` / `1×2` / `2×2` 四个尺寸胶囊（放不下时灰显不可点），右侧「移动」与「移除」按钮。
  - **已选中组件（移动模式）**：提示「点击高亮位置落位或互换同尺寸组件」，右侧「取消移动」按钮。
- **浮层选择器**：
  - 点击空白格 `+` 时弹出紧凑底部选卡，列出当前尚未放置的组件；点击即以该空位允许的最大/最匹配尺寸（优先 `1×1`，若无冲突可随时一键放大）放入该格。
  - 点击顶栏「模板」时弹出 4 套精选 Bento 模板列表，点选即刻套用并保存。

### 3.3 碰撞、贴边微移与互换规则 / Collision, Nudge And Swap Rules

1. **严格防重叠**：除目标移动项自身外，任何尺寸变更或移动均不得与其他已放组件重叠。
2. **改尺寸贴边自动微移**：将位于 `(col, row)` 的组件改为 `(new_w, new_h)` 时，优先尝试原位 `(col, row)`；若越界或与邻居重叠，则在保持覆盖原锚点或紧邻范围内按序探测合法贴边位置（例如右列 `col=1` 的 `1×1` 改为 `2×1` 时自动左移至 `col=0`；末行 `row=3` 改为 `1×2` 时自动上移至 `row=2`）。若仍无合法位置，该尺寸按钮灰显不可用。
3. **移动与同尺寸互换**：
   - 点击目标空白格 `(tc, tr)` 时，按组件当前 `(w, h)` 尝试贴边落位（如 `2×1` 点右列自动对齐 `col=0`），若不与其他组件冲突则立即移动。
   - 点击另一个**尺寸完全相同**的已放组件时，两组件**一键互换位置**。

### 3.4 「首页组件」页与开机引导衔接 / Home Appearance And Setup Integration

- **[app_components.c](../../../main/apps/app_components.c)**：移除旧双标签页中的「区域布局」标签，页面直接作为「首页外观与样式」呈现（顶部新增「编辑首页布局」操作卡，下方依次保留主题背景、天气设置、连续打卡开关、卡片边框样式、统计样式、最近阅读样式、菜单栏主题、菜单栏背景）。
- **[app_setup.c](../../../main/apps/app_setup.c)（`SETUP_HOME`）**：由旧的上下两槽单选网格升级为 **4 套精选 Bento 模板单选**（附带直观 2×4 迷你示意图），底部注明“进入首页后长按随时自由拼接”。

---

## 4. 预设模板、数据模型与持久化 / Presets, Data Model And Persistence

### 4.1 内置预设模板 / Built-In Presets

| ID | 名称 / Name | 布局项 `(widget, col, row, w, h)` |
| :---: | --- | --- |
| `0` | **全能四件套**（新机默认） | `READING (0,0,2,2)`、`WEATHER (0,2,2,1)`、`JOURNAL (0,3,1,1)`、`MINI_LIBRARY (1,3,1,1)` |
| `1` | **错落四件套** | `READING (0,0,2,2)`、`WEATHER (0,2,1,2)`、`JOURNAL (1,2,1,1)`、`MINI_LIBRARY (1,3,1,1)` |
| `2` | **双栏四件套** | `READING (0,0,1,2)`、`MINI_LIBRARY (1,0,1,2)`、`WEATHER (0,2,2,1)`、`JOURNAL (0,3,2,1)` |
| `3` | **经典双大卡** | `READING (0,0,2,2)`、`WEATHER (0,2,2,2)` |

### 4.2 数据结构与 NVS 编码 / Data Model And NVS Encoding

```c
#define APP_HOME_GRID_COLS 2u
#define APP_HOME_GRID_ROWS 4u
#define APP_HOME_GRID_MAX_ITEMS 8u

typedef struct {
    app_home_widget_t widget; ///< 实际组件（不含 EMPTY） / Real widget (never EMPTY)
    uint8_t col;              ///< 0..1
    uint8_t row;              ///< 0..3
    uint8_t w;                ///< 1..2
    uint8_t h;                ///< 1..2
} app_home_grid_item_t;

typedef struct {
    uint8_t count;
    app_home_grid_item_t items[APP_HOME_GRID_MAX_ITEMS];
} app_home_grid_t;
```

- **二进制/字符串打包格式（紧凑 ASCII 串 `home_grid`，容量 20 字节）**：
  - `buf[0..1]`：版本标记 `"B1"`（Bento v1）。
  - `buf[2 + 2*i]`：`widget` 编码字符（Base36 `'0'..'9','a'..'z'`，当前 `0..4`，排除 `APP_HOME_WIDGET_EMPTY`）。
  - `buf[3 + 2*i]`：位打包几何 `(col & 1) | ((row & 3) << 1) | (((w - 1) & 1) << 3) | (((h - 1) & 1) << 4)`，按 Base32 `'0'..'9','A'..'V'` 编码。
  - 末尾 NUL 结尾，最长 18 可见字符 + NUL（19 字节）。
- **合法性校验**：版本号匹配、`count <= 8`、每个 `widget` 合法且非空且全局唯一、`(col + w <= 2)` 且 `(row + h <= 4)`、占用掩码 `8-bit` 无任何重叠。
- **NVS 存储与旧版无损迁移**：
  - 新增 NVS 字符串键 `read_pico/home_grid`（`APP_HOME_GRID_STR_CAP = 20` 字节）与 `u8` 键 `read_pico/home_card`（`0` 细灰圆角默认 / `1` 墨框纸影 / `2` 无边框）。
  - 仍保留 `read_pico/home_regions` 用于保存 `streak_hidden`、`library_recent` 及兼容投影。
  - **启动加载顺序**：
    1. 读取 `read_pico/home_regions`（恢复题头打卡显隐、迷你书库最近/随机模式，以及旧上下槽信息）。
    2. 若存在合法 `read_pico/home_grid`：直接加载 Bento 网格。
    3. 否则若存在合法 `read_pico/home_regions`：**老用户无损迁移**，将原上槽映射为 `(0,0,2,2)`、原下槽映射为 `(0,2,2,2)`（忽略留白槽）。
    4. 否则（全新设备/恢复出厂）：加载默认 **全能四件套**（`APP_HOME_PRESET_ALL_IN_ONE`）。
- **配置备份（`settings.c` v71，魔数 `PICOSET>`）**：
  - 保留 v33 `home_regions` 尾块（确保旧版恢复与打卡/书库模式兼容）。
  - 追加 **v71 校验尾块** `settings_backup_home_grid_t`（20 字节 `encoded` + 1 字节 `card_style` + 3 字节预留 + 4 字节 FNV-1a 校验和，共 28 字节）。
  - 恢复旧版本（`v33..v70`）备份时，自动由 v33 `home_regions` 映射为对应的两个 `2×2` 网格并随同事务写入 `home_grid`，同时将 `home_card` 重置为默认细灰圆角，确保旧备份还原行为与原机一致。

---

## 5. 验证策略 / Verification Plan

1. **架构检查**：`python3 tools/check_architecture.py`（检查目录边界、头文件归属、`main/CMakeLists.txt` 登记与测试套件注册）。
2. **核心模型与持久化回归**：扩展 `tools/home_components_host_test.py` 与 `tools/settings_backup_host_test.py`（覆盖 2×4 校验、碰撞/贴边微移/同尺寸互换、4 套模板、老 NVS 迁移、v71 备份导出与旧备份恢复）。
3. **组件多尺寸与首页交互回归**：扩展 `tools/dashboard_home_host_test.py`、`tools/weather_host_test.py`、`tools/mini_library_ui_host_test.py`、`tools/reading_journal_ui_host_test.py`、`tools/weather_navigation_host_test.py`、`tools/setup_ui_host_test.py`。
4. **固件全量构建**：在 ESP-IDF v6.1 + Python 3.13 下执行 `idf.py --preview -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.ci" build` 验证 `esp32s31` 零警告/零错误编译通过。
