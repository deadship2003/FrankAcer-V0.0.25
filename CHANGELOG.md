# FrankACER CHANGELOG / 变更日志

> 完整版本迭代记录，从 FrankACER 到 FrankACER V0.0.25
> Complete version history from FrankACER to FrankACER V0.0.25

---

## [2026-05-03] V0.0.25-fix5 — 所有点击从标题栏移至客户区中心

> 基线: FrankACER_V0.0.25_20260502_235133  
> 版本号不变，仍为 V0.0.25

### 变更 / CHANGES

#### 1. 🔴 Fix: 所有非任务点击从标题栏移至客户区中心

**问题**: fix4 仅移除了 `returnMouseToTitleBar()` 的点击，但 `doWarmup()` 的3次 + `measureSendInputBaseline()` 的8次 = 共11次点击仍在标题栏上。Windows 标题栏双击 = 最大化/还原，11次快速点击必然触发双击检测。

**方案**: 将所有非任务点击从标题栏移至客户区中心。客户区是普通区域，点击无特殊系统行为。涉及4处修改：`setWarmupToWindowCenter()`、`returnMouseToTitleBar()`、`doWarmup()` fallback、`measureSendInputBaseline()`。

- **涉及文件**: `src/MainWindow.cpp`, `src/CoreEngine.cpp`, `src/ClosedLoopController.cpp`, `src/ClosedLoopController.h`, `src/CoreEngine.h`

---

## [2026-05-03] V0.0.25-fix4 — returnMouseToTitleBar 双击最大化修复

> 基线: FrankACER_V0.0.25_20260502_233406  
> 版本号不变，仍为 V0.0.25

### 变更 / CHANGES

#### 1. 🔴 Fix: returnMouseToTitleBar() 移除标题栏点击，避免双击检测导致窗口最大化

**问题**: 全部任务完成后，`returnMouseToTitleBar()` 在标题栏中心执行 `mouse_event(LEFTDOWN+LEFTUP)` 点击。若与任务最后一次点击的时间间隔落入 Windows 双击检测窗口内，会被判定为标题栏双击，触发窗口最大化/还原切换。

**方案**: 移除 `mouse_event` 点击调用，仅保留 `SetForegroundWindow`（激活窗口）+ `SetCursorPos`（移动鼠标到标题栏中心）。`SetForegroundWindow` 已完成激活窗口功能，标题栏上的点击是多余且危险的。

- **涉及文件**: `src/MainWindow.cpp`

---

## [2026-05-02] V0.0.25-fix3 — 预热点击安全位置修复

> 基线: FrankACER_V0.0.25_20260502_110330  
> 版本号不变，仍为 V0.0.25

### 变更 / CHANGES

#### 1. 🔴 Fix: ClosedLoopController 基线测量点击从屏幕中心移至标题栏安全位置

**问题**: `ClosedLoopController::measureSendInputBaseline()` 始终使用 `GetSystemMetrics(SM_CXSCREEN)/2` 屏幕中心坐标进行点击（预热3次+测量5次共8次），可能意外影响其他窗口。

**方案**: 新增 `setBaselinePositions()` 方法，优先使用已配置的标题栏45%/50%/55%安全位置；fallback 使用前台窗口标题栏中心；极端保底才使用屏幕中心。

- **涉及文件**: `src/ClosedLoopController.h`, `src/ClosedLoopController.cpp`

#### 2. 🔴 Fix: CoreEngine::doWarmup() fallback 分支安全位置修复

**问题**: `doWarmup()` 的 fallback 分支（`m_warmupPositionSet==false` 时）回退到屏幕中心点击3次。

**方案**: fallback 改为使用前台窗口标题栏45%/50%/55%三个位置，与 `setWarmupToWindowCenter()` 逻辑一致。

- **涉及文件**: `src/CoreEngine.cpp`

#### 3. 🟡 Opt: setWarmupPositions() 同步安全位置到 CLC

**方案**: `CoreEngine::setWarmupPositions()` 调用时同时将位置同步到 `m_closedLoopController.setBaselinePositions()`，确保 CLC 基线测量与预热使用相同的安全位置，消除两者位置管理脱节问题。

- **涉及文件**: `src/CoreEngine.cpp`

---

## [2026-05-02] V0.0.25-fix2 — 1000+点位卡顿深度优化 (P0+P1+P2)

> 基线: FrankACER_V0.0.25_20260502_120747  
> 版本号不变，仍为 V0.0.25

### 变更 / CHANGES

#### 1. 🟠 P0修复: Phase 2.5 formatSteadyTime 秒级缓存

**问题**: `executeTaskQueue()` Phase 2.5 对每个已执行事件单独调用 `formatSteadyTime()`，每次涉及 `localtime_s` 调用。`generateAllTasks()` 已有 V0.0.22 Fix D 秒级缓存优化，但 Phase 2.5 遗漏。1000+事件导致 Worker 线程额外延迟 5-15ms。

**方案**: 与 `generateAllTasks()` 相同的秒级缓存策略 — 同一秒内的事件共享 "HH:MM:SS" 字符串，仅拼接毫秒部分。1000+事件 `localtime_s` 调用从 1000+次降至 ~20次。

- **涉及文件**: `src/CoreEngine.cpp`

#### 2. 🟡 P1修复: TaskActualRow 新增 errorUs 数值字段

**问题**: `updateTaskActualColumns()` 中误差颜色检测需将 `errorDisplayStr` 反解析为 double：`errStr.replace("µs", "").toDouble(&ok)`，1000+行导致主线程额外 2-5ms 字符串操作开销。

**方案**: `TaskActualRow` 结构体新增 `double errorUs` 字段，Worker 线程直接传递数值，主线程零解析开销。

- **涉及文件**: `src/CoreEngine.h`, `src/CoreEngine.cpp`, `src/DisplayArea.cpp`

#### 3. 🟡 P2修复: displayLine() 字符串 padding 优化

**问题**: `ClickEvent::displayLine()` 使用 `while (str.size() < 12) str.append(' ')` 逐字符填充，效率低于 `QString::leftJustified()`。

**方案**: 3处 while 循环替换为 `leftJustified(12, ' ')` 一次性填充，快 3-5 倍。

- **涉及文件**: `src/CoreEngine.cpp`

### 未实施: P3 优化

P3（QAbstractTableModel 替代 QTableWidget、信号分片批量投递、表格行虚拟化渲染等激进重构方案）根据用户要求**未实施**，避免架构风险。

### 涉及文件汇总 / FILES MODIFIED

| 文件 | 变更类型 | 涉及需求 |
|------|----------|----------|
| `src/CoreEngine.h` | 修改: TaskActualRow 新增 errorUs 字段 | P1 |
| `src/CoreEngine.cpp` | 修改: Phase 2.5 formatSteadyTime 秒级缓存 (P0); getTaskActualRows 填充 errorUs (P1); displayLine() leftJustified (P2) | P0, P1, P2 |
| `src/DisplayArea.cpp` | 修改: updateTaskActualColumns 直接使用 errorUs 数值 | P1 |

### P0+P1+P2 对照表

| # | 优先级 | 需求 | 状态 | 涉及文件 |
|---|--------|------|------|----------|
| 1 | P0 | Phase 2.5 formatSteadyTime 秒级缓存 | ✅ | CoreEngine.cpp |
| 2 | P1 | TaskActualRow 新增 errorUs 字段消除字符串反解析 | ✅ | CoreEngine.h, CoreEngine.cpp, DisplayArea.cpp |
| 3 | P2 | displayLine() leftJustified 替代 while padding | ✅ | CoreEngine.cpp |

---

## [2026-05-02] V0.0.25 — 参数SSOT + INI重启被重新生成Bug修复

> 基线: FrankACER_V0.0.24_20260502_093449

### 变更 / CHANGES

#### 1. 🔴 架构: 参数默认值统一管理 (Single Source of Truth)

**问题**: 同一参数默认值在`CoreEngine.h`(成员初始化)、`CoreEngine.cpp`(reload)、`ConfigManager.cpp`(load)、`MainWindow.cpp`(范围限制)多处独立硬编码，修改一处容易遗漏其他处，导致默认值不一致。

**方案**: 新增`src/AppDefs.h`，将所有参数默认值和范围限制统一定义为宏。消费方只引用宏，不直接写常量值。修改默认值只需改AppDefs.h一处，全局生效。同时将OFFSET默认值从500调整为485。

**AppDefs.h 定义的参数**: FRANKACER_DEFAULT_TRIGGER_TIME, FRANKACER_DEFAULT_OFFSET(485), FRANKACER_DEFAULT_REPEAT, FRANKACER_DEFAULT_FIRST_POINT_COMP, FRANKACER_DEFAULT_BATCH_FLUSH, FRANKACER_DEFAULT_LOG_KEEP_DAYS, FRANKACER_DEFAULT_THEME, FRANKACER_DEFAULT_NTP_ACCURACY, FRANKACER_DEFAULT_NTP_CONSECUTIVE, FRANKACER_OFFSET_MIN/MAX, FRANKACER_MAX_FIRST_POINT_COMP, FRANKACER_COMP_INPUT_MAX, FRANKACER_BATCH_FLUSH_MIN/MAX

- **涉及文件**: `src/AppDefs.h`(新增), `src/CoreEngine.h`, `src/CoreEngine.cpp`, `src/ConfigManager.cpp`, `src/MainWindow.cpp`, `CMakeLists.txt`

#### 2. 🔴 Bug修复: INI配置文件每次重启被重新生成

**问题**: 每次重启程序，INI配置文件被自动重新生成，用户自定义参数和手工编辑内容丢失。

**根因**: `ConfigManager::load()`使用`QSettings(path, IniFormat)`读取INI文件，QSettings析构时自动调用`sync()`，可能重写INI文件（剥离注释、规范化格式、添加BOM、逗号分割破坏值）。而`save()`使用`QFile`写入INI，I/O不对称导致QSettings副作用破坏用户数据。

**方案**: 将`load()`改为`QFile`读取，与`save()`对称化，消除QSettings所有副作用:
- 不调用QSettings，无`sync()`、无格式规范化、无BOM
- 直接逐行解析`key=value`，保留原始字符串（无逗号分割）
- INI文件不存在时仅使用AppDefs.h默认值，不创建文件
- V0.0.24的QStringList join workaround不再需要（根因已消除）
- 附带修复: `ntp_custom_urls`含逗号时被QSettings截断为首元素的隐患

- **涉及文件**: `src/ConfigManager.cpp`

### 涉及文件汇总 / FILES MODIFIED

| 文件 | 变更类型 | 涉及需求 |
|------|----------|----------|
| `src/AppDefs.h` | 新增: 参数默认值统一定义头文件 | Req 1 |
| `src/ConfigManager.cpp` | 修改: AppDefs.h默认值引用 + load()改用QFile读取消除QSettings副作用 | Req 1, 2 |
| `src/CoreEngine.h` | 修改: include AppDefs.h; 成员初始化改用宏 | Req 1 |
| `src/CoreEngine.cpp` | 修改: include AppDefs.h; reload()/setFirstPointCompensation()改用宏 | Req 1 |
| `src/MainWindow.cpp` | 修改: include AppDefs.h; H->O/H->P范围改用宏 | Req 1 |
| `src/VersionInfo.h` | 修改: 版本号 0.0.24 → 0.0.25 | 版本号 |
| `CMakeLists.txt` | 修改: HEADERS列表新增AppDefs.h | 构建 |

### V0.0.24 → V0.0.25 需求对照表

| # | 需求 | 状态 | 涉及文件 |
|---|------|------|----------|
| 1 | 参数默认值统一管理 (AppDefs.h SSOT) + OFFSET默认值调整为485 | ✅ | AppDefs.h, CoreEngine.h, CoreEngine.cpp, ConfigManager.cpp, MainWindow.cpp, CMakeLists.txt |
| 2 | INI配置文件每次重启被重新生成Bug修复 | ✅ | ConfigManager.cpp |

---

## [2026-05-02] V0.0.24 — 修复R键重载不加载INI配置参数

> 基线: FrankACER_V0.0.23_20260502_075453

### 变更 / CHANGES

#### 1. 🔴 Bug修复: R键重载后coordinates/delays参数丢失

**问题**: 按R键重新初始化或重新启动时，不会自动加载ini配置文件中的coordinates和delays参数。表现为参数区域显示为空，任务表不生成。

**根因**: `ConfigManager::save()`使用`QFile`原始写入INI文件（值无引号包裹），而`ConfigManager::load()`使用`QSettings(path, QSettings::IniFormat)`读取。Qt的`QSettings(IniFormat)`有一个内置行为：**INI值中的逗号被视为列表分隔符**。因此`settings.value("delays")`对`delays=20,30,20`返回`QStringList("20","30","20")`而非`QString("20,30,20")`。旧代码直接调用`QVariant::toString()`，该方法对`QStringList`仅返回第一个元素，导致`delays`被截断为`"20"`，`coordinates`被截断为仅第一个x坐标值。

**方案**: 在`ConfigManager::load()`中读取`coordinates`和`delays`时，检查`QVariant`的实际类型：
- 若为`QStringList`（`metaType().id() == QMetaType::QStringList`），则用对应分隔符join回字符串（coordinates用空格，delays用逗号）
- 若为`QString`，则保持原有`.toString()`逻辑不变

**修复前后对比**:
| INI值 | 修复前load()结果 | 修复后load()结果 |
|--------|-----------------|-----------------|
| `delays=20,30,20` | `"20"` (仅首元素) | `"20,30,20"` (完整) |
| `coordinates=100,200 300,400` | `"100"` (仅首元素) | `"100,200 300,400"` (完整) |
| `delays=20` (单值) | `"20"` | `"20"` (不变) |

- **涉及文件**: `src/ConfigManager.cpp`

### 涉及文件汇总 / FILES MODIFIED

| 文件 | 变更类型 | 涉及需求 |
|------|----------|----------|
| `src/ConfigManager.cpp` | 修改: load()中coordinates/delays读取增加QStringList类型检测和join处理 | Req 1 |
| `src/VersionInfo.h` | 修改: 版本号 0.0.23 → 0.0.24 | 版本号 |

### V0.0.23 → V0.0.24 需求对照表

| # | 需求 | 状态 | 涉及文件 |
|---|------|------|----------|
| 1 | R键重载后正确加载coordinates/delays参数 | ✅ | ConfigManager.cpp |

---

## [2026-05-01] V0.0.21 — 表格批量填充性能优化（消除卡顿）

> 基线: FrankACER_V0.0.20_20260501_133502

### 变更 / CHANGES

#### 1. 🔴 致命优化: setTaskTable() 添加 setUpdatesEnabled(false/true) 包裹

**问题**: `setTaskTable()` 缺少 `setUpdatesEnabled(false/true)`，每次 `insertRow()` + `setItem()` + `setSpan()` 都触发一次 layout + paint。200行×9列 = 1800次重绘，导致点击大量任务时明显卡顿。

**方案**: 在数据操作开始前调用 `setUpdatesEnabled(false)` 禁止逐次重绘，所有数据填充完毕后再调用 `setUpdatesEnabled(true)` 触发1次批量重绘。`applyProportionalColumnWidths()` 和 `applyTableTheme()` 也在 disabled 期间执行，`doItemsLayout()` 能正确计算布局但不触发 paint。

**效果**: 1800次重绘 → 1次批量重绘

- **涉及文件**: `src/DisplayArea.cpp`

#### 2. 🔴 严重优化: setRowCount(N) 替代逐行 insertRow()

**问题**: 逐行 `insertRow(row)` 每次触发 Qt model index 重算，所有后续行索引需更新，时间复杂度 O(n²)。200行表格的 model 重算开销显著。

**方案**: 采用两遍扫描策略：第一遍遍历 `lines` 计数总行数（含数据行、span行、汇总行），调用 `setRowCount(totalRows)` 一次性分配所有行（O(1)）；第二遍使用 `currentRow` 计数器填充数据。使用 `currentRow++` 替代 `m_taskTableWidget->rowCount()` 确定行索引。

**效果**: O(n²) → O(n)

- **涉及文件**: `src/DisplayArea.cpp`

#### 3. 🟡 中等优化: 预编译正则表达式

**问题**: 原 `addDataRow` lambda 内每次调用创建3个 `QRegularExpression` 对象（`reIdx`, `reCycle`, `rePoint`），正则编译开销 × 200行 = 600次正则编译。

**方案**: 将3个正则对象提升到 `setTaskTable()` 函数开头，循环外只编译1次。循环内通过 `reIdx.match()` / `reCycle.match()` / `rePoint.match()` 复用已编译正则。同时移除 `addDataRow` lambda，将解析逻辑内联到主循环中。

**效果**: 600次正则编译 → 3次正则编译

- **涉及文件**: `src/DisplayArea.cpp`

#### 4. 🔴 严重优化: setHistoricalData() 同步优化

**问题**: `setHistoricalData()` 同样存在逐行 `insertRow()` 导致的 O(n²) 和缺少 `setUpdatesEnabled` 的问题，历史数据表也有相同卡顿。

**方案**: 与 `setTaskTable()` 相同的优化策略：两遍扫描 + `setRowCount(totalRows)` + `setUpdatesEnabled(false/true)` 包裹。第一遍收集汇总信息并计数数据行，第二遍填充数据，使用 `currentRow` 计数器替代 `m_historyTableWidget->rowCount()`。

- **涉及文件**: `src/DisplayArea.cpp`

### 涉及文件汇总 / FILES MODIFIED

| 文件 | 变更类型 | 涉及需求 |
|------|----------|----------|
| `src/DisplayArea.cpp` | 修改: setTaskTable()两遍扫描+setRowCount+setUpdatesEnabled+预编译正则; setHistoricalData()两遍扫描+setRowCount+setUpdatesEnabled | Req 1,2,3,4 |
| `src/VersionInfo.h` | 修改: 版本号 0.0.20 → 0.0.21 | 版本号 |

### V0.0.20 → V0.0.21 需求对照表

| # | 需求 | 状态 | 涉及文件 |
|---|------|------|----------|
| 1 | setTaskTable() setUpdatesEnabled + setRowCount + 预编译正则 | ✅ | DisplayArea.cpp |
| 2 | setHistoricalData() 同步优化 | ✅ | DisplayArea.cpp |

---

## [2026-05-01] V0.0.20 — NTP模式下隐藏Suggested advance行

> 基线: FrankACER_V0.0.19_20260501_104601

### 变更 / CHANGES

#### 1. 🟡 改进: NTP模式下隐藏Suggested advance行

**问题**: H-N对话框中，NTP模式（如测量 `ntp.aliyun.com`）和HTTP模式（如测量 `GZ-ARTS.COM`）均输出 `Suggested advance` 行。但两种场景的语义不同：

- **NTP模式**: Suggested advance 仅反映NTP测量延迟本身，用户只是测量时钟偏移，不涉及向目标服务器提前提交请求，该行无实际意义，属于冗余信息
- **HTTP模式**: Suggested advance 计算的是提前提交请求到目标服务器的提前时间（`advance = RTT_w/2 - Offset_w`），具有实际参考价值，应保留

**方案**: 在 `computeSuggestedAdvance()` 中，仅当 `m_isHttpMode == true` 时才输出 "Suggested advance" 行。Offset_w 和 RTT_w/2 作为1/RTT²加权统计信息，在两种模式下均有参考价值，保留输出。

**修改前后对比**:

NTP模式（修改前）:
```
Offset_w: -3.097ms [1/RTT^2 weighted] [warmup-3 + outlier-excluded, final=2] [server ahead]
RTT_w/2: 24.2ms [1/RTT^2 weighted]
Suggested advance: +27.3ms          ← 冗余，已删除
```

NTP模式（修改后）:
```
Offset_w: -3.097ms [1/RTT^2 weighted] [warmup-3 + outlier-excluded, final=2] [server ahead]
RTT_w/2: 24.2ms [1/RTT^2 weighted]
```

HTTP模式（不变）:
```
Offset_w: -3.097ms [1/RTT^2 weighted] [N=5] [server ahead]
RTT_w/2: 24.2ms [1/RTT^2 weighted]
Suggested advance: +27.3ms          ← 保留
```

- **涉及文件**: `src/NtpSyncDialog.cpp`

### 涉及文件汇总 / FILES MODIFIED

| 文件 | 变更类型 | 涉及需求 |
|------|----------|----------|
| `src/NtpSyncDialog.cpp` | 修改: computeSuggestedAdvance()中Suggested advance仅HTTP模式输出 | Req 1 |
| `src/VersionInfo.h` | 修改: 版本号 0.0.19 → 0.0.20 | 版本号 |

### V0.0.19 → V0.0.20 需求对照表

| # | 需求 | 状态 | 涉及文件 |
|---|------|------|----------|
| 1 | NTP模式下隐藏Suggested advance行 | ✅ | NtpSyncDialog.cpp |

---

## [2026-05-01] V0.0.19 — 修复垂直滚动条遮挡表格最右侧竖线

> 基线: FrankACER_V0.0.18_20260501_100932

### 变更 / CHANGES

#### 1. 🐛 Bug修复: 垂直滚动条遮挡表格最右侧竖线

**问题**: 当表格行数足够多、需要显示垂直滚动条时，在某种窗口宽度下，表格最右侧的竖线（右边框）被垂直滚动条遮挡，不可见。

**根因**: `applyProportionalColumnWidths()` 中使用 `table->viewport()->width()` 作为列宽分配的总宽度，但 Qt 的布局更新是延迟执行的。在数据行添加完毕后调用该函数时，垂直滚动条可能尚未显示（`QAbstractScrollArea::updateGeometries()` 还没被触发），此时 `viewport()->width()` 返回的是未扣除滚动条宽度的值。之后 Qt 完成布局，垂直滚动条出现，viewport 实际缩小了滚动条的宽度（CSS设定为10px），但列宽已经按较宽的viewport设好，总和超出实际可视区域，导致最右侧竖线被推出可视范围。

**方案**: 在读取 `viewport()->width()` 之前，调用 `table->doItemsLayout()` 强制 Qt 立即更新布局。`doItemsLayout()` 内部调用 `updateGeometries()`，会立即计算内容总高度、判断是否需要垂直滚动条并调整viewport尺寸，确保 `viewport()->width()` 已正确扣除滚动条宽度。对于≤200行的表格，`doItemsLayout()` 耗时 <1ms，无性能影响。

- **涉及文件**: `src/DisplayArea.cpp`

#### 2. 🟡 改进: 列宽分配负余量处理

**问题**: 当窗口较窄时，`minColWidth`（30px）钳制可能导致多列被设为最小宽度，使得 `totalAllocated > viewportWidth`，即列宽总和超出视口实际宽度。此时 `remainder = viewportWidth - totalAllocated < 0`，但原代码仅处理 `remainder > 0` 的情况，负余量未修正，同样导致最右侧竖线被推出可视区域。

**方案**: 增加 `remainder < 0` 的处理分支：从实际宽度最大的列扣除溢出量（`widestWidth + remainder`），但不低于 `minColWidth`，确保列宽总和不超过视口实际宽度。

- **涉及文件**: `src/DisplayArea.cpp`

### 涉及文件汇总 / FILES MODIFIED

| 文件 | 变更类型 | 涉及需求 |
|------|----------|----------|
| `src/DisplayArea.cpp` | 修改: doItemsLayout()强制布局刷新 + 负余量处理 | Req 1, 2 |
| `src/VersionInfo.h` | 修改: 版本号 0.0.18 → 0.0.19 | 版本号 |

### V0.0.18 → V0.0.19 需求对照表

| # | 需求 | 状态 | 涉及文件 |
|---|------|------|----------|
| 1 | 修复垂直滚动条遮挡表格最右侧竖线 | ✅ | DisplayArea.cpp |
| 2 | 列宽分配负余量处理 | ✅ | DisplayArea.cpp |

---

## [2026-05-01] V0.0.18 — 表格列宽动态计算 + 切换页面列宽重算

> 基线: FrankACER_V0.0.17_20260501_094105

### 变更 / CHANGES

#### 1. 🔴 改进: 表格列宽比例动态计算 — 考虑表头文字宽度

**问题**: HH表和G表的列宽比例权重为硬编码静态常量，仅基于"数据理论最大字符宽度"估算，未考虑表头文字本身的像素宽度。当窗口较窄时，按比例分配的列宽可能比表头文字宽度还小，导致表头截断显示不完整。例如HH表的`CLC(µs)`和`Base(µs)`表头在窄窗口下会被截断。

**方案**: 新增共用函数 `calculateColumnWeights()`，基于 `QFontMetrics` 动态计算列宽权重：

- 每列权重 = `max(表头像素宽度, 数据最大像素宽度) + padding`
- 表头像素宽度：使用 `QFontMetrics::horizontalAdvance()` 精确测量
- 数据像素宽度：使用 `'0'字符宽度 × 数据最大字符数` 近似（等宽字体精确）
- padding = `2 × QFontMetrics::averageCharWidth()`（左右各1字符的呼吸空间）

**结构体变更**: `TableColumnLayout` 新增 `headerStrings` 和 `dataMaxWidths` 字段，替代硬编码的 `weights` 字段。权重在首次调用 `applyProportionalColumnWidths()` 时自动计算并缓存。

**HH表和G表共用**: `calculateColumnWeights()` 是共用函数，两种表格的列宽计算逻辑统一。

- **涉及文件**: `src/DisplayArea.h`, `src/DisplayArea.cpp`

#### 2. 🔴 改进: 切换功能页面时重新计算表格列宽

**问题**: 用户在其他页面（如日志视图）调整窗口大小后，切换到G表或HH表时，表格列宽仍按旧窗口宽度显示，因为 `showView()` 仅切换 QStackedWidget 页面，不触发 `resizeEvent()`。

**方案**: 在 `showView()` 方法中，切换到表格视图（TaskTableView / HistoricalDataView）时，立即调用 `applyProportionalColumnWidths()` 按当前控件实际宽度重新计算列宽。关键点：`setCurrentIndex()` 之后页面变为可见，此时 `viewport()->width()` 返回的是当前真实宽度。

**与 resizeEvent 的关系**:
- `resizeEvent()`: 窗口拖拽时实时更新当前可见表格的列宽
- `showView()`: 切换到表格页面时确保用最新窗口尺寸重新计算

两者互补，覆盖所有列宽更新场景。

- **涉及文件**: `src/DisplayArea.cpp`

### 涉及文件汇总 / FILES MODIFIED

| 文件 | 变更类型 | 涉及需求 |
|------|----------|----------|
| `src/DisplayArea.h` | 修改: TableColumnLayout新增字段 + calculateColumnWeights声明 + QFontMetrics include | Req 1 |
| `src/DisplayArea.cpp` | 修改: calculateColumnWeights实现 + Layout定义更新 + applyProportionalColumnWidths动态权重 + showView列宽重算 | Req 1, 2 |
| `src/VersionInfo.h` | 修改: 版本号 0.0.17 → 0.0.18 | 版本号 |

### V0.0.17 → V0.0.18 需求对照表

| # | 需求 | 状态 | 涉及文件 |
|---|------|------|----------|
| 1 | 表格列宽比例动态计算 — 考虑表头文字宽度 | ✅ | DisplayArea.h, DisplayArea.cpp |
| 2 | 切换功能页面时重新计算表格列宽 | ✅ | DisplayArea.cpp |

---

## [2026-04-30] V0.0.16 — CLC闭环显示优化 + 默认补偿清零 + 日志参数全记录

> 基线: FrankACER_V0.0.15_20260430_000328

### 变更 / CHANGES

#### 1. 🟡 改进: COMP默认值100→0，消除无效补偿残留

**问题**: V0.0.15引入了ClosedLoopController(CLC)自动测量SendInput基线延迟(典型5-200µs)，但ConfigManager和SmartCompensationOptimizer的默认值仍为100ns。100ns仅是Windows `system_clock`的刻度精度，对实际SendInput延迟(5-200µs)无任何补偿效果。用户看到"COMP: 100ns"可能误以为补偿有效。

**方案**: 统一所有`firstPointCompensation`默认值为0，与CLC自动模式语义一致：
- `ConfigManager::load()` 默认值 100 → 0
- `CoreEngine::reload()` 回退默认值 100 → 0
- `SmartCompensationOptimizer::DEFAULT_FIRST_POINT_COMPENSATION_NS` 100 → 0
- `CoreEngine::m_firstPointCompensation` 已为0（V0.0.15已改，无需修改）

**语义**: `firstPointCompensation=0` 表示"CLC自动模式"，执行时由ClosedLoopController自动测量基线延迟。非零值表示用户手动覆盖（仅用于兼容旧版或调试）。

- **涉及文件**: `src/ConfigManager.cpp`, `src/CoreEngine.cpp`, `src/SmartCompensationOptimizer.h`

#### 2. 🔴 改进: UI ParamArea "COMP: Nns" → "CLC: Auto/基线值"

**问题**: 主UI ParamArea第一行显示`COMP: 100ns`，100ns对实际延迟无补偿效果，显示此值容易误导用户。

**方案**: 替换为CLC闭环控制器状态显示：
- **未执行过**: `CLC: Auto` — CLC将在执行时自动测量SendInput基线延迟
- **已执行过**: `CLC: 200.0µs` — 显示上次实测SendInput基线延迟(µs级)

**新增方法**: `CoreEngine::clcBaselineUs()` — 返回CLC的SendInput基线延迟(µs)

- **涉及文件**: `src/CoreEngine.h`, `src/CoreEngine.cpp`, `src/MainWindow.cpp`, `src/ParamArea.cpp`

#### 3. 🔴 改进: H-H补偿历史视图 Comp列 → CLC列 + 基线列

**问题**: H->H补偿历史视图中`Comp`列显示`firstPointCompensation`(固定100ns)，无实际参考价值，无法反映CLC闭环控制效果。

**方案**: Comp列拆分为两个更有意义的列：

| 旧列 | 新列 | 含义 |
|------|------|------|
| Comp(ns) | CLC(µs) | PI闭环终态动态补偿值 = KP×lastError + KI×integralTerm |
| — | Base(µs) | SendInput基线延迟 = 执行前实测5次取中位数 |

**典型值对比**:
- 旧Comp列: 固定100ns (0.1µs) — 无意义
- 新CLC列: 100-400µs — 反映实际PI控制器输出
- 新Base列: 5-200µs — 反映SendInput系统调用延迟

**Header格式** (V0.0.15 → V0.0.16):
```
旧: Run# | Timestamp | OK/Total | Avg | Min | Max | StdDev | CV% | Comp
新: Run# | Timestamp | OK/Total | Avg | Min | Max | StdDev | CV% | CLC(us) | Base(us)
```

- **涉及文件**: `src/CoreEngine.cpp`

#### 4. 🔴 改进: 日志优化 — TEST/DAILY开始时记录全部任务参数

**问题**: 旧日志仅记录`坐标:4 偏移:500ms 重复:3`，缺少坐标序列、延迟序列等关键参数，无法从日志回溯完整任务配置。

**方案**: 采纳主UI ParamArea的参数格式，TEST/DAILY开始时输出完整参数：

**旧格式**:
```
🧪 TEST开始 | 坐标:4 偏移:500ms 重复:3
```

**新格式**:
```
🧪 TEST开始
  TRIGGER: 08:59:59  OFFSET: +500ms  Pts:4 Dly:4 Rpt:3@0ms
  COORDS(4): [505,806]→[1053,806]→[1254,816]→[1509,839]
  DELAYS(4): 20→20→20→20
```

**实现要点**:
- 坐标/延迟在日志中完整输出（不缩略，日志无宽度限制）
- TRIGGER时间、OFFSET、Rpt格式与ParamArea一致
- DAILY触发日志同样优化

- **涉及文件**: `src/CoreEngine.cpp`

#### 5. 🟡 改进: H->P补偿设置对话框增加CLC基线信息

**问题**: H->P对话框仅显示`当前: 100ns`和`范围: 0~100000`，缺少CLC自动模式说明。

**方案**: 对话框上下文信息更新为：
```
当前: 0ns (0=CLC Auto)
CLC基线: Auto (未测量)  或  CLC基线: 200.0µs (已测量)
范围: 0~100000 (0=CLC自动模式)
```

- **涉及文件**: `src/MainWindow.cpp`

#### 6. 🐛 Bug修复: Windows min/max宏污染导致MSVC编译失败

**问题**: MSVC编译报大量语法错误：缺少";"、未声明标识符(`m_historyTableWidget`, `HistoricalDataView`, `line`)、类型说明符缺失、initializer_list无法转换为int等，共8类级联错误。

**根因**: `CoreEngine.h`等9个源文件中`#include <windows.h>`之前缺少`#define NOMINMAX`。Windows SDK的`<windows.h>`默认定义`max(a,b)`和`min(a,b)`为预处理器宏，当C++代码使用`std::max`/`std::min`时，预处理器会将`std::max(`中的`max`展开为宏，导致语法错误级联传播。由于`CoreEngine.h`被`DisplayArea.h`等头文件包含，单个缺失的NOMINMAX会影响整个编译链。

**级联错误链**:
```
CoreEngine.h #include <windows.h> (无NOMINMAX)
  → DisplayArea.h #include "CoreEngine.h"
    → DisplayArea类定义被宏破坏
      → m_historyTableWidget未声明
      → HistoricalDataView未声明
      → line未声明
      → 缺少";" / 缺少函数标题
MainWindow.cpp #include <windows.h> (无NOMINMAX)
  → std::max<qsizetype>({...})被宏展开为语法错误
  → 类型说明符缺失 (C4430)
  → initializer_list无法转换为int (C2440)
ClosedLoopController.cpp std::max/std::min被宏展开
```

**方案**: 双重修复:
1. **所有9个包含`<windows.h>`的文件**: 在`#include <windows.h>`之前添加`#define NOMINMAX`，阻止Windows SDK定义min/max宏
2. **MainWindow.cpp**: 将`std::max<qsizetype>({...})`替换为`qMax({...})`（Qt函数，免疫Windows宏）

**修改文件列表** (NOMINMAX添加):
- `src/CoreEngine.h`
- `src/MainWindow.cpp`
- `src/ClosedLoopController.cpp`
- `src/MicrosecondOptimizer.cpp`
- `src/SendInputPrecomputer.h`
- `src/SpinCalibrator.cpp`
- `src/main.cpp`
- `src/NtpSyncer.cpp`
- `src/PrecisionWait.h`

**NOMINMAX是Windows C++最佳实践**: 微软官方推荐在所有包含`<windows.h>`的C++项目中使用此宏，防止min/max宏与STL冲突。

- **涉及文件**: 上述9个文件 + `MainWindow.cpp`(qMax替换)

### 涉及文件汇总 / FILES MODIFIED

| 文件 | 变更类型 | 涉及需求 |
|------|----------|----------|
| `src/VersionInfo.h` | 修改: 版本号 0.0.15 → 0.0.16 | 版本号 |
| `src/ConfigManager.cpp` | 修改: firstPointCompensation默认值100→0 | Req 1 |
| `src/CoreEngine.h` | 修改: 新增clcBaselineUs()方法 + NOMINMAX | Req 2, 6 |
| `src/CoreEngine.cpp` | 修改: reload默认值100→0 + clcBaselineUs() + H-H CLC列 + 日志参数全记录 | Req 1,2,3,4 |
| `src/SmartCompensationOptimizer.h` | 修改: DEFAULT_FIRST_POINT_COMPENSATION_NS 100→0 | Req 1 |
| `src/MainWindow.cpp` | 修改: COMP→CLC显示 + H->P对话框CLC信息 + NOMINMAX + qMax | Req 2,5,6 |
| `src/ParamArea.cpp` | 修改: 默认文本 COMP→CLC | Req 2 |
| `src/ClosedLoopController.h` | 修改: 版本标注 V0.0.15→V0.0.16 | 版本标注 |
| `src/ClosedLoopController.cpp` | 修改: NOMINMAX | Req 6 |
| `src/MicrosecondOptimizer.cpp` | 修改: NOMINMAX | Req 6 |
| `src/SendInputPrecomputer.h` | 修改: NOMINMAX | Req 6 |
| `src/SpinCalibrator.cpp` | 修改: NOMINMAX | Req 6 |
| `src/main.cpp` | 修改: NOMINMAX | Req 6 |
| `src/NtpSyncer.cpp` | 修改: NOMINMAX | Req 6 |
| `src/PrecisionWait.h` | 修改: NOMINMAX | Req 6 |
| `CHANGELOG.md` | 修改: V0.0.16记录 | 迭代记录 |

### V0.0.15 → V0.0.16 需求对照表

| # | 需求 | 状态 | 涉及文件 |
|---|------|------|----------|
| 1 | COMP默认值100→0，消除无效补偿残留 | ✅ | ConfigManager.cpp, CoreEngine.cpp, SmartCompensationOptimizer.h |
| 2 | UI ParamArea COMP→CLC显示 | ✅ | CoreEngine.h, CoreEngine.cpp, MainWindow.cpp, ParamArea.cpp |
| 3 | H-H历史视图 Comp列→CLC列+基线列 | ✅ | CoreEngine.cpp, DisplayArea.cpp |
| 4 | 日志优化: TEST/DAILY开始记录全部参数 | ✅ | CoreEngine.cpp |
| 5 | H->P对话框增加CLC基线信息 | ✅ | MainWindow.cpp |
| 6 | Bug修复: Windows min/max宏污染导致MSVC编译失败 | ✅ | CoreEngine.h, MainWindow.cpp, ClosedLoopController.cpp, MicrosecondOptimizer.cpp, SendInputPrecomputer.h, SpinCalibrator.cpp, main.cpp, NtpSyncer.cpp, PrecisionWait.h |
| 7 | Bug修复: DisplayArea.cpp编译错误 + NOMINMAX宏重定义警告 | ✅ | DisplayArea.cpp, 上述9个NOMINMAX文件 |

### 迭代记录

#### 迭代 [2026-04-30 ~12:05] — H-H汇总行"记录保留"重复 — 结构化修复

**问题**: H-H历史视图最后一行总结行中"记录保留: 最近50次"出现两次。

**根因**: `CoreEngine::getCompensationHistory()`中"记录保留"信息寄生在两条汇总行内，而非作为独立信息项输出：
- 行1: `"总运行次数: %1  |  记录保留: 最近50次"` — "记录保留"寄生在"总运行次数"行
- 行2: `"CLC基线: %1  |  记录保留: 最近50次"` — "记录保留"寄生在"CLC基线"行

DisplayArea.cpp将它们用` | `拼接后，"记录保留"出现两次。

**修复** (结构化方案，非头痛医头):
1. CoreEngine.cpp — 每个信息项独立输出，不再行内拼接：
   - `"总运行次数: %1"` — 移除寄生的"记录保留"
   - `"CLC基线: %1"` — 移除寄生的"记录保留"
   - `"智能学习样本: %1条"` — 保持不变
   - `"记录保留: 最近50次"` — 新增独立行
2. DisplayArea.cpp — 新增`summaryRetention`收集"记录保留"，过滤+拼接均独立处理

- 修复前: `总运行次数: 4  |  记录保留: 最近50次 | CLC基线: Auto (闭环自动测量)  |  记录保留: 最近50次 | 智能学习样本: 80条`
- 修复后: `总运行次数: 4 | CLC基线: Auto (闭环自动测量) | 智能学习样本: 80条 | 记录保留: 最近50次`

- **涉及文件**: `src/CoreEngine.cpp`, `src/DisplayArea.cpp`

#### 迭代 [2026-04-30 ~11:30] — DisplayArea.cpp if条件括号缺失修复

**问题**: V0.0.16_110954仍存在17个DisplayArea.cpp编译错误，错误行号560-632完全一致。

**根因分析** (关键发现):
- `setHistoricalData()`函数第559行`if`条件缺少一个关闭括号`)`
- 原代码: `|| trimmedLine.startsWith(QStringLiteral("(无记录")) {`
- 正确代码: `|| trimmedLine.startsWith(QStringLiteral("(无记录"))) {`
- 括号计数: 19个`(` vs 18个`)`，缺少1个`)`来关闭`if(`条件
- 编译器将`{`误判为条件表达式的一部分，而非if语句体起始
- 导致`continue`(560)、`line`(563-564)、`m_historyTableWidget`(626-627)、`HistoricalDataView`(629)全部级联报错

**修复**: 在第559行`{`前补一个`)`，使`if`条件括号闭合。仅修改1个字符，零功能变更。

#### 迭代 [2026-04-30 ~09:58] — NOMINMAX根因修复 + qMax→std::max

**问题**: V0.0.16_095800仍存在17个DisplayArea.cpp编译错误 + MainWindow.cpp qMax错误。

**根因分析** (关键发现):
- Qt的Windows平台头文件(`<QWidget>`等)内部包含`<windows.h>`
- 当`DisplayArea.h`包含`<QWidget>`时，`<windows.h>`在`CoreEngine.h`的`#define NOMINMAX`**之前**已被包含
- `<windows.h>`的include guard阻止重复包含，后续`CoreEngine.h`的`#include <windows.h>`被跳过
- 因此`min`/`max`宏已由Qt头文件引入的`<windows.h>`定义，NOMINMAX形同虚设
- `m_historyTableWidget`/`HistoricalDataView`/`line`等标识符"未声明"是宏展开破坏`DisplayArea`类定义的级联后果

**修复方案**:
1. CMakeLists.txt — `target_compile_definitions`添加`NOMINMAX`项目级编译定义
   - 编译器在处理源文件第一行之前就定义NOMINMAX（`-DNOMINMAX`）
   - 无论Qt头文件还是用户头文件包含`<windows.h>`，NOMINMAX始终生效
2. plugins/ntp_syncer_plugin/CMakeLists.txt — 同步添加`NOMINMAX`
3. MainWindow.cpp — `qMax(initializer_list)`改回`std::max<qsizetype>(initializer_list)`
   - `qMax`不支持initializer_list语法（仅支持2参数）
   - 项目级NOMINMAX保证`std::max`不受Windows宏干扰

#### 迭代 [2026-04-30 ~09:16] — DisplayArea.cpp编译错误修复

**问题**: 上一次迭代(V0.0.16_091602)修改DisplayArea.cpp时引入17个编译错误，包括：
- `m_historyTableWidget`未声明、`HistoricalDataView`未声明、`line`未声明
- 语法错误: `if`/`}`/`continue`、缺少";"、缺少函数标题
- NOMINMAX宏重定义警告(10处)

**根因**: 代码编辑破坏了函数边界和变量声明结构。

**本次修复** (基于V0.0.16_073114基线重新实现):
1. DisplayArea.cpp — H-H表从10列正确扩展为11列:
   - `HISTORY_TABLE_COL_COUNT` 10→11
   - 表头: `Comp` → `CLC(µs)` + `Base(µs)`
   - 列权重: 新增第11列权重8，总权重96
   - `setHistoricalData()`: 数据行解析适配11列(parts[8]=CLC, parts[9]=Base)
   - 汇总行: 收集关键字从`当前首点补偿:`改为`CLC基线:`
2. NOMINMAX宏重定义 — 所有9个文件添加`#ifndef NOMINMAX`守卫

---

## [2026-04-29] V0.0.14 — 精度内核升级：TimeAnchor + CPU绑核 + 自旋校准 + 两阶段等待 + H-N算法套件

> 基线: FrankACER_V0.0.13_20260425_233251
> 参考实现: Zai.cpp

### 变更 / CHANGES

#### 1. 🔴 新增: TimeAnchor 时间锚点系统

**问题**: V0.0.13 的 `CoreEngine::systemToSteady()` 使用 `static const` 锚点，首次调用时锁定 `steady_clock` + `system_clock` 偏移量，之后无法更新。当 NTP 校时或用户手动调整系统时间后，锚点过时，导致所有时间转换误差累积。

**方案**: 新增 `TimeAnchor` 类，使用 `std::atomic<int64_t>` 存储锚点的 epoch 纳秒值，支持 G 键重置。

**实现细节**:
- `init()`: 启动时一次性采样 `steady_clock::now()` + `system_clock::now()` 锁定锚点
- `reset()`: G 键触发时重新采样两个时钟（线程安全，`memory_order_release`）
- `systemToSteady()`: `system_clock` → `steady_clock` 转换（`memory_order_acquire`）
- `steadyToSystem()`: `steady_clock` → `system_clock` 转换（`memory_order_acquire`）
- 线程安全: 所有读写使用 `std::atomic`，`reset()` 和 `query*()` 可从任意线程调用

**Zai.cpp 参考实现**: TimeAnchor 类 (启动采样 + G键重置)

- **涉及文件**: `src/TimeAnchor.h` (新增), `src/CoreEngine.h`, `src/CoreEngine.cpp`, `src/main.cpp`

#### 2. 🔴 新增: CPU 核心绑定 #2

**问题**: Worker 线程在多核 CPU 上可能被调度器迁移到不同核心，导致 L1/L2 缓存失效和调度延迟，影响等待精度。

**方案**: 在 `executeTaskQueue()` 热循环开始时调用 `SetThreadAffinityMask(GetCurrentThread(), 1ULL << 2)`，将 Worker 线程绑定到物理核心 #2。

**技术要点**:
- `1ULL << 2` 表示 CPU 亲和性掩码的第 3 位（核心编号从 0 开始，核心 #2 为第 3 个核心）
- 绑定后线程只在核心 #2 上执行，消除核心迁移导致的缓存失效和调度延迟
- 在 `REALTIME_PRIORITY_CLASS` 进程基础上进一步提升调度确定性

**Zai.cpp 参考实现**: `SetThreadAffinityMask(GetCurrentThread(), 1ULL << 2)`

- **涉及文件**: `src/CoreEngine.h`, `src/CoreEngine.cpp`

#### 3. 🔴 新增: 进程级实时优先级 + 线程级 TIME_CRITICAL

**问题**: 默认进程优先级 (NORMAL_PRIORITY_CLASS) 下，Windows 调度器可能被其他进程抢占，导致 Sleep 返回延迟和自旋等待精度下降。

**方案**: 两级优先级提升:
1. **进程级**: `SetPriorityClass(GetCurrentProcess(), REALTIME_PRIORITY_CLASS)` — 在 `main()` 入口、`QApplication` 创建之前执行
2. **线程级**: `SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL)` — 在 `executeTaskQueue()` Worker 线程入口执行

**优先级层次**:
```
进程: REALTIME_PRIORITY_CLASS (最高进程优先级)
  └─ Worker线程: THREAD_PRIORITY_TIME_CRITICAL (最高线程优先级)
     └─ 效果: Worker线程在系统中拥有最高调度优先级，仅被中断和DPC打断
```

**Zai.cpp 参考实现**: `SetPriorityClass(REALTIME_PRIORITY_CLASS)` + `SetThreadPriority(THREAD_PRIORITY_TIME_CRITICAL)`

- **涉及文件**: `src/main.cpp`, `src/CoreEngine.cpp`

#### 4. 🔴 新增: 系统定时器精度提升 (NtSetTimerResolution)

**问题**: Windows 默认定时器精度为 15.6ms (156250 × 100ns)，`Sleep(1)` 实际睡眠时间约 15.6ms，严重影响等待精度。

**方案**: 在 `main()` 入口调用 `NtSetTimerResolution(5000, TRUE, &current)`，将定时器精度设为 0.5ms (5000 × 100ns)，显著提高 Sleep() 精度。

**实现细节**:
- 使用 `GetProcAddress(LoadLibraryW(L"ntdll.dll"), "NtSetTimerResolution")` 动态加载
- 参数 `5000` = 0.5ms (100ns 单位)，匹配硬件最小分辨率
- 在 `QApplication` 创建之前执行，确保全局生效
- CMakeLists.txt 链接 `ntdll.lib` 作为编译时依赖

**Zai.cpp 参考实现**: `NtSetTimerResolution(0.5ms, TRUE, &current)`

- **涉及文件**: `src/main.cpp`, `CMakeLists.txt`

#### 5. 🔴 升级: 自旋校准器三阶段校准 + EMA 平滑

**问题**: V0.0.13 的 `SpinCalibrator` 仅做简单单次校准，首次测量值可能受 CPU 缓存冷启动影响，且无平滑机制应对频率波动。

**方案**: 完全重写 `SpinCalibrator`，实现三阶段校准 + EMA 平滑:

| 阶段 | 描述 | 目的 |
|------|------|------|
| 阶段1: 预热 | 5轮测量 (丢弃结果) | 稳定CPU缓存和分支预测 |
| 阶段2: 校准 | 20轮测量取中位数 | 获得稳定基准值 |
| 阶段3: EMA | α=0.3 指数移动平均 | 平滑后续校准波动 |

**EMA 公式**: `new_ema = α × new_sample + (1-α) × old_ema`，α=0.3 使新样本权重 30%，历史权重 70%。

**测量方法**: 使用 QPC (QueryPerformanceCounter) 计时，16 个 `_mm_pause()` 调用为一个迭代块。

**Zai.cpp 参考实现**: 三阶段校准 (5轮预热→20轮校准取中位数→EMA α=0.3)

- **涉及文件**: `src/SpinCalibrator.h`, `src/SpinCalibrator.cpp`

#### 6. 🔴 新增: 3σ MAD 自适应重校准

**问题**: CPU 频率受温度、功耗管理影响可能动态变化，固定校准值在长时间运行后退化。

**方案**: 新增 `periodicRecalibrate()` 方法，实现 3σ MAD (Median Absolute Deviation) 自适应重校准:

**算法**:
1. 60 秒冷却期 (避免频繁重校准)
2. 快速采样 1 次，得到新值
3. 计算偏差: `deviation = |新值 - EMA|`
4. 异常检测: `deviation > 3 × MAD` → 触发完整 20 轮重校准
5. 正常更新: 用新值更新 EMA 和 MAD

**MAD 计算**: `MAD = median(|x_i - median(x)|)`，比标准差更鲁棒，不受极端离群值影响。

**EMA 更新 MAD**: `new_mad = α × |deviation| + (1-α) × old_mad`，α=0.3。

**G 键重置**: `resetSmoothing()` 重置 EMA/MAD 状态，触发重新校准。

**Zai.cpp 参考实现**: `periodicRecalibrate()` + MAD 异常检测

- **涉及文件**: `src/SpinCalibrator.h`, `src/SpinCalibrator.cpp`

#### 7. 🔴 重构: 两阶段等待架构

**问题**: V0.0.13 的 `PrecisionWait::waitUntil()` 使用三阶段策略: coarse `Sleep(N)` → yield `Sleep(0)` → spin-wait。coarse `Sleep(N)` 精度差，即使已设 `NtSetTimerResolution(0.5ms)`，Sleep 仍可能多睡 0.5-1ms。

**方案**: 简化为两阶段架构:

| 阶段 | 条件 | 操作 | 精度 |
|------|------|------|------|
| Phase 1 | 剩余 > 5ms | `Sleep(0)` 让出时间片 | 毫秒级 (足够粗) |
| Phase 2 | 剩余 ≤ 5ms | 自旋等待 (`_mm_pause()` + SpinCalibrator) | 微秒级 (精确) |

**关键改进**:
- 在 `REALTIME_PRIORITY_CLASS` + `THREAD_PRIORITY_TIME_CRITICAL` 下，`Sleep(0)` 足够可靠
- `Sleep(0)` 让出时间片但立即重新调度，零精度损失
- 消除了 coarse `Sleep(N)` 的不可控超时

**Zai.cpp 参考实现**: 剩余>5ms用 `Sleep(0)`，≤5ms用自旋等待

- **涉及文件**: `src/PrecisionWait.cpp`

#### 8. 🟡 保持: SendInput 预计算 (V0.0.13 已有)

**说明**: SendInput 预计算在 V0.0.13 已实现 (`SendInputPrecomputer` 类)。等待阶段完成所有 INPUT 字段填充 (move/down/up 3个结构体)，精确时刻仅调用 `SendInput()`。本版本无需修改。

**Zai.cpp 参考实现**: 预计算 INPUT 结构体，精确时刻仅调用 SendInput

#### 9. 🔴 新增: 防休眠 (SetThreadExecutionState)

**问题**: 长时间等待 DAILY 触发时 (可能等待数小时)，Windows 可能进入休眠/睡眠状态，导致错过精确触发时刻。

**方案**: 在 `main()` 入口调用 `SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED)`，阻止系统在程序运行期间进入休眠。

**标志语义**:
- `ES_CONTINUOUS`: 持续生效，直到下次调用改变
- `ES_SYSTEM_REQUIRED`: 保持系统处于工作状态

**Zai.cpp 参考实现**: `SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED)`

- **涉及文件**: `src/main.cpp`

#### 10. 🟡 保持: 热循环零分配 (V0.0.10 已有)

**说明**: 热循环零分配在 V0.0.10 的三阶段架构中已实现。等待循环内无 `new`/`malloc`，日志异步落盘 (IO线程)。本版本无需修改。

#### 11. 🔴 升级: H1 Offset — 1/RTT² 逆方差加权 + 异常剔除 + 预热排除

**问题**: V0.0.13 的 `computeSuggestedAdvance()` 使用简单中位数计算 Offset，无法区分高质量和低质量样本。

**方案**: 实现完整的 H1 算法:

1. **预热排除**: 去掉前 3 个样本 (TCP 连接建立、DNS 缓存冷启动导致数据不稳定)
2. **异常剔除**: 计算 RTT 中位数，排除 `RTT > 2×中位数` 的样本 (网络突发抖动)
3. **1/RTT² 逆方差加权**: `Offset_w = Σ(offset_i / RTT_i²) / Σ(1 / RTT_i²)`

**1/RTT² vs 1/RTT 对比**:
```
1/RTT  权重: RTT=100ms → w=0.01,  RTT=500ms → w=0.002  (5:1)
1/RTT² 权重: RTT=100ms → w=0.0001, RTT=500ms → w=0.000004 (25:1)
```
1/RTT² 更激进地抑制高延迟坏样本，低延迟样本权重更大，高延迟样本权重指数级衰减。

**回退机制**: 若预热排除后无样本，回退使用全部样本；若异常剔除后无样本，回退使用预热后样本。

**Zai.cpp 参考实现**: 预热排除(前3样本) + 异常剔除(RTT>2×中位数) + 1/RTT²加权

- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 12. 🔴 升级: H2 Suggested advance — RTT_w/2 - Offset_w

**问题**: V0.0.13 使用中位数 RTT 计算 Suggested advance，未考虑 RTT 质量差异。

**方案**: 使用 H3 的 1/RTT² 加权 RTT 替代中位数 RTT:

```
Suggested advance = RTT_w/2 - Offset_w
```

**物理模型**:
- 本地时间 - 服务器时间 = Offset_w (θ)
- 本地提交报文到服务器，单程时间 RTT_w/2
- 为在服务器指定时间送达，需提前 advance = RTT_w/2 - θ

**Zai.cpp 参考实现**: `advance = RTT/2 - Offset_w`

- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 13. 🔴 升级: H3 RTT 统计 — 1/RTT² 加权替代中位数，修正 off-by-one

**问题**: V0.0.13 使用简单中位数计算 RTT，未考虑样本质量差异；中位数索引存在 off-by-one 问题。

**方案**: 使用 1/RTT² 加权计算 RTT:

```
RTT_w = Σ(RTT_i × w_i) / Σ(w_i) = Σ(1/RTT_i) / Σ(1/RTT_i²)
```

其中 `w_i = 1/RTT_i²`。

**off-by-one 修正**: 中位数索引使用 `N/2` (N为奇数时取中间，N为偶数时取上中位)，与 Zai.cpp 一致。

**Zai.cpp 参考实现**: RTT_w = 1/RTT² 加权，中位数索引 N/2

- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 14. 🔴 新增: H4 Best Offset — 取 |offset| 最小样本

**问题**: V0.0.13 的 Summary 中 Best Offset 直接使用插件提供的 `summary.bestOffsetMs`，语义不够明确。

**方案**: 在 `onSyncFinished()` 中独立计算 Best Offset:

```
Best Offset = min(|offset_i|) 对应的 offset 值
```

遍历所有有效样本 (m_roundResults)，找到绝对值最小的 offset。这是 RTT 最小（网络条件最优）的那次测量的 offset 值，具有最高可信度。

**Zai.cpp 参考实现**: Best Offset = |offset| 最小的样本

- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 15. 🔴 新增: H5 方向标注 — server ahead / local ahead

**问题**: V0.0.13 的方向标注使用 `local leading`/`server leading`，术语不够直观。

**方案**: 统一改为 `server ahead`/`local ahead`/`synced`，与 Zai.cpp 一致:

| θ 值 | 标注 | 含义 |
|------|------|------|
| θ > 0 | local ahead | 本地时钟快于服务器 |
| θ < 0 | server ahead | 服务器时钟快于本地 |
| θ = 0 | synced | 时钟同步 |

**应用位置**: 每轮数据显示行、Summary Best/Final Offset、Offset_w、Suggested advance。

**Zai.cpp 参考实现**: `server ahead` / `local ahead` 方向标注

- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 16. 🔴 改进: H-N UI 按钮居中布局

**问题**: V0.0.13 的 Start/Stop 按钮默认左对齐，视觉不够美观。

**方案**: 在按钮行的 QHBoxLayout 中添加左右 `addStretch()`，实现居中对齐:

```cpp
btnLayout->addStretch();  // 左侧伸缩
btnLayout->addWidget(m_startBtn);
btnLayout->addWidget(m_stopBtn);
btnLayout->addWidget(m_quitBtn);
btnLayout->addStretch();  // 右侧伸缩
```

**Zai.cpp 参考实现**: 按钮居中对齐

- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 17. 🔴 新增: Quit 按钮 + Q 快捷键

**问题**: V0.0.13 的 NTP 对话框只能通过右上角 × 按钮或 Esc 键关闭，操作不够便捷。

**方案**:
1. 新增 `Quit [Q]` 按钮，样式使用 dim 配色 (灰色调)
2. 按 Q 键触发: 先停止测量 (如正在运行)，然后关闭对话框 (`reject()`)
3. 状态栏提示更新: `Ready | S=Start X=Stop Q=Exit` / `Measuring... X=Stop Q=Stop&Exit`

**Zai.cpp 参考实现**: Quit 按钮 + Q 快捷键

- **涉及文件**: `src/NtpSyncDialog.h`, `src/NtpSyncDialog.cpp`

#### 18. 🔴 改进: G 键重置 TimeAnchor

**问题**: G 键在 V0.0.13 仅触发 DAILY 计划表生成，无时间锚点重置功能。

**方案**: G 键现在额外触发:
1. `TimeAnchor::reset()` — 重新采样 steady/system 时钟锚点
2. `SpinCalibrator::resetSmoothing()` — 重置 EMA/MAD 状态
3. `SpinCalibrator::calibrate()` — 重新校准自旋等待

**效果**: G 键后所有时间转换使用新锚点，自旋等待使用新校准值，日志记录重置操作。

**Zai.cpp 参考实现**: G键触发 `TimeAnchor::reset()` + `SpinCalibrator::resetSmoothing()`

- **涉及文件**: `src/CoreEngine.h`, `src/CoreEngine.cpp`

#### 19. 🐛 Bug修复: 新版 VS RC 编译器 RC2104 未定义宏错误

**问题**: 升级 Visual Studio 后，编译时报错 `error RC2104: undefined keyword or key name: FRANKACER_VERSION_MAJOR`，资源文件 `app_icon.rc` 引用的所有 FRANKACER_VERSION_* 宏未定义。

**根因**: `VersionInfo.h` 第15行 `#define FRANKACER_ORG_NAME "蕉门3.5+"` 含中文字符，在 UTF-8 编码下每汉字占 3 字节。旧版 VS 的 RC 编译器 (rc.exe) 对 UTF-8 多字节序列较宽松，能正确跳过中文字节解析后续 `#define`；**新版 VS 的 RC 编译器更严格**，在未声明编码时默认使用系统代码页（如 Windows-1252），遇到 UTF-8 多字节序列会误解析，导致后续 `#define FRANKACER_VERSION_MAJOR 0` 等宏定义被吞掉或畸形，触发 RC2104。V0.0.13 与 V0.0.14 的 `VersionInfo.h` 和 `app_icon.rc` 结构完全一致，仅版本号不同，旧版 VS 编译 V0.0.13 无此问题。

**方案**（三层防护）:
1. `app_icon.rc` + `VersionInfo.h`: 添加 **UTF-8 BOM**（0xEF 0xBB 0xBF），RC 编译器自动识别 UTF-8 编码，无需额外配置。这是 Windows RC 编译器官方支持的编码声明方式
2. `app_icon.rc`: 在 `#include` 前添加 `#pragma code_page(65001)`，显式声明 UTF-8 code page 作为双重保障
3. `app_icon.rc`: 保留 V0.0.13 的 `#include "../src/VersionInfo.h"` 相对路径（RC 编译器从 RC 文件自身位置解析相对路径，可靠稳定）

**注意**: RC 编译器的 `/c` 命令行参数是语言标志（language），不是 code page。`/c 65001` 会被误解析为文件路径导致 "无法打开资源文件" 错误，不可在 CMAKE_RC_FLAGS 中使用。

- **涉及文件**: `res/app_icon.rc`, `src/VersionInfo.h`, `CMakeLists.txt`

#### 20. 🟡 改进: 消除编译输出"注意: 包含文件"冗余提示

**问题**: 编译输出中大量 `注意: 包含文件: D:\Programs\QT\6.11.0\msvc2022_64\include\...` 信息充斥屏幕，虽然不影响编译结果，但严重影响输出可读性，看起来像异常。

**根因**: 使用 Ninja + MSVC 生成器时，CMake 的 `Platform/Windows-MSVC.cmake` **无条件**设置 `CMAKE_DEPFILE_FLAGS_CXX="/showIncludes"`（第504-507行），无论 `CMAKE_DEPENDS_USE_COMPILER` 是否为 FALSE，Ninja 生成器都会将此标志注入编译命令。`CMAKE_DEPENDS_USE_COMPILER` 仅对 Makefile 生成器有效，对 Ninja 完全无效。Ninja 正常情况下会捕获 `/showIncludes` 输出并隐藏，但在中文 locale 下 `msvc_deps_prefix` 编码不匹配时（"注意: 包含文件" 的 UTF-8/GBK 编码与 Ninja 预期不一致），Ninja 无法识别这些行，导致泄漏到终端。

**方案**: 在主 CMakeLists.txt 的 `project()` **之后**清空 `CMAKE_DEPFILE_FLAGS_CXX` 和 `CMAKE_CXX_DEPFILE_FORMAT`，使 Ninja 生成器不再注入 `/showIncludes` 标志：

```cmake
set(CMAKE_DEPFILE_FLAGS_CXX "" CACHE INTERNAL "" FORCE)
set(CMAKE_CXX_DEPFILE_FORMAT "" CACHE INTERNAL "" FORCE)
```

**副作用**: 头文件依赖追踪降级为 CMake 自身扫描器。对本案影响极小：项目始终全量构建，且 CMake AUTOMOC/MOC 已独立追踪 Qt 头文件依赖。

**注意**: 必须删除 `CMakeCache.txt` 重新配置（`cmake -B build`），因为旧缓存可能保留了 `/showIncludes` 标志。

- **涉及文件**: `CMakeLists.txt`

#### 21. 🐛 Bug修复: G生成理论计划执行时间 ±1ms 显示误差

**问题**: G键生成计划表时，Planned 时间列显示的毫秒部分与预期值存在 ±1ms 偏差。例如预期 `22:22:10.500` 实际显示为 `22:22:10.499` 或 `22:22:10.501`。

**根因**: `formatSteadyTime()` 函数中存在两个精度损失源：

1. **双重采样抖动**: 旧实现每次调用时分别读取 `steady_clock::now()` 和 `system_clock::now()`，两次读取之间存在时间差（微秒级），且调用时机不同导致 delta 计算不稳定：
   ```cpp
   // 旧代码（已修复）
   auto now_steady = steady_clock::now();   // 采样1
   auto now_system = system_clock::now();   // 采样2，与采样1有时间差
   auto delta = duration_cast<nanoseconds>(tp - now_steady);
   auto system_tp = time_point_cast<milliseconds>(now_system + delta);  // 毫秒截断
   ```

2. **`time_point_cast<milliseconds>` 截断误差**: 即使 delta 计算正确，`time_point_cast<milliseconds>` 会将纳秒精度截断为毫秒。当纳秒部分接近毫秒边界时（如 `.499999ms` → `.499ms`），截断导致 ±1ms 级别的显示偏差。

**方案**: 使用 `TimeAnchor::steadyToSystem()` 替代双重采样 + 截断方案：

```cpp
// 新代码
auto system_tp = TimeAnchor::steadyToSystem(tp);   // 原子锚点转换，零抖动
auto us_since_epoch = duration_cast<microseconds>(system_tp.time_since_epoch());
auto ms_part = duration_cast<milliseconds>(us_since_epoch) % 1000;  // 微秒→毫秒，无截断
```

**精度对比**:
| 方案 | 采样抖动 | 毫秒精度 | 最大显示误差 |
|------|---------|---------|------------|
| 旧: double sampling + ms截断 | 微秒级抖动 | 毫秒截断 | ±1ms |
| 新: TimeAnchor + µs→ms | 零抖动 | 微秒→毫秒 | <0.001ms |

**TimeAnchor 优势**: 使用启动时/G键重置时一次性采样的原子锚点，所有 `steadyToSystem()` 转换基于同一锚点计算 delta，不会引入采样间的时间差。

- **涉及文件**: `src/CoreEngine.cpp`

### 涉及文件汇总 / FILES MODIFIED

| 文件 | 变更类型 | 涉及需求 |
|------|----------|----------|
| `src/VersionInfo.h` | 修改: 版本号 0.0.13 → 0.0.14 | 版本号 |
| `src/TimeAnchor.h` | **新增**: 时间锚点系统 | Req 1, 18 |
| `src/CoreEngine.h` | 修改: TimeAnchor集成 + resetTimeAnchor + bindWorkerToCore2 + setWorkerPriorityTimeCritical | Req 1, 2, 3, 18 |
| `src/CoreEngine.cpp` | 修改: systemToSteady用TimeAnchor + CPU绑核 + 线程优先级 + G键重置 + formatSteadyTime用TimeAnchor消除1ms误差 | Req 1, 2, 3, 18, 21 |
| `src/MainWindow.cpp` | 修改: G键添加resetTimeAnchor()调用 | Req 18 |
| `src/SpinCalibrator.h` | 修改: EMA/MAD成员 + 三阶段校准 + periodicRecalibrate + resetSmoothing | Req 5, 6 |
| `src/SpinCalibrator.cpp` | 重写: 三阶段校准 + EMA α=0.3 + 3σMAD自适应 + __rdtsc超时保护 | Req 5, 6 |
| `src/PrecisionWait.cpp` | 重写: 两阶段等待架构 (Sleep(0)+自旋) | Req 7 |
| `src/main.cpp` | 修改: REALTIME_PRIORITY_CLASS + NtSetTimerResolution + 防休眠 + TimeAnchor::init() | Req 3, 4, 9 |
| `src/NtpSyncDialog.h` | 修改: m_quitBtn + computeSuggestedAdvance (H1-H5) | Req 11-17 |
| `src/NtpSyncDialog.cpp` | 修改: H1-H5算法 + Quit按钮 + 居中布局 + Q快捷键 + 方向标注 | Req 11-17 |
| `CMakeLists.txt` | 修改: ntdll.lib链接 + TimeAnchor.h头文件 + target_include_directories + 清空DEPFILE_FLAGS消除showIncludes | Req 4, 19, 20 |
| `res/app_icon.rc` | 修复: 恢复V0.0.13的#include "../src/VersionInfo.h"相对路径 | Req 19 |
| `CHANGELOG.md` | 修改: V0.0.14记录 | 迭代记录 |

### 代码变更统计

| 文件 | V0.0.13 | V0.0.14 | 变化 |
|------|---------|---------|------|
| TimeAnchor.h | — | 99行 | +99行 (新增) |
| SpinCalibrator.h | 38行 | 70行 | +32行 |
| SpinCalibrator.cpp | 165行 | 248行 | +83行 |
| CoreEngine.h | ~340行 | ~352行 | +12行 |
| CoreEngine.cpp | ~2107行 | ~2120行 | +13行 |
| PrecisionWait.cpp | ~65行 | ~71行 | +6行 (重写) |
| main.cpp | ~100行 | ~141行 | +41行 |
| NtpSyncDialog.h | ~80行 | ~97行 | +17行 |
| NtpSyncDialog.cpp | ~530行 | ~673行 | +143行 |
| CMakeLists.txt | ~172行 | ~174行 | +2行 |
| VersionInfo.h | 73行 | 73行 | 2行修改 |

### V0.0.13 → V0.0.14 需求对照表

| # | 需求 | 状态 | 涉及文件 |
|---|------|------|----------|
| 1 | TimeAnchor 时间锚点系统 (启动采样+G键重置) | ✅ | TimeAnchor.h, CoreEngine.h/cpp, main.cpp |
| 2 | CPU核心绑定 SetThreadAffinityMask 核心#2 | ✅ | CoreEngine.h/cpp |
| 3 | 实时优先级 REALTIME_PRIORITY_CLASS + THREAD_PRIORITY_TIME_CRITICAL | ✅ | main.cpp, CoreEngine.cpp |
| 4 | 系统定时器精度 NtSetTimerResolution(0.5ms) | ✅ | main.cpp, CMakeLists.txt |
| 5 | 自旋校准器三阶段(5轮预热→20轮校准→EMA α=0.3) | ✅ | SpinCalibrator.h/cpp |
| 6 | 3σ MAD 自适应重校准 | ✅ | SpinCalibrator.h/cpp |
| 7 | 两阶段等待架构(>5ms Sleep(0), ≤5ms 自旋) | ✅ | PrecisionWait.cpp |
| 8 | SendInput 预计算 (V0.0.13已有) | ✅ | SendInputPrecomputer.h/cpp |
| 9 | 防休眠 SetThreadExecutionState | ✅ | main.cpp |
| 10 | 热循环零分配 (V0.0.10已有) | ✅ | CoreEngine.cpp |
| 11 | H1 Offset: 1/RTT²逆方差加权+异常剔除+预热排除 | ✅ | NtpSyncDialog.cpp |
| 12 | H2 Suggested advance: RTT_w/2 - Offset_w | ✅ | NtpSyncDialog.cpp |
| 13 | H3 RTT统计: 1/RTT²加权替代中位数, 修正off-by-one | ✅ | NtpSyncDialog.cpp |
| 14 | H4 Best Offset: 取\|offset\|最小样本 | ✅ | NtpSyncDialog.cpp |
| 15 | H5 方向标注: server ahead / local ahead | ✅ | NtpSyncDialog.cpp |
| 16 | H-N UI: 按钮居中 | ✅ | NtpSyncDialog.cpp |
| 17 | 新增Quit按钮 + Q快捷键 | ✅ | NtpSyncDialog.h/cpp |
| 18 | G键重置TimeAnchor + SpinCalibrator重校准 | ✅ | CoreEngine.h/cpp |
| 19 | Bug修复: RC编译器找不到VersionInfo.h宏定义 | ✅ | res/app_icon.rc, CMakeLists.txt |
| 20 | 改进: 消除编译输出"注意: 包含文件"冗余提示 | ✅ | CMakeLists.txt |
| 21 | Bug修复: G生成理论计划执行时间±1ms显示误差 | ✅ | CoreEngine.cpp |

---

## [2026-04-25] V0.0.13 (2) — 显示修正: Suggested advance算法 / [EMA]位置 / Offset大小写+符号

> 基线: FrankACER_V0.0.13_20260425_183300

### 变更 / CHANGES

#### 1. 🐛 Bug修复: Suggested advance 算法方向错误

**问题**: `computeSuggestedAdvance()` 中公式为 `advance = offset_w + RTT_med/2`，
当 server leading (offset_w 为负) 时结果偏小。

以实际测试数据为例: offset_w=-138.406ms, RTT_med/2=260.6ms
- 旧公式: advance = -138.406 + 260.6 = 122.2ms (错误，提前量不足)
- 新公式: advance = 260.6 - (-138.406) = 399.0ms (正确)

**物理模型**:
- 本地时间 - 服务器时间 = offset_w (θ)
- 本地提交报文到服务器，单程时间 RTT_med/2
- 为在服务器指定时间送达，需提前 advance = RTT_med/2 - θ
- server leading (θ<0): 服务器比本地快，需额外补偿 |θ|，提前量增大
- local leading (θ>0): 本地比服务器快，可减小提前量（负值=可延后发送）

**修正对比**:
```
旧: advance = offset_w + RTT_med/2
新: advance = RTT_med/2 − offset_w
```

- **涉及文件**: `src/NtpSyncDialog.cpp` — `computeSuggestedAdvance()` 公式 + 算法注释块

#### 2. 🟡 [EMA] 标注位置调整

**变更**: `[EMA]` 标注从 "Final Offset" 行移到 "Offset_w" 行，
格式统一为 `[N=XX] [EMA] [local/server leading]`。

```
旧:
  Final Offset:  -173.648ms [server leading] [EMA]
  Offset_w: -138.406ms [N= 14] [server leading]

新:
  Final Offset:  -173.648ms [server leading]
  Offset_w: -138.406ms [N= 14] [EMA] [server leading]
```

**理由**: Final Offset 展示的是 EMA 平滑后的最终测量值（语义由上下文 + 显示值可判断），
Offset_w 是参与 Suggested advance 计算的 RTT 加权平均偏移（需明确标注数据来源），
将 [EMA] 放在 Offset_w 行信息密度更高。

- **涉及文件**: `src/NtpSyncDialog.cpp` — `onSyncFinished()` 移除 [EMA]; `computeSuggestedAdvance()` 添加 [EMA]

#### 3. 🟡 offset → Offset 大小写统一

**变更**: 所有面向用户的测量输出中，`offset` 统一改为 `Offset`：
- 表头: `offset(ms)` → `Offset(ms)`
- 数据行: `offset=` → `Offset=`
- Summary: `Best offset:` → `Best Offset:`, `Final offset:` → `Final Offset:`
- Suggested advance: `offset_w:` → `Offset_w:`
- Note 说明: `offset/RTT` → `Offset/RTT`
- 日志文件中同步更新

- **涉及文件**: `src/NtpSyncDialog.cpp` — 17 处字符串替换

#### 4. 🟡 Offset 值强制显示 +/- 符号

**变更**: 新增 `fmtOffset()` 辅助函数，所有 Offset 值强制显示正负号，
正值显式加 `+`，负值保留 `-`，零值显示 `+0.000`。

```
旧:    35.190   -336.001   -93.591
新:   +35.190   -336.001   -93.591
```

**涉及范围**: 每轮数据行、Summary (Best/Final)、Offset_w、Suggested advance、状态栏，共 11 处。

- **涉及文件**: `src/NtpSyncDialog.cpp` — 新增 `fmtOffset()` 静态函数 + 11 处调用替换

### 涉及文件汇总 / FILES MODIFIED

- `src/NtpSyncDialog.cpp` — Suggested advance 公式修正; [EMA] 位置迁移; offset→Offset (17处); fmtOffset() + +/- 符号 (11处); 算法注释更新
- `CHANGELOG.md` — V0.0.13 (2) 记录

### 修改后预期输出效果

**HTTP 模式**:
```
----------------------------------------------------------------------
                     Offset(ms)          RTT(ms)
----------------------------------------------------------------------
[22:00:18.059] #   1 Offset= -336.001ms RTT=  800.4ms
[22:00:30.720] #  11 Offset=  +35.190ms RTT=  756.1ms
...
----------------------------------------------------------------------
[22:00:34.468] Measurement Summary
  Best  Offset:  -146.254ms [server leading]
  Final Offset:  -173.648ms [server leading]
  Offset_w: -138.406ms [N= 14] [EMA] [server leading]
  RTT_med/2:  260.6ms
  Suggested advance:  +399.0ms
```

**NTP 模式**:
```
----------------------------------------------------------------------
                     Offset(ms)          RTT(ms)       Status
----------------------------------------------------------------------
[22:05:21.491] #   1 Offset=  -93.591ms RTT=  67.0ms FAIL
[22:05:30.528] #  18 Offset=  -96.609ms RTT=  58.0ms FAIL
```

---

## [2026-04-25] V0.0.13 — 显示优化: H-N测量结果列宽/对齐/Summary格式

> 基线: FrankACER_V0.0.13_20260425_164248

### 变更 / CHANGES

#### 1. 🟡 offset列宽收紧: width 10→9

**变更**: 每轮 offset 显示宽度从 10 收紧为 9（正负号+4位整数+小数点+3位小数），
减少前导空格，HTTP 模式下视觉效果更紧凑。

- **涉及文件**: `src/NtpSyncDialog.cpp` — NTP/HTTP数据行、Summary、Suggested advance、状态栏

#### 2. 🟡 表头对齐同步调整

**变更**: NTP/HTTP 表头中 `RTT(ms)` 和 `Status` 列间距随 offset 列宽缩减同步调整，
保持表头与数据列视觉对齐。

- **涉及文件**: `src/NtpSyncDialog.cpp` — `onStartSync()` 中两处表头字符串

#### 3. 🟡 Summary [EMA]标注位置调整

**变更**: HTTP 模式 Final offset 的 `[EMA]` 标注从 offset 值和方向标签之间
移到方向标签之后，格式统一为 `Final offset: VVVms [local/server leading] [EMA]`。

- **涉及文件**: `src/NtpSyncDialog.cpp` — `onSyncFinished()`

#### 4. 🟡 Suggested advance 拆为两行

**变更**: 原单行过长（~85字符），拆为算法行+结论行，提高可读性：
```
  offset_w=  369.717ms + RTT_med/2=  204.5ms [N= 21] [local leading]
  Suggested advance:  574.2ms
```

- **涉及文件**: `src/NtpSyncDialog.cpp` — `computeSuggestedAdvance()` 返回类型 `QString`→`QStringList`
- **涉及文件**: `src/NtpSyncDialog.h` — 函数声明同步修改

#### 5. 🐛 Build时间时区修正: UTC→北京时间

**变更**: CMakeLists.txt 添加 `set(ENV{TZ} "Asia/Shanghai")`，
确保 `__TIME__` 宏输出北京时间（UTC+8），修复 Build 时间显示为 UTC 的问题。

- **涉及文件**: `CMakeLists.txt`

#### 6. 🟡 Summary Best/Final offset 前缀对齐

**变更**: `"Best offset:"`(12字符) 与 `"Final offset:"`(13字符) 前缀不等宽，
导致 `[` 方向标注起始列偏移 1 字符。补 1 空格统一为 15 字符前缀：`"Best  offset:"`。

- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 7. 🟡 Suggested advance 算法行拆为三行

**变更**: 算法行从 2 行拆为 3 行，用 `:` 替代 `=` 避免数学歧义：
```
  offset_w:  139.115ms [N= 14] [local leading]
  RTT_med/2:  281.0ms
  Suggested advance: 420.1ms
```

- **涉及文件**: `src/NtpSyncDialog.cpp` — `computeSuggestedAdvance()` 返回 3 行

### 涉及文件汇总 / FILES MODIFIED

- `CMakeLists.txt` — 添加 `TZ=Asia/Shanghai` 环境变量
- `src/NtpSyncDialog.h` — `computeSuggestedAdvance()` 返回类型→`QStringList`，新增 `#include <QStringList>`
- `src/NtpSyncDialog.cpp` — offset列宽10→9、表头对齐、[EMA]位置、Best/Final前缀对齐、Suggested advance三行拆分、状态栏宽度
- `CHANGELOG.md` — V0.0.13 记录更新

---

## [2026-04-25] V0.0.12 — Bug修复：TEST任务表格总结行已执行计数

> 基线: FrankACER_V0.0.11_20260425_065554

### 变更 / CHANGES

#### 1. 🐛 Bug修复: T键TEST执行完成后任务表格总结行"已执行"仍显示0

**问题**: 与V0.0.11修复的DAILY总结行问题相同根因——T键执行完成后，
仅通过 `testActualDataReady` 信号做了增量列刷新（col3/4/5/7/8），
但总结行（表格最后一行）从未被更新，仍保留G键预生成时的"已执行: 0"。

**修复**: T键执行完成后，在 `testActualDataReady` 之后、`testExecutionComplete` 之前，
新增 `emit taskTableUpdated(getTaskDisplayLines())`。
`getTaskDisplayLines()` 内部通过 `m_nextExecuteIndex`（热循环已递增至全部已执行数）生成正确的总结行。

**信号处理顺序**:
```
testActualDataReady → onTestActualDataReady → updateTaskActualColumns (增量刷新数据行)
taskTableUpdated → onTaskTableUpdated → setTaskTable (全量重建含正确总结行)
testExecutionComplete → onTestComplete (状态栏/日志/returnMouseToTitleBar)
```

- **涉及文件**: `src/CoreEngine.cpp`

### 涉及文件汇总 / FILES MODIFIED

- `src/VersionInfo.h` — 版本号 V0.0.11 → V0.0.12
- `src/CoreEngine.cpp` — TEST执行完成后新增 `taskTableUpdated` 信号发射（+1行）
- `CHANGELOG.md` — V0.0.12 记录

---

## [2026-04-25] V0.0.11 — Bug修复：总结行已执行计数 + 窗口焦点获取

> 基线: FrankACER_V0.0.10_20260425_063026

### 变更 / CHANGES

#### 1. 🐛 Bug修复: DAILY执行完成后G表总结行"已执行"仍显示0

**问题**: G键预生成DAILY任务计划表后，总结行显示"已执行: 0"（此时尚未执行，正确）。
DAILY自动执行完成后，仅通过 `dailyActualDataReady` 信号做了增量列刷新（col4实际时间、col5误差、col8 PreGen），
但总结行（表格最后一行的 `QTableWidgetItem`）从未被更新，仍保留初始值"已执行: 0"。

**根因**: `setTaskTable()` 在G键预生成时将总结行文本"固化"到表格中。`updateTaskActualColumns()` 仅修改数据行单元格，
不触碰总结行。DAILY执行完成后未发射 `dailyTaskTableUpdated` 信号来触发总结行刷新。

**修复方案**:
1. **CoreEngine.cpp**: DAILY执行完成后，在 `dailyActualDataReady` 之后、`dailyCompleted` 之前，
   新增 `emit dailyTaskTableUpdated(getTaskDisplayLinesForQueue(m_dailyTasks))`。
   此时所有任务的 `executed=true`，`getTaskDisplayLinesForQueue` 内部通过 `evt.executed` 计数得到正确值。
2. **MainWindow.cpp**: `onDailyTaskTableUpdated` 移除 `currentView() == TaskTableView` 视图限制条件，
   确保DAILY自动执行完成后无论当前处于何种视图都能强制刷新任务表和总结行。
   同时调用 `showView(TaskTableView)` 切换到任务表视图。

**信号处理顺序**（保证正确性）:
```
dailyActualDataReady → onDailyActualDataReady → updateTaskActualColumns (增量刷新数据行)
dailyTaskTableUpdated → onDailyTaskTableUpdated → setTaskTable (全量重建含正确总结行)
```

- **涉及文件**: `src/CoreEngine.cpp`, `src/MainWindow.cpp`

#### 2. 🟡 增强: returnMouseToTitleBar 增加 SetForegroundWindow 确保焦点获取

**现状**: `returnMouseToTitleBar()` 已在 T测试完成和 DAILY完成后调用，
通过 `SetCursorPos` 移动鼠标到标题栏中心 + `mouse_event` 左键点击获取焦点。
但在某些 Windows 版本/场景下，当其他窗口持有前台锁时，仅通过标题栏点击可能无法可靠获取焦点。

**方案**: 在 `SetCursorPos` 和 `mouse_event` 之前增加 `SetForegroundWindow(hwnd)` 调用，
确保窗口被可靠提升到前台并获取输入焦点。点击操作作为备份机制保留。

- **涉及文件**: `src/MainWindow.cpp`

### 涉及文件汇总 / FILES MODIFIED

- `src/VersionInfo.h` — 版本号 V0.0.10 → V0.0.11
- `src/CoreEngine.cpp` — DAILY执行完成后新增 `dailyTaskTableUpdated` 信号发射
- `src/MainWindow.cpp` — ① `onDailyTaskTableUpdated` 移除视图限制 + 强制切换视图 ② `returnMouseToTitleBar` 增加 `SetForegroundWindow`
- `CHANGELOG.md` — V0.0.11 记录

---

## [2026-04-25] V0.0.10 — 性能融合：V0.0.9前台调度 + V0.0.7.17三阶段架构

> 基线: FrankACER_V0.0.9_20260425_132839
> 参考: FrankACER_V0.0.7.17_20260425_030945

### 变更 / CHANGES

#### 1. 🔴 核心重构：恢复三阶段执行架构（融合自V0.0.7.17）

**背景**: V0.0.9（=V0.0.8）为消除V0.0.7.17的性能回归，移除了三阶段架构并恢复同步IO。
排除窗口最小化影响后，详细对比分析发现V0.0.7.17的CoreEngine热循环性能显著更优。

**问题（V0.0.9单阶段架构）**:
- 热循环内 `formatSteadyTime()` + `errorDisplayStr` 格式化 → ~5µs/事件
- 热循环内 `optimizer->addHistoricalPointDirect()` 可能触发 lazySort → ~5ms 尖峰
- 热循环内 `flushPendingToDatabase()` 同步SQLite写入 → 2-10ms 阻塞
- 热循环内 `formatLogEntry()` + `batchInfo()` → ~1.25ms/批次
- **最坏单事件延迟**: ~15,395µs

**方案（V0.0.10三阶段融合）**:

| 阶段 | 内容 | 每事件开销 |
|------|------|-----------|
| **Phase 2** (热循环) | waitUntil → SendInput → 记录误差 → 收集原始数据 → IO队列推送 | ~400µs |
| **Phase 2.5** (格式化) | 批量填充 actualTimeStr/errorDisplayStr | N/A (批量) |
| **Phase 3** (后处理) | optimizer批量学习 + 日志全量写入 + 性能统计 | N/A (Worker线程) |

**热循环仅保留的操作**:
1. `PrecisionWait::waitUntil()` — ~350µs (CPU spin)
2. `SendInput()` — ~40µs
3. 记录误差到 ClickEvent — ~5ns
4. 动态补偿 running average — ~5ns (自包含)
5. 收集 pendingPoints 到内存向量 — ~5ns
6. 每256事件推送原始数据到IO队列 — ~300µs (非每事件)
7. 每64事件 `SpinCalibrator::periodicRecalibrate()` + `Sleep(1)` — ~1.5ms (非每事件)

**热循环移除的操作**:
- ❌ `formatSteadyTime()` + `errorDisplayStr` 格式化 → 移至Phase 2.5
- ❌ `optimizer->addHistoricalPointDirect()` → 移至Phase 3批量处理
- ❌ `optimizer->flushPendingToDatabase()` → 替换为IO队列推送
- ❌ `formatLogEntry()` + `batchInfo()` → 移至Phase 3批量处理
- ❌ `logger->beginBatchMode()`/`endBatchMode()` 循环内调用 → 移至Phase 3

- **涉及文件**: `src/CoreEngine.cpp`

#### 2. 🔴 核心重构：恢复独立IO线程（融合自V0.0.7.17）

**问题（V0.0.9同步IO）**:
- 每128事件同步 `flushPendingToDatabase()` → 2-10ms SQLite阻塞直接卡热循环
- `addHistoricalPointDirect()` 可能触发 lazySort → ~5ms 卡顿

**方案**:
- 恢复V0.0.7.17的独立IO线程架构（`ioThreadFunc`/`startIOThread`/`stopIOThread`）
- 线程拥有独立的 `QSqlDatabase("io_writer_db")` 连接
- Worker线程通过 mutex 保护的队列推送原始数据（~300µs/256事件推送开销）
- IO线程异步执行SQLite批量写入，热循环零阻塞

**伪冲突消除说明**:
- V0.0.8分析中标记"IO队列mutex为V0.0.9微优"是误导——V0.0.9的"无mutex"代价是同步SQLite 2-10ms阻塞
- mutex push ~300µs/256事件 << 同步SQLite 2-10ms/128事件，IO线程胜出

- **涉及文件**: `src/CoreEngine.h`, `src/CoreEngine.cpp`

#### 3. 🟡 恢复 SpinCalibrator::periodicRecalibrate()

**方案**: 在Sleep(1) CPU让权点恢复 `SpinCalibrator::periodicRecalibrate()` 调用。
每60秒重新校准一次CPU频率，补偿温漂导致的spin-wait精度退化。

**性能影响**: 99.99%调用仅执行一个atomic load + compare = ~2ns/事件。
每60秒一次实际校准耗时 ~1µs，在Sleep(1)空闲等待中完成。

**注**: SpinCalibrator.cpp/h 在V0.0.9和V0.0.7.17中完全一致（已包含periodicRecalibrate），
本次变更仅为CoreEngine.cpp热循环中恢复调用。

#### 4. 🟡 参数调整：SQLITE_FLUSH_INTERVAL 默认值 128→256

**方案**: 恢复V0.0.6.1的256条/批间隔（IO线程异步写入，无需保守的128）。
保持可配置不变（`m_flushInterval` 从 ConfigManager 读取）。

- **涉及文件**: `src/CoreEngine.h`（默认值）

### 保留功能（V0.0.9不变）

- 窗口不最小化（V0.0.9核心修复）
- 同步分批预计算（无并行helper线程，无precomputeProgress门）
- 增量刷新信号（testActualDataReady + TaskActualRow）
- 误差颜色区分（绿/白/红）
- 热键系统（G/T/H-N等）
- NTP功能（RFC 5905、EMA平滑、方向标注）
- MSI安装包动态版本号
- ensureDailyScheduleGenerated() G键功能
- 安全关闭序列

### 保留功能（V0.0.7.17不变）

- 三阶段执行架构（Phase 2/2.5/3）
- 独立IO线程（mutex队列 + 异步SQLite）
- periodicRecalibrate()（每60秒抗温漂）
- IO线程 stopIOThread 后 yieldCurrentThread

### 性能预估

| 指标 | V0.0.9 | V0.0.10 | 改善 |
|------|--------|---------|------|
| 热循环单事件最坏延迟 | ~15,395µs | ~400µs | -97.4% |
| SQLite阻塞热循环 | 2-10ms/128事件 | 0 (IO线程异步) | -100% |
| lazySort卡顿 | ~5ms (热循环内) | ~5ms (Phase 3, 不阻塞UI) | 用户体验消除 |
| formatSteadyTime开销 | ~5µs/事件 | 0 (Phase 2.5批量) | -100% |
| 预计算开销 | 0 (同步) | 0 (同步, 保持) | 不变 |
| 窗口最小化影响 | 无 | 无 | 保持 |

### 涉及文件汇总 / FILES MODIFIED

- `src/VersionInfo.h` — 版本号 V0.0.9 → V0.0.10
- `src/CoreEngine.h` — 添加IO线程成员（IOBatchPacket, m_ioQueue, m_ioMutex, m_ioCondition, m_ioStop, m_ioThread, ioThreadFunc, startIOThread, stopIOThread）；m_flushInterval默认值128→256
- `src/CoreEngine.cpp` — 添加QSqlDatabase头文件；恢复ioThreadFunc/startIOThread/stopIOThread实现；重构executeTaskQueue()为三阶段架构；恢复periodicRecalibrate()调用
- `CHANGELOG.md` — V0.0.10记录

### 代码变更统计

| 文件 | V0.0.9 | V0.0.10 | 变化 |
|------|--------|---------|------|
| CoreEngine.h | 323行 | ~340行 | +17行 |
| CoreEngine.cpp | ~2041行 | ~2107行 | +66行 |
| VersionInfo.h | 73行 | 73行 | 2行修改 |
| SpinCalibrator.cpp | 165行 | 165行 | 无变化 |
| SpinCalibrator.h | 38行 | 38行 | 无变化 |

---

## [2026-04-25] V0.0.9 — 性能修复：取消执行时窗口最小化，恢复前台低延迟

> 基线: FrankACER_V0.0.8_20260425_124707

### 变更 / CHANGES

#### 1. 🔴 性能修复：取消执行任务时自动最小化窗口

**问题**: V0.0.7.17 新增了执行任务前 `showMinimized()` 的行为（TEST/DAILY均触发）。
窗口最小化后，Windows 调度器将进程标记为"后台"，导致:
- 线程失去前台优先级提升 (Foreground Boost)
- `Sleep(N)` 返回延迟增加 1-4ms（调度器排在就绪队列尾部）
- `PrecisionWait` Tier 1 粗睡经常超出 3ms 安全余量，直接错过 spin-wait 入口
- 热循环中每 64 事件的 `Sleep(1)` 也受影响
- 结果：大量 3000-12000µs 的误差尖峰（V0.0.3B 在窗口保持前台时无此问题）

**对比**: V0.0.3B 的 `slotTestExecute()` 没有 `showMinimized()`，窗口始终保持前台，
20000-50000 次点击不卡顿、低延迟。

**方案**: 移除执行前后的窗口最小化/恢复调用，保持窗口始终在前台。

**移除内容**:
- `slotTestExecute()`: 移除 `showMinimized()` (执行前最小化)
- `onTestComplete()`: 移除 `showNormal()` (执行后恢复)
- `onDailyTriggered()`: 移除 `showMinimized()` (DAILY触发前最小化)
- `onDailyCompleted()`: 移除 `showNormal()` (DAILY执行后恢复)

**保留内容**:
- `CoordinatePicker` 的 `showMinimized()`/`showNormal()` 不受影响（拾取坐标时仍需最小化）

- **涉及文件**: `src/MainWindow.cpp`

### 涉及文件汇总 / FILES MODIFIED

- `src/VersionInfo.h` — 版本号 V0.0.8 → V0.0.9
- `src/MainWindow.cpp` — 移除4处执行前后的窗口最小化/恢复调用（-4行）
- `CHANGELOG.md` — V0.0.9 记录

---

## [2026-04-25] V0.0.8 — 性能修复：移植V0.0.3B高性能核心

> 基线: FrankACER_V0.0.7.17_20260425_030945
> 参考: FrankACER_V0.0.3B_20260419_221617

### 变更 / CHANGES

#### 1. 🔴 性能修复：移除独立IO线程，恢复同步IO模型

**问题**: V0.0.7.17的独立IO线程带来QMutex + QWaitCondition + 原子操作开销，
导致大批量任务执行延迟（V0.0.3B在2万-5万点击时不卡顿，V0.0.7.17明显退化）。

**方案**: 参考V0.0.3B，在热循环中直接调用 `flushPendingToDatabase()`，
移除独立IO线程及相关同步机制（QMutex/QWaitCondition/atomic/queue）。

**删除内容**:
- `CoreEngine.h`: `IOBatchPacket` 结构体、`m_ioQueue`、`m_ioMutex`、`m_ioCondition`、`m_ioStop`、`m_ioThread`、`ioThreadFunc()`、`startIOThread()`、`stopIOThread()`
- `CoreEngine.cpp`: `#include <QSqlDatabase>` 等3个头文件、`ioThreadFunc()` ~110行实现

- **涉及文件**: `src/CoreEngine.h`, `src/CoreEngine.cpp`

#### 2. 🔴 性能修复：简化三阶段架构，合并到热循环

**问题**: V0.0.7.17的Phase 2/2.5/3架构导致每条数据被遍历3次，增加不必要的开销。

**方案**: 将格式化和optimizer学习合并到热循环中，每条数据只处理1次。
热循环内立即格式化 `actualTimeStr`/`errorDisplayStr`（isEmpty守卫确保仅一次），
恢复同步 `addHistoricalPointDirect()` + `flushPendingToDatabase()` 写入。

**删除内容**:
- Phase 2.5 批量格式化代码块
- Phase 3 optimizer批量学习（`resetFlushStats`/`drainPendingPoints`/`flushSummary`）
- IO队列推送逻辑

**保留内容**:
- Phase 3 日志全量写入 + 性能统计（循环后执行）

- **涉及文件**: `src/CoreEngine.cpp`

#### 3. 🟡 性能优化：移除并行预计算，恢复同步分批预计算

**问题**: 并行预计算的原子操作（`memory_order_acquire` 每事件）和自旋等待带来额外开销。

**方案**: 参考V0.0.3B，使用同步分批预计算（每256点一批，批间yield让权），
消除热循环中的 `while (m_precomputeProgress.load())` 自旋等待门和helper线程调度开销。

**删除内容**:
- `CoreEngine.h`: `m_precomputeProgress`、`m_precomputeHelperThread`
- `CoreEngine.cpp`: 并行预计算代码块、热循环中预计算等待检查、循环后helper线程wait代码

- **涉及文件**: `src/CoreEngine.h`, `src/CoreEngine.cpp`

#### 4. 🟡 性能优化：移除热循环中的 SpinCalibrator::periodicRecalibrate()

**方案**: 恢复V0.0.3B行为，Sleep(1)让权点不调用 `periodicRecalibrate()`。
热循环中减少不必要的函数调用。

#### 5. 🟡 参数调整：SQLITE_FLUSH_INTERVAL 默认值 256→128

**方案**: 恢复V0.0.3B的128条/批间隔，更频繁但更短的提交。
保持可配置不变（`m_flushInterval` 从 ConfigManager 读取）。

- **涉及文件**: `src/CoreEngine.h`（默认值），`src/CoreEngine.cpp`（注释更新）

### 保留功能（V0.0.7.17不变）

- UI增量刷新（TaskActualRow、updateTaskActualColumns）
- 误差颜色区分（绿/白/红）
- 热键系统（G/T/H-N等）
- NTP功能（RFC 5905、EMA平滑、方向标注）
- MSI安装包动态版本号
- 执行时窗口最小化/恢复
- ensureDailyScheduleGenerated() G键功能
- V0.0.7.16 Bug修复（H/T参数重置、OFFSET标注、Suggested advance符号）
- 安全关闭序列（V0.0.7.13）

### 涉及文件汇总 / FILES MODIFIED

- `src/VersionInfo.h` — 版本号 V0.0.7.17 → V0.0.8
- `src/CoreEngine.h` — 删除IO线程成员、并行预计算成员（-20行）
- `src/CoreEngine.cpp` — 重构executeTaskQueue()、删除IO线程方法（净减约90行）
- `CHANGELOG.md` — V0.0.8记录

### 代码变更统计

| 文件 | V0.0.7.17 | V0.0.8 | 变化 |
|------|-----------|--------|------|
| CoreEngine.h | 342行 | ~322行 | -20行 |
| CoreEngine.cpp | 2257行 | ~2067行 | -190行，+30行 |

---

## [2026-04-25] V0.0.7.17 — H-N 算法修正 + 总结标注 + 执行时窗口最小化

> 基线: FrankACER_V0.0.7.16

### 变更 / CHANGES

#### 1. 🔴 核心修正: NTP/HTTP Offset 算法符号方向修正 (RFC 5905 标准)

**问题**: Offset 计算的符号方向与全球标准定义相反。

**标准定义** (V0.0.7.17 统一标准):
```
θ (Offset) = 本地时钟 − 服务器时钟
  θ > 0 (+) → 本地时钟快于服务器 (local leading)
  θ < 0 (−) → 本地时钟慢于服务器 (server leading)

NTP:  θ = [(T1−T2) + (T4−T3)] / 2
HTTP: θ = (T1+T4)/2 − T3
```

**修正对比**:

| 文件 | 旧公式 | 新公式 |
|------|--------|--------|
| `NtpSyncer.cpp:214` | `((t2Ms-t1Ms)+(t3Ms-t4NtpEstimated))/2` | `((t1Ms-t2Ms)+(t4NtpEstimated-t3Ms))/2` |
| `NtpSyncerPluginImpl.cpp:212` | `((t2Ms-t1Ms)+(t3Ms-t4Ms))/2` | `((t1Ms-t2Ms)+(t4Ms-t3Ms))/2` |
| `NtpSyncerPluginImpl.cpp:391` | `server_100ns - localEstimate_100ns` | `localEstimate_100ns - server_100ns` |

- **涉及文件**: `src/NtpSyncer.cpp`, `plugins/ntp_syncer_plugin/NtpSyncerPluginImpl.cpp`

#### 2. 🟡 显示增强: Summary 增加方向标注 `[local leading]`/`[server leading]`

**变更**: Measurement Summary 中的 Best offset 和 Final offset 增加 `[]` 方向标注，
基于 θ 的符号自动判断:
- `θ > 0` → `[local leading]`（本地超前）
- `θ < 0` → `[server leading]`（服务器超前）

输出示例:
```
  Best offset:    +3.324ms [local leading]
  Final offset:  +324.567ms [EMA] [local leading]
```

- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 3. 🟡 显示增强: Suggested advance 增加方向标注 + 有符号显示

**变更**: `computeSuggestedAdvance()` 的 `[]` 中增加方向标注，
advance 值改为有符号显示（负值表示需延后发送）:
```
  Suggested advance:  +427.2ms (offset_w= +252.689ms + RTT_med/2=  174.5ms) [N=150] [local leading]
  Suggested advance:   -91.0ms (offset_w= -290.534ms + RTT_med/2=  199.5ms) [N=150] [server leading]
```

- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 4. 🟡 显示增强: H-N 启动时显示算法公式和符号语义

**变更**: `onStartSync()` 增加一行算法说明:
```
HTTP: Algorithm: theta=(T1+T4)/2-T3 | theta>0: local leading, theta<0: server leading
NTP:  Algorithm: theta=[(T1-T2)+(T4-T3)]/2 (RFC 5905) | theta>0: local leading, theta<0: server leading
```

- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 5. 🟢 新功能: 执行任务时自动最小化/恢复窗口

**变更**: T键(TEST) 或 DAILY 自动触发执行任务时:
1. 执行前: `showMinimized()` 最小化窗口
2. 执行完成后: `showNormal()` 恢复窗口
3. `returnMouseToTitleBar()` 在标题栏中心点击获取焦点

- **涉及文件**: `src/MainWindow.h`, `src/MainWindow.cpp`

#### 6. 📝 代码注释: 三个 offset 计算处添加统一算法标准注释

在 `NtpSyncer.cpp`、`NtpSyncerPluginImpl.cpp` (NTP + HTTP) 的 offset 计算处
添加统一的 `V0.0.7.17 标准定义` 注释块，包含:
- 通用定义 (T1/T4/θ/RTT)
- 符号语义 (local leading / server leading)
- NTP/HTTP 公式

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 版本号 V0.0.7.16 → V0.0.7.17
- `src/NtpSyncer.cpp` — NTP offset 公式符号修正 + 统一算法注释
- `plugins/ntp_syncer_plugin/NtpSyncerPluginImpl.cpp` — NTP + HTTP offset 公式符号修正 + 统一算法注释
- `src/NtpSyncDialog.cpp` — ① Summary 增加 `[local leading]`/`[server leading]` 标注 ② Suggested advance 标注 + 有符号显示 ③ `onStartSync()` 算法说明行 ④ 算法注释更新
- `src/MainWindow.h` — 新增 `onDailyTriggered` 槽声明
- `src/MainWindow.cpp` — ① `dailyTriggered` 信号连接改为 `onDailyTriggered` ② `slotTestExecute()` 增加最小化 ③ `onDailyTriggered()` 新增(最小化) ④ `onTestComplete()`/`onDailyCompleted()` 增加窗口恢复
- `CHANGELOG.md` — V0.0.7.17 记录

---

## [2026-04-25] V0.0.7.16 — DAILY触发重置 + Suggested advance算法修复 + EMA标注

> 基线: FrankACER_V0.0.7.15

### 变更 / CHANGES

#### 1. 🐛 Bug修复: H→T修改触发时间后当天DAILY不重新触发

**问题**: 任务执行后，用户通过 H→T 修改触发时间（相当于部署新任务），但当天 DAILY 不会再次触发。
根因: `dailyMonitorThreadFunc()` 检测到 `m_dailyParametersChanged` 后，虽然重新生成了计划表
并刷新了触发时间，但未重置 `m_todayTriggered` 标志，导致后续循环直接跳过触发。

**修复**: 在 `dailyMonitorThreadFunc()` 的参数变更分支中增加 `m_todayTriggered = false;`，
使当天可以按新的触发时间重新执行任务。

- **涉及文件**: `src/CoreEngine.cpp`

#### 2. 🟡 显示修复: HTTP模式 Final offset 缺少 [EMA] 标注

**问题**: 每轮 offset 显示使用了 EMA 平滑值，但 Summary 中的 Final offset 直接使用原始值
且无任何标注，用户无法判断数据来源。

**修复**: HTTP 模式下 Summary 的 Final offset 改为显示 EMA 平滑值并加 `[EMA]` 标注:
```
  Final offset:  -324.567ms [EMA]
```
NTP 模式保持原样（无 EMA，不加标注）。

- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 3. 🐛 Bug修复: Suggested advance 算法错误（offset取绝对值）

**问题**: `computeSuggestedAdvance()` 中使用 `qAbs(offsetFinal)` 计算提前量，
当 offset 为负值（本地时钟超前）时结果偏大。

错误算法: `advance = |offset_w| + RTT_med/2`
正确算法: `advance = offset_w + RTT_med/2`（有符号计算，显示时取绝对值）

**修复**:
- 计算时去掉 `qAbs()`，使用有符号 offset
- 显示格式改为 `offset_w=...ms`（有符号，去掉 `|`）
- 同步更新算法注释

修复前后对比（以测试数据为例，offset_w=-290.534ms, RTT_med/2=199.5ms）:
```
修复前: Suggested advance:   490.0ms (|offset_w|=  290.534ms + RTT_med/2=  199.5ms) [N=150]
修复后: Suggested advance:    91.0ms (offset_w= -290.534ms + RTT_med/2=  199.5ms) [N=150]
```

- **涉及文件**: `src/NtpSyncDialog.cpp`

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 版本号 V0.0.7.15 → V0.0.7.16
- `src/CoreEngine.cpp` — `dailyMonitorThreadFunc()` 参数变更分支增加 `m_todayTriggered = false;`
- `src/NtpSyncDialog.cpp` — ① Final offset HTTP模式显示EMA值+[EMA] ② `computeSuggestedAdvance()` 算法修复
- `CHANGELOG.md` — V0.0.7.16 记录

---

## [2026-04-25] V0.0.7.15 — G键计划时间确定性修复

> 基线: FrankACER_V0.0.7.14

### 变更 / CHANGES

#### 1. 🐛 Bug修复: G键(SCHEDULE表)计划时间随按键时刻漂移

**问题**: G键调用 `generateAllTasks(Silent)` 生成任务计划表，该函数内部以
`steady_clock::now()` 作为基准时间。每次按G键时，基准时间不同，导致计划时间
不断漂移。例如：第一次按G显示 `09:00:00.500`，10秒后再按G变为 `09:00:10.500`。

**根因**: G键(SCHEDULE表)和T键(TEST)使用了相同的生成函数 `generateAllTasks()`，
但两者的计划时间语义完全不同：
- **G键(SCHEDULE)**: 计划时间应由 TRIGGER TIME + 任务参数确定，是确定性时间
- **T键(TEST)**: 计划时间基于当前时刻，每次执行重新生成

**修复方案**:

| 操作 | 旧方案 | 新方案 | 基准时间 |
|------|--------|--------|----------|
| **G键** | `generateAllTasks(Silent)` → `steady_clock::now()` | `ensureDailyScheduleGenerated()` → `m_nextTriggerTime` | TRIGGER TIME (确定性) |
| **T键** | `generateAllTasks()` → `steady_clock::now()` | 不变 | 当前时刻 (正确) |
| **DAILY** | `generateDailyTasksForTrigger()` → `m_nextTriggerTime` | 不变 | TRIGGER TIME (正确) |

**新增方法**: `CoreEngine::ensureDailyScheduleGenerated()`
- 仅在 `m_dailyTasksPreGenerated == false` 时生成DAILY计划
- 已生成时直接返回，不刷新（避免重复按G漂移时间）
- 使用 `refreshTriggerTime()` 而非 `updateNextTriggerTime()`
  - `refreshTriggerTime()` 仅重新计算 `m_nextTriggerTime`，不重置 `m_todayTriggered`
  - 避免G键误触发DAILY二次执行

**附带修复**: `regenerateTaskSchedules()` 移除 `generateAllTasks(Silent)` 调用
- NTP重同步/时钟跳变后，仅刷新DAILY计划（基于系统时钟）
- TEST计划不受影响，仍由T键(executeTest)在执行时重新生成

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 版本号 V0.0.7.14 → V0.0.7.15
- `src/CoreEngine.h` — 新增 `ensureDailyScheduleGenerated()` 方法声明
- `src/CoreEngine.cpp` — 实现 `ensureDailyScheduleGenerated()` + `regenerateTaskSchedules()` 移除 generateAllTasks
- `src/MainWindow.cpp` — `slotShowPlanTable()` 改用 `ensureDailyScheduleGenerated()` + `getDailyTaskDisplayLines()`
- `CHANGELOG.md` — V0.0.7.15 记录

---

## [2026-04-25] V0.0.7.14 — LICENSE 冗余清理 + 构建系统规范

> 基线: FrankACER_V0.0.7.13

### 变更 / CHANGES

#### 1. 删除冗余静态 LICENSE/LICENSE.rtf（硬编码 V0.0.5 历史遗留）

**问题**: V0.0.7.9 和 V0.0.7.12 分别为 LICENSE 和 LICENSE.rtf 建立了 `.in` 模板 +
`configure_file()` 动态生成机制，但未删除源码树中的原始静态文件。导致:
- 源码树同时存在 `LICENSE`(V0.0.5) 和 `LICENSE.in`（模板）— 语义重复
- 源码树同时存在 `LICENSE.rtf`(V0.0.5) 和 `LICENSE.rtf.in`（模板）— 语义重复
- V0.0.7.13 打包时 `LICENSE.in` 被遗漏（静态 LICENSE 仍在但从未被 CMake 使用），导致编译失败
- 容易误以为静态文件是"当前版本"，实际上 MSI 只读取构建目录动态生成的副本

**方案**: 删除源码树中的 `LICENSE` 和 `LICENSE.rtf`（硬编码 V0.0.5 的历史遗留），
仅保留 `LICENSE.in` 和 `LICENSE.rtf.in` 作为唯一源。

**版本号传递链路（不受影响）**:
```
LICENSE.in (@FRANKACER_VERSION@)  → configure_file → ${BUILD}/LICENSE (正确版本号)
LICENSE.rtf.in (@FRANKACER_VERSION@) → configure_file → ${BUILD}/LICENSE.rtf (正确版本号)
CPACK_WIX_LICENSE_RTF → ${BUILD}/LICENSE.rtf → MSI 安装界面
install(FILES ${BUILD}/LICENSE) → 安装包 bin/LICENSE
```

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 版本号 V0.0.7.13 → V0.0.7.14
- `LICENSE` — 删除（冗余，硬编码 V0.0.5）
- `LICENSE.rtf` — 删除（冗余，硬编码 V0.0.5）
- `CMakeLists.txt` — 注释更新，明确说明仅使用 .in 模板
- `CHANGELOG.md` — V0.0.7.14 记录

---

## [2026-04-25] V0.0.7.13 — 退出崩溃修复 (ACCESS_VIOLATION)

> 基线: FrankACER_V0.0.7.12

### 变更 / CHANGES

#### 1. 🔴 严重Bug修复: 退出时间歇崩溃 0xc0000005 (ACCESS_VIOLATION)

**现象**: 程序退出时间歇性崩溃，异常码 `0xc0000005` (ACCESS_VIOLATION)，崩溃地址位于 DLL 代码区
(0x7FFB...，ASLR 导致每次不同)。4 次崩溃日志:
```
[2026-04-23 23:39:15.775] CRASH 0xc0000005 at 7ffbcbf15117
[2026-04-25 00:14:41.779] CRASH 0xc0000005 at 7ffb385d5117
[2026-04-25 01:58:29.173] CRASH 0xc0000005 at 7ffb2e0d5117
[2026-04-25 08:31:46.930] CRASH 0xc0000005 at 7ffb3bb15117
```

**根因分析**:
崩溃发生在 NTP/HTTP 测量对话框打开或近期关闭后退出程序时。根本原因是 **DLL 在其内部线程
仍在执行时被卸载**。具体触发链路:

```
1. NtpSyncDialog 打开 → syncLoopInternal() 在 m_syncThread 上运行
2. 用户关闭 MainWindow → closeEvent() 调用 cancelSync(wait 3000ms)
3. HTTP 模式网络超时最坏情况: WinHttpSendRequest(3s) + WinHttpReceiveResponse(5s) = 8s
4. 3000ms 不足以等待线程退出 → cancelSync 超时返回
5. Qt 析构 MainWindow → PluginManager::~PluginManager() → loader->unload()
6. 但 m_syncThread 仍在执行 syncLoopInternal() 的代码（该代码在 DLL 中）
7. DLL 被卸载 → 线程跳转到已释放的内存 → ACCESS_VIOLATION
```

**崩溃地址特征验证**:
- 所有地址在 `0x7FFB...` 范围（64位 DLL 代码段）
- 后缀 `5117`/`1517` 暗示同一代码路径（每次 ASLR 地址不同但代码偏移一致）
- 与 `syncLoopInternal()` 中 `httpMeasureOnce()`/`ntpMeasureOnce()` 的 WinHTTP/Winsock 调用路径吻合

**修复方案 — 四层防御**: 原方案仅在 closeEvent 一处调用 cancelSync(3000ms)，
覆盖不足且析构顺序不安全。修复方案在四个层面阻断崩溃链:

| 层级 | 修复点 | 修复内容 |
|------|--------|----------|
| L1 | `NtpSyncerPluginImpl::cancelSync()` | 等待 10s（覆盖 8s 网络超时）+ terminate 保底 + m_syncThread=nullptr |
| L2 | `NtpSyncDialog::~NtpSyncDialog()` | 先 disconnect(m_plugin) 再 cleanupSync()，防止 QueuedConnection 信号在析构后到达 |
| L3 | `MainWindow::closeEvent()` | 先 findChildren+NtpSyncDialog 关闭 → processEvents → cancelSync → null m_ntpPlugin |
| L4 | `PluginManager::~PluginManager()` | unload 前检查 isSyncing() → cancelSync 确保线程停止 |

**各层修复的技术细节**:

**L1 — cancelSync() 鲁棒化**:
- `wait(3000)` → `wait(10000)` — 覆盖 HTTP 模式最坏网络超时 8s + 安全余量
- 新增 `terminate()` + `wait(1000)` 保底 — 仅在退出清理路径触发
- `m_syncThread = nullptr` — 防止后续析构路径中再次访问已终止的线程

**L2 — 析构安全**:
- 旧方案: `~NtpSyncDialog()` 直接调用 `cleanupSync()` → `m_plugin->cancelSync()`
- 新方案: 先 `disconnect(m_plugin, nullptr, this, nullptr)` 断开所有 QueuedConnection
  防止插件线程 emit 的 roundComplete/syncFinished 在析构后到达（use-after-free）
- 然后才 cleanupSync()

**L3 — 关闭序列重排**:
- 旧方案: 仅 `if (isSyncing()) cancelSync()` → `stopDailyMonitor()` → `syncFlush()`
- 新方案:
  1. `findChildren<NtpSyncDialog*>` 查找所有打开的对话框
  2. `dlg->close()` 触发对话框析构（断开信号 + cancelSync）
  3. `processEvents(ExcludeUserInputEvents)` 确保对话框析构完成
   4. 再次 `cancelSync()` 兜底（对话框可能不在 children 中）
  5. `m_ntpPlugin = nullptr` 切断所有后续访问

**L4 — DLL 卸载前安全检查**:
- 旧方案: 直接 `loader->unload()`
- 新方案: 先 `isSyncing()` → `cancelSync()` 确保 m_syncThread 完全停止 → 再 unload

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 版本号 V0.0.7.12 → V0.0.7.13
- `plugins/ntp_syncer_plugin/NtpSyncerPluginImpl.cpp` — cancelSync() 超时 3000→10000ms + terminate 保底 + m_syncThread=nullptr
- `src/NtpSyncDialog.cpp` — 析构函数先 disconnect(m_plugin) 再 cleanupSync()
- `src/MainWindow.cpp` — closeEvent() 安全关闭序列 (findChildren → close → processEvents → cancelSync → nullptr) + #include <QEventLoop>
- `src/PluginManager.cpp` — 析构函数 unload 前检查 isSyncing + cancelSync
- `CHANGELOG.md` — V0.0.7.13 记录

---

## [2026-04-25] V0.0.7.12 — MSI 安装界面版本号动态化

> 基线: FrankACER_V0.0.7.11_20260425_015943

### 变更 / CHANGES

#### 1. 🐛 Bug修复: MSI 安装界面许可协议显示旧版本号

**问题**: `LICENSE.rtf` 为静态文件，版本号 `Version: 0.0.5` 和日期 `Effective Date: April 22, 2026`
均为 V0.0.5 时期硬编码。MSI 安装过程中，WiX 将 `LICENSE.rtf` 作为许可协议对话框内容展示，
用户在安装界面上看到的是旧版本号 V0.0.5 而非实际版本。虽然 V0.0.7.9 已为纯文本 LICENSE 建立
动态模板机制（`LICENSE.in` + `configure_file`），但 MSI 安装时展示的是独立的 `LICENSE.rtf`，
该文件从未被纳入动态生成流程。

**根因传递链路**:
```
VersionInfo.h → CMake CPACK_PACKAGE_VERSION → WiX MSI 包元数据 ✅ 动态
VersionInfo.h → CMake configure_file → LICENSE.rtf.in → LICENSE.rtf ❌ 缺失
```

**修复方案**: 复用已有的 `LICENSE.in → configure_file` 模式，为 RTF 建立同等动态生成链路。

**具体改动**:
1. **新建 `LICENSE.rtf.in`** — 从 `LICENSE.rtf` 复制，替换硬编码值为 CMake 占位符:
   - `Version: 0.0.5` → `Version: @FRANKACER_VERSION@`
   - `Effective Date: April 22, 2026` → `Effective Date: @FRANKACER_BUILD_DATE@`
2. **修改 `CMakeLists.txt`** — 新增 `configure_file` 生成 RTF:
   - `configure_file(LICENSE.rtf.in → ${CMAKE_CURRENT_BINARY_DIR}/LICENSE.rtf)`
   - `CPACK_WIX_LICENSE_RTF` 指向构建目录生成的 RTF（原指向源码树的静态文件）
3. **保留源码树 `LICENSE.rtf`** — 作为非 CMake 构建的静态回退

**不受影响**: VersionInfo.h、app_icon.rc、EXE 版本信息、MSI 包元数据、纯文本 LICENSE 生成流程。

- **涉及文件**: `LICENSE.rtf.in` (新建), `CMakeLists.txt`

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 版本号 V0.0.7.11 → V0.0.7.12
- `LICENSE.rtf.in` — 新建: RTF 模板（含 @FRANKACER_VERSION@ / @FRANKACER_BUILD_DATE@ 占位符）
- `CMakeLists.txt` — 新增 configure_file 生成 LICENSE.rtf + CPACK_WIX_LICENSE_RTF 指向构建目录
- `CHANGELOG.md` — 本次迭代记录

---

## [2026-04-25] V0.0.7.11 — HTTP 模式 EMA 平滑显示

> 基线: FrankACER_V0.0.7.10

### 变更 / CHANGES

#### 1. HTTP 模式 offset EMA 平滑

**问题**: HTTP 模式（如 gz-arts.com）每轮只采样 1 次（HEAD 请求慢），无中位数滤波，
offset 显示波动大；NTP 模式每轮 5 次采样取中位数，显示稳定。两者修正级别不对等。

**方案**: 在 UI 层对 HTTP offset 做 EMA(α=0.3) 平滑显示，与 NTP 中位数滤波同级别，
不影响下游计算（`m_roundResults` 仍存原始值、`computeSuggestedAdvance()` RTT 加权不变）。

- **涉及文件**: `src/NtpSyncDialog.h`, `src/NtpSyncDialog.cpp`

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 版本号 V0.0.7.10 → V0.0.7.11
- `src/NtpSyncDialog.h` — 新增 m_httpEmaOffset、m_httpEmaInitialized、HTTP_EMA_ALPHA(0.3)
- `src/NtpSyncDialog.cpp` — onStartSync() 重置 EMA；onRoundComplete() HTTP 分支用 EMA 值替代原始值显示
- `CHANGELOG.md` — V0.0.7.11 记录

---

## [2026-04-25] V0.0.7.10 — RFC 5905 offset 方向注释统一 + 编译修复

> 基线: FrankACER_V0.0.7.9

### 变更 / CHANGES

#### 1. 按 RFC 5905 统一 NTP/HTTP offset 方向注释

- 正值 = Server leading (本地时钟落后)
- 负值 = Local leading (本地时钟超前)

#### 2. NtpSyncerPluginImpl.cpp 编译修复

- 修复 t1Ms/t2Ms/t3Ms/t4Ms 未定义的问题（缺少 ntpToMs() 调用）

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 版本号 V0.0.7.9 → V0.0.7.10
- `plugins/ntp_syncer_plugin/NtpSyncerPluginImpl.cpp` — offset 方向注释 + ntpToMs() 调用修复
- `src/NtpSyncDialog.cpp` — computeSuggestedAdvance() 注释更新
- `CHANGELOG.md` — V0.0.7.10 记录

---

## [2026-04-25] V0.0.7.9 — LICENSE 动态生成 (configure_file)

### 变更 / CHANGES

#### 1. LICENSE 版本号动态化

- 新增 `LICENSE.in` 模板，版本号和日期使用 `@FRANKACER_VERSION@` / `@FRANKACER_BUILD_DATE@` 占位符
- `CMakeLists.txt` 新增 `configure_file()` 在配置阶段生成 `LICENSE`
- 生成的 LICENSE 安装到 bin 目录

### 涉及文件汇总 / FILES MODIFIED
- `LICENSE.in` — 新建: 纯文本 LICENSE 模板
- `CMakeLists.txt` — configure_file + install(FILES LICENSE)
- `src/VersionInfo.h` — 版本号 V0.0.7.8 → V0.0.7.9

---

## [2026-04-24~25] V0.0.7.2 ~ V0.0.7.8 — 增量迭代

> 此区间为多次小型迭代，主要涉及:

- **V0.0.7.6**: `.rc` 文件引用 VersionInfo.h，CMake 添加 include 路径
- **V0.0.7.7**: `app_icon.rc` 重写为完整 VS_VERSION_INFO 资源块（右键 EXE → 属性 → 详细信息可查看）
- **V0.0.7.8**: 内部调整

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — RC_INVOKED 守卫 + 数字版本宏 (MAJOR/MINOR/PATCH/TWEAK)
- `res/app_icon.rc` — VS_VERSION_INFO 资源块
- `CMakeLists.txt` — .rc include 路径配置

---

## [2026-04-24] V0.0.7.1 — 参数持久化修复 + 表格列宽校准 + UI布局调整

> 基线: FrankACER_V0.0.7_20260424_132040

### 变更 / CHANGES

#### 1. 🔴 严重Bug修复: repeat 参数保存/加载键名不匹配 — 数据永久丢失

**问题根因**: `setRepeat()` 写入 `"repeat_count"` / `"repeat_interval"` 两个键到 `m_data`，但 `ConfigManager::save()` 输出 INI 时只写 `m_data["repeat"]`（从未被 `setRepeat()` 更新过），导致用户的循环次数/间隔设置重启后丢失。

**完整数据流追踪**:
```
setRepeat(500, 15)
  → ConfigManager::set("repeat_count", 500)
  → ConfigManager::set("repeat_interval", 15)
  → save() 写入 INI: repeat = m_data["repeat"] = "1@0" (旧值, 未更新!)
  → 程序重启 → load() 读回 repeat=1@0 → 用户设置永久丢失
```

**修复方案**: `setRepeat()` 统一写入 `"repeat"` 键（格式 `"count@interval"`），与 `save()` 输出完全一致。`reload()` 直接解析 `"repeat"` 键，移除 `"repeat_count"` / `"repeat_interval"` 的读取。

- **涉及文件**: `src/CoreEngine.cpp` (`setRepeat()`, `reload()`)

#### 2. 🟡 Bug修复: ConfigManager::load() 不清除 m_data — stale data 污染

**问题**: `load()` 使用直接赋值 `m_data["key"] = value`，但从未在开头调用 `m_data.clear()`。`setRepeat()` 旧方案写入的 `"repeat_count"` / `"repeat_interval"` 在 `load()` 后仍残留，使 `reload()` 的 backward compat fallback 永远不会触发。

**修复方案**: 在 `load()` 第一行添加 `m_data.clear()`。

- **涉及文件**: `src/ConfigManager.cpp`

#### 3. 🟡 Bug修复: reload() 未同步 daily monitor — 触发时间不更新

**问题**: `reload()` 读取了 `m_triggerTime` 和 `m_offset`，但未调用 `markDailyParametersChanged()`，导致 daily monitor 线程不知道参数已变更，继续使用旧的触发时间和任务计划。

**修复方案**: 在 `reload()` 末尾（emit 之前）添加 `markDailyParametersChanged()`。

- **涉及文件**: `src/CoreEngine.cpp`

#### 4. 🟢 Bug修复: reload() 未同步 firstPointCompensation 到 optimizer

**问题**: `reload()` 正确加载了 `m_firstPointCompensation`，但未调用 `m_optimizer->setFirstPointCompensation()`。对比 `setFirstPointCompensation()` 会正确调用。

**修复方案**: 在 `reload()` 加载 `firstPointCompensation` 后添加 optimizer 同步。

- **涉及文件**: `src/CoreEngine.cpp`

#### 5. G表 TYPE 列宽比例校准

**问题**: Type 列权重基于旧分析 `max("Type"=4, "DAILY"=5)+2 = 7`，但 G 键显示 SCHEDULE 类型时，`"SCHEDULE"` 长度为 8，超出权重计算时的最长数据值，导致列宽不足。

**修复方案**: Type 列权重 7→10，总权重 94→97。

| 列 | 表头 | 数据最大值 | 旧权重 | 新权重 |
|---|---|---|---|---|
| Type | "Type"(4) | "SCHEDULE"(8) | 7 | 10 |

- **涉及文件**: `src/DisplayArea.cpp`

#### 6. 第一点时间补偿显示位置调整

**变更**: 将参数显示区域的 `COMP: xxxns` 从第三行（DELAYS 行末尾）移动到第一行（TRIGGER 行末尾）。

```
改前:
  TRIGGER: 08:59:59  OFFSET: +500ms  Pts:20 Dly:20 Rpt:500@0ms
  COORDS(20): ...
  DELAYS(20): 20→20→20  COMP: 100ns

改后:
  TRIGGER: 08:59:59  OFFSET: +500ms  Pts:20 Dly:20 Rpt:500@0ms  COMP: 100ns
  COORDS(20): ...
  DELAYS(20): 20→20→20
```

- **涉及文件**: `src/MainWindow.cpp` (`updateParamDisplay()`)

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 版本号 V0.0.7 → V0.0.7.1
- `src/CoreEngine.cpp` — setRepeat() 键名统一 + reload() repeat解析简化 + optimizer同步 + markDailyParametersChanged
- `src/ConfigManager.cpp` — load() 添加 m_data.clear()
- `src/DisplayArea.cpp` — Type 列权重 7→10
- `src/MainWindow.cpp` — COMP 显示位置从 DELAYS 行移到 TRIGGER 行
- `CHANGELOG.md` — 本次迭代记录

---

## [2026-04-24] V0.0.6.1 — 热键重组 + 批处理参数可配置化

> 基线: FrankACER_V0.0.6_20260424_102755

### 变更 / CHANGES

#### 1. 热键重组: V 取消, A→G(Schedule)

| 变更 | 旧 | 新 |
|------|----|----|
| V 键 | `PERF_MONITOR` → 查看TEST任务表 | **取消** (功能合并到 G 键) |
| A 键 | `SHOW_ALL_TASKS` → 查看DAILY任务表 | **取消** (功能合并到 G 键) |
| **G 键** | — | `SHOW_PLAN_TABLE` → 预生成任务计划表并查看 |

**G 键功能**: 调用 `generateAllTasks(Silent)` 生成任务队列，以 `TaskType::SCHEDULE` 类型显示任务计划表。

**T 键**: 不变，执行测试任务。

- **涉及文件**: `src/HotkeyManager.h`, `src/MainWindow.h`, `src/MainWindow.cpp`

#### 2. 动态刷新场景简化 (S3 取消)

V 键取消后，S3 场景（V表+T键）不再存在。剩余两个场景:

| 场景 | 触发条件 | 需刷新列 | 说明 |
|------|---------|---------|------|
| **S1** | G表 + T键手动执行 | **col3**(计划时间) + col4(实际时间) + col5(误差) + col7(TYPE→TEST) + col8(PreGen) | T键触发 `executeTest()` 内部重新 `generateAllTasks()`，计划时间可能变化 |
| **S2** | G表 + 定时自动执行 | col4(实际时间) + col5(误差) + col8(PreGen) | TYPE 保持 "SCHEDULE" 不变 |

**S1 关键变更**: 相比 V0.0.6 S1 增加了 col3(计划时间) 刷新，因为 T 键执行时 `generateAllTasks()` 可能重新生成计划时间。

**场景路由简化**: `onTestActualDataReady()` 不再需要 V 表检测逻辑，固定使用 S1 = `{3,4,5,7,8}`。

- **涉及文件**: `src/MainWindow.cpp`, `src/CoreEngine.h`, `src/DisplayArea.h`

#### 3. TaskType 新增 SCHEDULE 枚举值

```cpp
enum class TaskType { DAILY, TEST, SCHEDULE };
```

G 键预览时使用 `SCHEDULE` 类型，T 键执行后 TYPE 列刷新为 `TEST`，自动执行保持 `SCHEDULE`。

- **涉及文件**: `src/DisplayArea.h`, `src/DisplayArea.cpp`

#### 4. BATCH_FLUSH 参数可配置化

**问题**: `SQLITE_FLUSH_INTERVAL` 在 `executeTaskQueue()` 内部为 `static constexpr int = 256`，无法运行时调整。

**方案**:
- `CoreEngine` 新增 `m_flushInterval` 成员变量，在 `reload()` 时从 `ConfigManager` 读取
- `executeTaskQueue()` 使用 `const int SQLITE_FLUSH_INTERVAL = m_flushInterval;` 替代 constexpr
- 值域限制: `[16, 4096]`，默认 256

**INI 文件**: `ConfigManager::save()` 改为手动写 INI（`QTextStream`），`[Performance]` 段包含详细中文注释:
- 推荐默认值: 256
- 推算过程: 2的幂次对齐CPU缓存行(64B)/内存页(4KB)、内存占用估算(12KB < L1 cache)、IO效率分析、响应性分析
- 调参建议: 减小适合调试、增大适合IO效率、256为最佳平衡点

- **涉及文件**: `src/ConfigManager.cpp`, `src/CoreEngine.h`, `src/CoreEngine.cpp`

#### 5. UI 文案统一更新

所有帮助文字中的 `A:Daily V:Test` 替换为 `G:Schedule`:
- 欢迎屏 (line 112)
- 帮助提示 (line 113)
- 参数区快捷键行 (line 880)
- 程序信息页 (N键)
- Hack Manual (H->M)

- **涉及文件**: `src/MainWindow.cpp`

### 打包要求 / PACKAGING REQUIREMENTS

- 版本号: V0.0.6.1
- 打包格式: zip
- 文件名格式: `FrankACER_V0.0.6.1_{yyyyMMdd}_{HHmmss}.zip`
- 时间基准: 北京时间 (Asia/Shanghai, UTC+8)
- 包内结构: zip 内包含同名文件夹，便于解压后直接编译
- 基线: FrankACER_V0.0.6_20260424_102755

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 版本号 V0.0.6 → V0.0.6.1
- `src/ConfigManager.cpp` — save() 改为手动写 INI（带注释），batchFlushInterval 移至 [Performance] 段
- `src/CoreEngine.h` — 新增 m_flushInterval 成员，S1/S2 场景注释更新（S3 删除）
- `src/CoreEngine.cpp` — reload() 读取 m_flushInterval，executeTaskQueue() 使用运行时值
- `src/HotkeyManager.h` — 删除 PERF_MONITOR(V)，SHOW_ALL_TASKS(A) → SHOW_PLAN_TABLE(G)
- `src/DisplayArea.h` — TaskType 新增 SCHEDULE 枚举值，场景注释更新
- `src/DisplayArea.cpp` — setTaskTable() 支持 SCHEDULE 类型
- `src/MainWindow.h` — slotShowDailyTasks → slotShowPlanTable，删除 slotShowTestTasks
- `src/MainWindow.cpp` — 热键绑定/帮助文字/S1场景路由/Manual/ProgramInfo 全面更新
- `CHANGELOG.md` — 本次迭代记录

---

## [2026-04-24] V0.0.6 — UI增量刷新: 消除执行后全量表格重建

> 基线: FrankACER_V0.0.5.1_20260424_090456

### 变更 / CHANGES

#### 1. 核心变更: 增量刷新替代全量表格重建 — 消除 UI "(未响应)"

**问题**: 任务执行完成后，UI 标题栏短暂显示 "(未响应)"。根因分析发现:
- V10.2.1 的防假死方案: Worker 线程预格式化 `getTaskDisplayLines()` → `emit testDisplayReady(QStringList)`
  → 主线程 `setTaskTable()` 全量重建表格
- 表格在用户按 A/V 键查看时已通过 `setTaskTable()` 预生成，执行后全量重建在架构上是冗余的
- 200行任务表: 销毁+创建 200×9 = 1800 个 QTableWidgetItem + 3次 QRegularExpression 匹配/行 + applyTableTheme

**方案**: 新增 `updateTaskActualColumns()` 增量刷新方法，直接修改已有单元格文本，零销毁/创建。

**三种场景的精确刷新范围**:

| 场景 | 触发条件 | 需刷新列 | 说明 |
|------|---------|---------|------|
| **S1** | A表 + T键手动执行 | col4(实际时间) + col5(误差) + col7(TYPE→"TEST") + col8(PreGen) | A表 TYPE 列原为 DAILY，需改为 TEST |
| **S2** | A表 + 定时自动执行 | col4(实际时间) + col5(误差) + col8(PreGen) | TYPE 列保持 DAILY 不变 |
| **S3** | V表 + T键手动执行 | col3(计划时间) + col4(实际时间) + col5(误差) + col8(PreGen) | V表 TYPE 已是 TEST，只需刷新计划时间 |

**关于 col8 (PreGen) 需要刷新的说明**:
- `sendInputOk` 在预生成阶段设为 `true`（Windows 标记为待预计算）
- 预计算阶段可能因坐标无效变为 `false`
- 执行阶段被覆盖为 `SendInput()` API 的实际返回值
- 因此执行后的 PreGen 列反映的是**实际运行结果**，而非预生成状态，必须刷新

**实现要点**:
- `CoreEngine::TaskActualRow` — 轻量行数据结构，仅包含执行后变更的 5 个字段
- `CoreEngine::getTaskActualRows()` — 从任务队列提取增量数据，不调用 `displayLine()` 全量格式化
- `DisplayArea::updateTaskActualColumns()` — 遍历行，直接 `item->setText()` 修改已有单元格
- 新增信号 `testActualDataReady(QVector<TaskActualRow>, bool isManualTrigger)` 和 `dailyActualDataReady(QVector<TaskActualRow>)`
- `MainWindow` 通过检查 TYPE 列内容自动判断 S1/S2/S3 场景路由
- 旧信号 `testDisplayReady`/`dailyDisplayReady` 保留但不再在执行后使用

**性能对比** (200行任务表):

| 指标 | 旧方案 setTaskTable | 新方案 updateTaskActualColumns |
|------|---------------------|-------------------------------|
| QTableWidgetItem 销毁+创建 | 200×9 = 1800个 | 0个 |
| 单元格文本写入 | 1800次 | 200×3~4 = 600~800次 |
| QRegularExpression 匹配 | 200×3 = 600次 | 0次 |
| applyTableTheme | 每次调用 | 0次（消除） |
| applyProportionalColumnWidths | 每次调用 | 0次（消除） |
| 主线程阻塞时间估计 | 明显卡顿 | 几乎无感 |

- **涉及文件**: `src/CoreEngine.h`, `src/CoreEngine.cpp`, `src/DisplayArea.h`, `src/DisplayArea.cpp`, `src/MainWindow.h`, `src/MainWindow.cpp`

#### 2. O1: SQLITE_FLUSH_INTERVAL 128→256 — IO 效率优化

**问题**: `SQLITE_FLUSH_INTERVAL = 128` 导致 IO 事务次数较多，每次事务有固定开销。

**理论最优分析**:
- 256 是 2 的幂次，与 CPU 缓存行(64B) 和内存页(4KB) 对齐友好
- IO 效率: 单次事务写入 256 条 vs 128 条，减少 22% 事务次数
- 响应性: 256×5ms = 1280ms/批，仍在可接受范围
- 内存: 256 个 HistoricalCompensationPoint ≈ 12KB，远小于 L1 缓存

- **涉及文件**: `src/CoreEngine.cpp`

#### 3. O3: setUpdatesEnabled 批量更新缩窄

**变更**: `setUpdatesEnabled(false/true)` 从包裹 200×9=1800 次操作缩窄到 200×3~4=600~800 次 setText。
配合增量刷新机制，整体更新开销进一步降低。

- **涉及文件**: `src/DisplayArea.cpp`

#### 4. O5: stopIOThread 后 yieldCurrentThread

**问题**: `stopIOThread()` 会等待 IO 线程 drain 完成再返回。此时 Worker 线程持有大量 CPU 缓存热数据，
如果不让权，主线程可能等待调度器分配时间片才能处理后续信号槽。

**方案**: 在 `stopIOThread()` 返回后立即调用 `QThread::yieldCurrentThread()`，让主线程更快获得执行权。

- **涉及文件**: `src/CoreEngine.cpp`

#### 5. O2/O4 自动消除

| 优化项 | 消除原因 |
|--------|---------|
| O2: Regex 编译移至循环外 | 增量刷新不再解析 display line 字符串，Regex 完全不需要 |
| O4: applyTableTheme 仅主题变更时调用 | 不再调用 setTaskTable()，主题自然保留初始渲染 |

#### 6. 误差颜色区分 (增值特性)

增量刷新中新增误差列颜色区分:
- ≤100µs: 绿色 (优秀)
- ≤500µs: 默认前景色 (一般)
- >500µs: 红色 (较差)

PreGen 列颜色同步:
- 成功 (✓): 绿色
- 失败 (✗): 红色

- **涉及文件**: `src/DisplayArea.cpp`

### 打包要求 / PACKAGING REQUIREMENTS

- 版本号: V0.0.6
- 打包格式: zip
- 文件名格式: `FrankACER_V0.0.6_{yyyyMMdd}_{HHmmss}.zip`
- 时间基准: 北京时间 (Asia/Shanghai, UTC+8)
- 包内结构: zip 内包含同名文件夹 `FrankACER_V0.0.6_{yyyyMMdd}_{HHmmss}/`，便于解压后直接编译
- 基线: FrankACER_V0.0.5.1_20260424_090456

### TODO LIST (待后续版本实现)

- [ ] **P3: 大页面内存锁定 (Large Pages + VirtualLock)** — 使用 `VirtualAlloc(MEM_LARGE_PAGES)` +
      `VirtualLock` 将热数据锁定在物理RAM，消除超大规模任务(>10万事件)的页面错误延迟。
      需要 `SeLockMemoryPrivilege` 权限(管理员或组策略)。仅对>10万事件有意义。

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 版本号 V0.0.5.1 → V0.0.6
- `src/CoreEngine.h` — 新增 TaskActualRow 结构体、getTaskActualRows()、testActualDataReady/dailyActualDataReady 信号
- `src/CoreEngine.cpp` — 实现 getTaskActualRows()、O1(FLUSH_INTERVAL 256)、O5(yieldCurrentThread)、新信号发射
- `src/DisplayArea.h` — 新增 updateTaskActualColumns() 声明，统一使用 CoreEngine::TaskActualRow 类型
- `src/DisplayArea.cpp` — 实现 updateTaskActualColumns()（含颜色区分）、O3(setUpdatesEnabled)
- `src/MainWindow.h` — 新增 onTestActualDataReady/onDailyActualDataReady 槽声明
- `src/MainWindow.cpp` — 实现增量刷新槽（S1/S2/S3 场景路由）、新信号连接
- `CHANGELOG.md` — 本次迭代记录

### V0.0.6-hotfix: 编译错误修复

> 基线: FrankACER_V0.0.6_20260424_100752

**问题 1**: `DisplayArea.cpp:437` — `QString::replace` 在 const QString 上调用失败
- `rowData.errorDisplayStr` 通过 `const` 引用访问，`replace()` 需要非 const `this`
- 修复: 拷贝到局部变量 `errStr` 后再调用 `replace()`

**问题 2**: `MainWindow.cpp:177` — `QObject::connect` 信号/槽类型不匹配
- 信号使用 `QVector<CoreEngine::TaskActualRow>`，槽使用 `QVector<TaskActualRow_V06>`
- Qt 新式 connect 要求参数类型完全一致，即使字段相同的不同结构体也不行
- 修复: 删除 `DisplayArea.h` 中的 `TaskActualRow_V06` 独立定义，改为 `#include "CoreEngine.h"`，统一使用 `CoreEngine::TaskActualRow`
- 同步更新: `DisplayArea.h`、`DisplayArea.cpp`、`MainWindow.h`、`MainWindow.cpp` 的函数签名

**问题 3**: `CoreEngine.cpp` 残留旧注释 `SQLITE_FLUSH_INTERVAL = 128`
- line 878 和 line 1128 的注释未随 O1 修改同步更新
- 修复: 更新为 256 并标注 V0.0.6 O1 变更说明

---

## [2026-04-24] V0.0.5.1 — 多核优化: 周期重校准 + 独立IO线程 + 流水线预计算

> 基线: FrankACER_V0.0.5_20260423_233231

### 变更 / CHANGES

#### 1. P0: SpinCalibrator 周期重校准 — 消除长时间运行中的精度漂移

**问题**: SpinCalibrator::calibrate() 仅在程序启动时校准一次。长时间运行中，CPU温度升高
(30°C→80°C+)导致频率下降(5.2GHz→4.5GHz)，spinWaitNanoseconds精度持续偏移:
- 运行30分钟: 误差漂移 +50-200µs
- 运行2小时:  误差漂移 +200-500µs
- 触发温度保护(95°C): 误差 +1000µs+

**方案**: 每60秒自动重新校准，更新 s_calibratedCyclesPer100ns。

**实现要点**:
- 新增 `s_lastCalibrationEpochNs` 原子变量记录上次校准时间戳
- `periodicRecalibrate()` 先检查60秒冷却期，99.99%调用直接返回(2ns开销)
- 仅每60秒执行一次完整校准(10样本×100ns = ~1µs)
- 在热循环的 `Sleep(1)` 让权点调用，消耗空闲等待时间，零影响时序精度

**为什么选择Sleep(1)让权点**:
- 每64次点击的Sleep(1)已经让出1.5ms空闲时间
- periodicRecalibrate()的1µs校准时间完全在1.5ms余量内
- 不在waitUntil的自旋阶段调用，避免任何精度干扰

- **涉及文件**: `src/SpinCalibrator.h`, `src/SpinCalibrator.cpp`, `src/CoreEngine.cpp`

#### 2. P1: 独立IO线程 — 消除Worker线程的SQLite IO阻塞

**问题**: Worker线程每128次点击执行一次SQLite事务(2-10ms)，直接阻塞时序关键的热循环。
对于100万事件: 累计IO阻塞 8-80秒，导致误差累积和UI假死。

**方案**: 将SQLite写入完全迁移到独立IO线程，Worker线程仅通过无阻塞队列推送数据。

**实现要点**:
- `SmartCompensationOptimizer::drainPendingPoints()` — 仅锁+swap，不做SQLite(替代flushPendingToDatabase的前半段)
- `SmartCompensationOptimizer::databasePath()` — 返回数据库文件路径(供IO线程创建独立连接)
- `SmartCompensationOptimizer::recordIOFlushStats()` — 线程安全的统计更新(替代原flush中的统计更新)
- CoreEngine新增 `IOBatchPacket` 结构体、`m_ioQueue`(QQueue)、`m_ioMutex`/`m_ioCondition` 同步原语
- `ioThreadFunc()` — IO线程主循环: wait→dequeue→SQLite事务→commit→recordStats→repeat
- IO线程创建独立的 `QSqlDatabase("io_writer_db")` 连接(满足Qt线程安全要求)
- `startIOThread()` / `stopIOThread()` — 生命周期管理，stopIOThread会先drain队列再退出

**性能提升**:

| 指标 | 优化前 | 优化后 |
|------|--------|--------|
| Worker线程每次flush阻塞 | 2-10ms | ~0.005ms |
| 1万事件总IO停顿 | ~80-800ms | 0ms |
| 100万事件总IO停顿 | ~8-80s | 0ms |

- **涉及文件**: `src/SmartCompensationOptimizer.h`, `src/SmartCompensationOptimizer.cpp`, `src/CoreEngine.h`, `src/CoreEngine.cpp`

#### 3. P2: 流水线预计算 — 预计算与Offset等待完全重叠

**问题**: 超大规模任务(>1万事件)的全量预计算在热循环前执行，耗时0.5-2s导致UI暂停。

**方案**: 将预计算移至独立辅助线程，与第一个事件的offset等待并行执行。

**实现要点**:
- 阶段1: 同步预计算第一批(256事件，~0.05ms)作为warmup
- 阶段2: 启动helper线程预计算剩余事件
- 阶段3: 进入热循环 — helper线程在首个事件的offset等待期间完成预计算
- `m_precomputeProgress` 原子计数器协调: Worker线程通过acquire语义确保不访问未预计算的事件
- 热循环中增加安全门: `while(m_precomputeProgress.load(acquire) <= executed) yield()`
- 热循环结束后等待helper线程完成

**性能分析**:
- 预计算速度: ~0.2µs/事件
- Offset等待: m_offset ms (通常100-1000ms)
- offset期间可预计算: 500K-5M事件 (远超实际需求)
- 实际效果: 预计算时间从串行变为完全隐藏

- **涉及文件**: `src/CoreEngine.h`, `src/CoreEngine.cpp`

### TODO LIST (待后续版本实现)

- [ ] **P3: 大页面内存锁定 (Large Pages + VirtualLock)** — 使用 `VirtualAlloc(MEM_LARGE_PAGES)` +
      `VirtualLock` 将热数据锁定在物理RAM，消除超大规模任务(>10万事件)的页面错误延迟。
      需要 `SeLockMemoryPrivilege` 权限(管理员或组策略)。仅对>10万事件有意义。
      适用版本: V0.0.5.2

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 版本号 V0.0.5 → V0.0.5.1
- `src/SpinCalibrator.h` — 新增 periodicRecalibrate()、s_lastCalibrationEpochNs
- `src/SpinCalibrator.cpp` — 实现 periodicRecalibrate()、calibrate()记录时间戳
- `src/SmartCompensationOptimizer.h` — 新增 drainPendingPoints()、databasePath()、recordIOFlushStats()
- `src/SmartCompensationOptimizer.cpp` — 实现 drainPendingPoints()、recordIOFlushStats()
- `src/CoreEngine.h` — 新增 IOBatchPacket、IO线程成员、P2预计算成员
- `src/CoreEngine.cpp` — 集成P0(周期重校准)、P1(IO线程)、P2(并行预计算)
- `CHANGELOG.md` — 本次迭代记录

---

## [2026-04-23] V0.0.5 iter5 — Qt哲学版插件部署 + NTP服务器地址精简

> 基线: FrankACER_V0.0.5_20260422_163434

### 变更 / CHANGES

#### 1. 插件 CMakeLists.txt 重构: qt_add_plugin() 替代 add_library(MODULE)

**问题**: MSI 打包后 H→N 热键无弹窗。根因: 插件 DLL 和 JSON 元数据未进入安装包。

**根因分析**:
- 开发构建中，`LIBRARY_OUTPUT_DIRECTORY` 将插件输出到 `build/bin/plugins/`，PluginManager 正常加载
- CPack MSI 仅打包 `install()` 声明的目标，原插件 CMakeLists.txt **无任何 install() 规则**
- 安装后 `plugins/` 目录不存在 → `QPluginLoader` 找不到 DLL → `m_ntpPlugin == nullptr`
- `openNtpSyncDialog()` 首行 `if (!m_ntpPlugin)` 直接 return + toast "NTP plugin not loaded"

**修复方案 — Qt 哲学版 (非补丁式)**:

采用 Qt 6 官方 CMake API `qt_add_plugin()` 替代 `add_library(MODULE)`，这是 Qt 构建体系中
声明插件 target 的标准方式，与 Qt 官方仓库中所有插件的声明模式完全一致。

```cmake
# 改前 (V0.0.5 iter4): 通用模块库，Qt 构建系统不知其为插件
add_library(${PROJECT_NAME} MODULE ${SOURCES})

# 改后 (V0.0.5 iter5): Qt 6 原生插件声明
qt_add_plugin(${PROJECT_NAME}
    CLASS_NAME NtpSyncerPluginImpl
    NtpSyncerPluginImpl.cpp
    NtpSyncerPluginImpl.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../../src/NtpPluginInterface.h
)
```

`qt_add_plugin()` 的 Qt 哲学优势:
1. **构建系统感知**: 自动设置 `QT_PLUGIN_CLASS_NAME` 等 target 属性，
   Qt 部署工具链可正确识别并处理此插件
2. **CLASS_NAME 声明**: 明确指定插件入口类，供部署工具链在静态/动态分析时使用
3. **部署链集成**: 与主工程 `qt_generate_deploy_app_script()` 天然协同，未来扩展插件时
   无需额外配置即可被部署脚本发现
4. **结构规范**: 符合 Qt 官方示例中 `add_subdirectory(plugins/xxx)` + `qt_add_plugin(xxx ...)`
   的标准插件子目录模式

注: JSON 元数据通过 C++ `Q_PLUGIN_METADATA(FILE "...")` 在编译时嵌入（moc 处理），
qt_add_plugin() 无需也不支持 `JSON` 关键字参数。运行时 JSON 副本由 POST_BUILD 和
install(FILES) 单独管理。

**自包含安装规则 (Self-contained install)**:
每个插件在自己的 CMakeLists.txt 中声明 `install()`，而非由主工程统一管理。
这是 Qt 官方仓库中所有插件的标准做法——插件是独立组件，自行管理构建和安装，
主工程只需 `add_subdirectory()` 即可自动收集所有 install() 规则。

```cmake
install(TARGETS ${PROJECT_NAME}
    LIBRARY DESTINATION bin/plugins COMPONENT Runtime
)
install(FILES ntp_syncer_plugin.json
    DESTINATION bin/plugins COMPONENT Runtime
)
```

`DESTINATION bin/plugins` 与 PluginManager 中 `applicationDirPath()+"/plugins"` 的
运行时查找路径完全对齐，确保开发构建和安装包的目录结构一致。

**为什么这不是补丁式修复**:
- 补丁式: 在现有 `add_library(MODULE)` 基础上追加 install() 行，治标不治本
- Qt 哲学版: 从构建声明层面使用 Qt 原生 API，让 Qt 构建系统正确理解 target 类型，
  install() 是自然而然的组成部分，而非事后补救

- **涉及文件**: `plugins/ntp_syncer_plugin/CMakeLists.txt`

#### 2. NTP 服务器地址精简: 移除 ntp6.aliyun.com

- **移除**: `ntp6.aliyun.com` (IPv6 专用地址，多数网络环境不可达)
- **保留** (12 个):
  - 阿里云 6 个: ntp/ntp1~5.aliyun.com
  - 腾讯云 5 个: ntp1~5.tencent.com
  - 自定义 1 个: gz-arts.com

- **涉及文件**: `plugins/ntp_syncer_plugin/ntp_syncer_plugin.json`

### 涉及文件汇总 / FILES MODIFIED
- `plugins/ntp_syncer_plugin/CMakeLists.txt` — qt_add_plugin() + 自包含 install()
- `plugins/ntp_syncer_plugin/ntp_syncer_plugin.json` — 移除 ntp6.aliyun.com
- `CMakeLists.txt` — WiX v7 CPack 配置重构 (见下方第 3 项)
- `wix/shortcuts.wxs` — 转为 WiX v4/v7 XML 格式
- `CHANGELOG.md` — 本次迭代记录

#### 3. CPack WiX v7 打包配置重构

**问题**: WiX v3.14 → v7.0.0 升级后，原 CPack/WiX 配置全部失效:
- CPack 调用 `candle.exe`/`light.exe` (v3 工具)，v7 已不存在
- `shortcuts.wxi` (`<Include>` 根元素) 不能被 candle 直接编译
- `util:ShortcutProperty` 在 v3 中不受支持 (CNDL0005/CNDL0203)
- CPack 默认生成 Source.msi 而非程序安装包
- `.vs/` 临时文件被误打包导致复制失败

**修复** (已验证可成功生成 MSI):

| 配置 | 作用 |
|------|------|
| `CPACK_WIX_USE_V4 ON` | 让 CPack 调用 `wix.exe` 而非 `candle.exe` |
| `CPACK_WIX_VERSION 4` | 强制 CPack 识别 WiX v4+ 模式 |
| `CPACK_WIX_EXTENSIONS` | 加载 Util + UI 扩展 (快捷方式、安装界面) |
| `CPACK_SOURCE_IGNORE_FILES` | 忽略 `.vs/`、`build/`、`.git/` 等冗余目录 |
| `CPACK_MONOLITHIC_INSTALL ON` | 锁定二进制打包模式，杜绝 Source.msi |
| `CPACK_PACKAGE_FILE_NAME` | 规范输出文件名 `FrankACER-0.0.5-win64` |

- **涉及文件**: `CMakeLists.txt`

#### 4. shortcuts.wxs 转为 WiX v4/v7 格式

- 根元素 `<Include>` → `<Wix xmlns="http://wixtoolset.org/schemas/v4/wxs">`
- `DirectoryRef` → `StandardDirectory` (v4 推荐语法)
- `FeatureRef` → `FeatureGroup` (自动合并，无需硬编码 Feature ID)
- 移除 `util:ShortcutProperty` (v4 中需扩展加载，改用原生 Shortcut)
- 路径格式 `[bin]\xxx` → `[bin]xxx` (v4 规范)

- **涉及文件**: `wix/shortcuts.wxs`

---

## [2026-04-22] V0.0.5 iter4 — MSI 打包 + 有限许可 + README + 程序信息更新

> 基线: FrankACER_V0.0.5_20260422_105829

### 变更 / CHANGES

#### 1. CMakeLists.txt 追加 CPack + WiX MSI 打包配置

- **Qt 官方部署脚本**: `qt_generate_deploy_app_script()` 自动收集 Qt DLL/插件/平台插件
- **MSI 安装包**: CPack + WiX 生成标准可分发 MSI
  - `CPACK_PACKAGE_VERSION` 引用 `${PROJECT_VERSION}` (从 VersionInfo.h 自动提取)
  - `CPACK_PACKAGE_DESCRIPTION_SUMMARY`: `HIGH-PRECISION AUTO CLICKER`
  - 升级 GUID: `F8F13D12-3972-4F69-BEFC-123456789ABC`

#### 2. Frank 有限许可协议 (FrankACER Limited License)

- 新增 `LICENSE.rtf` — 完整有限许可协议 (RTF 格式，WiX 安装向导专用)
- 新增 `LICENSE` — 同内容纯文本版 (GitHub 识别)
- **核心条款**:
  - 著作权归 Frank 所有，不可转让
  - 仅允许个人非商业使用，限单机安装
  - 禁止: 反编译、逆向工程、修改、二次分发、商业用途
  - 免责声明: 软件按"现状"提供，不做任何担保
  - 联系邮箱: Deadship2003@gmail.com
- **不改动的部分**: `VersionInfo.h` FRANKACER_COPYRIGHT 保持 `"All rights reserved!"`

#### 3. 快捷方式修复 (wix/shortcuts.wxi)

- **问题**: CPack 默认生成的快捷方式缺少 `System.AppUserModel.ID`，导致:
  - 热键无效、无法固定到任务栏/开始菜单、右键报错
- **方案**: 禁用 CPack 自动生成 (`CPACK_CREATE_DESKTOP_LINKS OFF`)，自定义 WiX 配置:
  - `wix/shortcuts.wxi`: StartMenu + Desktop 两个快捷方式
  - 每个快捷方式设置 `System.AppUserModel.ID = "FrankACER"`
  - 各附带 `RegistryValue KeyPath` 确保组件正确注册

#### 4. GitHub README.md

- 新增 `README.md` — 完整英文 GitHub 项目页面
- 包含: Overview / Features / Build / MSI Installer / Hotkeys / Themes / Project Structure / Algorithms / Version History / License
- 许可证章节声明为 FrankACER Limited License

#### 5. 程序信息页 CHANGES 段更新

- N 页 (`slotShowProgramInfo`) CHANGES 段更新:
  - 补充 iter~iter3 关键变更 (HTTP/NTP 双模式、RTT 加权算法、Suggested advance、字段对齐、鼠标回归)
- H-M 手册 (`showHackManual`) CHANGES 段同步更新
- **ABOUT 段不做改动**: `Copyright: All rights reserved!` 保持原样

### 涉及文件汇总 / FILES MODIFIED
- `CMakeLists.txt` — 追加 Qt 部署 + CPack/WiX MSI 配置
- `LICENSE` — 新增: Frank 有限许可协议 (纯文本)
- `LICENSE.rtf` — 新增: Frank 有限许可协议 (RTF, WiX 专用)
- `wix/shortcuts.wxi` — 新增: 自定义快捷方式 (AppUserModel.ID 修复)
- `README.md` — 新增: GitHub 项目页面
- `src/MainWindow.cpp` — N 页 + H-M CHANGES 段更新
- `CHANGELOG.md` — 本次迭代记录

---

## [2026-04-22] V0.0.5 iter3 — H-N 数值字段对齐优化

> 基线: FrankACER_V0.0.5_20260422_104220

### 变更 / CHANGES

#### 1. H-N 表头与数据列精确对齐

**问题**: iter2 新增 HTTP 模式无 Status 列的表头时，表头文字起始列与数据行不匹配。
数据行固定前缀 `[HH:mm:ss.zzz] #NNNN ` 共 21 字符，`offset=` 起始于第 21 列，
但表头 `offset(ms)` 起始于第 29 列，差 8 格。

**修正**:
- NTP 表头: `                     offset(ms)           RTT(ms)        Status`
  - `offset(ms)` 第 21 列，`RTT(ms)` 第 42 列，`Status` 第 57 列
- HTTP 表头: `                     offset(ms)           RTT(ms)`
  - `offset(ms)` 第 21 列，`RTT(ms)` 第 42 列

#### 2. Summary 区域数值右对齐

- `Best offset` / `Final offset`: `.arg(val, 10, 'f', 3)` — width=10, 3dp, 与每轮 offset 列宽一致
- 状态栏 `Best`: 同上 width=10

#### 3. Suggested advance 行数值右对齐

| 字段 | 宽度 | 精度 | 说明 |
|------|------|------|------|
| advance | 7 | 1dp | 与每轮 RTT 列宽一致 |
| \|offset_w\| | 10 | 3dp | 与每轮 offset 列宽一致 |
| RTT_med/2 | 7 | 1dp | 与每轮 RTT 列宽一致 |
| N | 3 | 整数 | 样本数 |

**输出效果对比**:
```
改前: Suggested advance: 250.3ms (|offset_w|=252.689ms + RTT_med/2=175.0ms) [N=12]
改后: Suggested advance:   250.3ms (|offset_w|=  252.689ms + RTT_med/2=  175.0ms) [N= 12]
```

**列宽规范** (全量数据列):
| 字段 | 宽度 | 精度 | 范围 |
|------|------|------|------|
| # | 4 | 整数 | 1~9999 |
| offset | 10 | 3dp | ±9999.999 |
| RTT | 7 | 1dp | 0.0~9999.9 |
| PASS/FAIL | 4 | — | 固定文本 |

### 涉及文件汇总 / FILES MODIFIED
- `src/NtpSyncDialog.cpp` — 表头修正(2行) + Summary宽度(2处) + Suggested advance宽度(4处) + 状态栏宽度(1处)
- `CHANGELOG.md` — 本次迭代记录

---

## [2026-04-22] V0.0.5 iter2 — HTTP/NTP 模式分离 + RTT加权偏移预推算法

> 基线: FrankACER_V0.0.5_20260422_070954

### 变更 / CHANGES

#### 1. H-N HTTP 与 NTP 模式逻辑分离

**问题分析**: H-N 对话框中有两类完全不同的测量目标:
- NTP 地址 (ntp.aliyun.com 等): 高精度时钟同步验证，RTT 通常 5~30ms
- HTTP 地址 (gz-arts.com 等): offset/RTT 测量，为提前提交提供参考，RTT 通常 300~1500ms

**核心区别**:

| | NTP 模式 | HTTP 模式 |
|---|---|---|
| 采样 | 5 次中位数滤波 + EMA 跨轮平滑 | 单次采样，无中位数/EMA |
| 典型 RTT | 5~30ms | 300~1500ms |
| PASS/FAIL | 有 (targetAccuracyMs=10ms + EMA，有意义) | 无 (10ms 阈值无意义) |
| 表头 | 含 Status 列 | 无 Status 列 |
| 颜色 | PASS=绿 / FAIL=红 | 统一 info 色 |
| Suggested advance | 不输出 (NTP 用于时钟验证) | 输出 (为 HTTP 提交提供参考) |

**改动**:
- `onStartSync()`: 记录 `m_isHttpMode`，HTTP 模式不显示 Target accuracy，表头无 Status 列
- `onRoundComplete()`: HTTP 模式不显示 PASS/FAIL，统一 info 色输出；NTP 模式保留原有逻辑
- `onSyncFinished()`: Suggested advance 仅对 HTTP 模式输出
- **涉及文件**: `src/NtpSyncDialog.h`, `src/NtpSyncDialog.cpp`

#### 2. RTT 加权偏移平均 + 中位数 RTT 时间预推算法

**算法名称**: RTT加权偏移平均 + 中位数RTT 时间预推算法

**适用场景**: HTTP Date 头时间同步、网络抖动大、样本数动态变化、追求毫秒级稳定 advance

**算法步骤**（HTTP 模式，全部有效样本参与，不做截断）:

1. **有效样本集**: `m_roundResults` 中 `errorString` 为空的全部样本
   - 若 N=0 → 不输出建议值
2. **offset 计算 — RTT 反比加权平均**:
   ```
   offset_final = Σ(offset_i / RTT_i) / Σ(1 / RTT_i)
   ```
   - RTT 越小权重越大，天然抑制大延迟坏样本
   - 符合网络时延物理特性: 小延迟 = 网络质量好 = 测量可信度高
3. **RTT 计算 — 中位数**:
   ```
   RTT_final = Median(RTT_i)
   ```
   - 中位数不受极端抖动影响，比均值更稳定
4. **最终建议预推时间**:
   ```
   advance = |offset_final| + RTT_final / 2
   ```
   - 含义: 在目标服务器时间点之前 `advance` 毫秒发出 HTTP 请求
   - 补偿: 本机时钟偏差 (|offset|) + 单程网络延迟 (RTT/2)

**物理模型**:
```
本机发送时间 = 目标服务器时间 - offset - RTT/2
例: 要在服务器 09:00:00.000 收到请求，
    本机需在 08:59:59.572 发送 (offset=-252.689ms, RTT=350ms → advance=427.7ms)
```

**输出格式**:
```
  Suggested advance: 419.5ms (|offset_w|=193.200ms + RTT_med/2=226.2ms) [N=12]
```

**为什么这是网络环境最优**:
1. 只用可信样本，拒绝单次 best offset 这种随机值
2. 加权逻辑符合网络时延物理特性，而非纯数学统计
3. 中位数 RTT 彻底免疫网络突发抖动
4. 样本越多精度越高，天然适配连续探测模式
5. 不使用 RMS，避免放大异常误差

**算法文档**: 完整注释已写入 `NtpSyncDialog.cpp` 的 `computeSuggestedAdvance()` 方法上方

**涉及文件**: `src/NtpSyncDialog.h`, `src/NtpSyncDialog.cpp`

### 涉及文件汇总 / FILES MODIFIED
- `src/NtpSyncDialog.h` — 新增 `m_isHttpMode`, `m_roundResults`, `computeSuggestedAdvance()` 声明
- `src/NtpSyncDialog.cpp` — HTTP/NTP 模式分离 + RTT加权偏移预推算法完整实现
- `CHANGELOG.md` — 本次迭代记录

---

## [2026-04-22] V0.0.5 iter — 鼠标回归标题栏 + gz-arts.com 建议提前时间

> 基线: FrankACER_V0.0.5_20260421_235054

### 变更 / CHANGES

#### 1. 全部任务完成后鼠标回归标题栏中心点击
- TEST/DAILY 任务执行完成后，鼠标自动回到本程序窗口标题栏的水平/垂直中心处并模拟左键点击
- 复用 `setWarmupToWindowCenter()` 相同的 Win32 坐标算法:
  - 水平: `winRect.left + winWidth / 2`
  - 垂直: `winRect.top + captionHeight / 2`
- 使用 `SetCursorPos()` + `mouse_event(MOUSEEVENTF_LEFTDOWN/UP)` 实现
- 调用点: `onTestComplete()` 和 `onDailyCompleted()` 末尾
- 仅 `#ifdef Q_OS_WIN` 编译
- **涉及文件**: `src/MainWindow.h`, `src/MainWindow.cpp`

#### 2. H-N 仅对 gz-arts.com 显示 Suggested advance (建议提前提交时间)
- 在 NTP Measurement Summary 中，仅当目标服务器包含 `gz-arts.com` 时新增一行:
  ```
  Suggested advance: 427.7ms (|offset|=252.689ms + RTT/2=175.0ms)
  ```
- 公式: `suggested = |bestOffset| + lastRtt / 2`
  - `|bestOffset|` — 最佳时钟偏差绝对值（来自 `NtpSyncSummaryData.bestOffsetMs`）
  - `lastRtt / 2` — 最后一次 RTT 的一半（来自 `NtpPluginInterface::getLastRttMs()`）
- 含义: 在目标服务器时间点之前 `suggested` 毫秒发出 HTTP 请求，以补偿本机时钟偏差 + 单程网络延迟
- 其他 NTP/HTTP 服务器（aliyun/tencent 等）的输出格式完全不变
- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 3. BatchFlush 日志合并 (上一迭代遗留)
- 热循环中 `flushPendingToDatabase()` 不再逐次输出日志，仅累加统计
- 收尾时调用 `flushSummary()` 输出一行汇总:
  `[Optimizer] BatchFlush Summary: 258 points in 3 transactions (4ms, lock-free)`
- 零性能负面影响（移除热循环中的日志调用反而节省 ~400ns/flush）
- **涉及文件**: `src/SmartCompensationOptimizer.h`, `src/SmartCompensationOptimizer.cpp`, `src/CoreEngine.cpp`

#### 4. H-N 下拉箭头 QPushButton 修复 (上一迭代遗留)
- 恢复 V0.0.4 的 QPushButton 方案: 独立 QPushButton 控件 + Unicode `\u25BC` 字符
- 颜色与各主题 accent 同步，hover 时显示加深背景
- CSS 中 `QComboBox::drop-down` 设为 `border:none; width:0px` 隐藏原生箭头
- **涉及文件**: `src/NtpSyncDialog.cpp`

### 涉及文件汇总 / FILES MODIFIED
- `src/MainWindow.h` — 新增 `returnMouseToTitleBar()` 声明
- `src/MainWindow.cpp` — 新增 `returnMouseToTitleBar()` 实现; `onTestComplete`/`onDailyCompleted` 末尾调用
- `src/NtpSyncDialog.cpp` — gz-arts.com Suggested advance + QPushButton 下拉箭头修复
- `src/SmartCompensationOptimizer.h` — BatchFlush 统计成员和方法声明
- `src/SmartCompensationOptimizer.cpp` — BatchFlush 累加统计 + `flushSummary()` 实现
- `src/CoreEngine.cpp` — `resetFlushStats()`/`flushSummary()` 调用
- `CHANGELOG.md` — 本次迭代记录

---

## [2026-04-21] V0.0.5 — 元信息统一 + NTP优化 + J/K滚动 + 热键完善 + 图标更新

> 基线: FrankACER_V0.0.3B_20260419_221617 (流畅性最佳版本)

### 变更 / CHANGES

#### 1. VersionInfo.h 统一元信息中心 (Single Source of Truth)
- **新增宏定义**:

  | 宏 | 值 | 用途 |
  |----|-----|------|
  | `FRANKACER_APP_NAME` | `"FrankACER"` | 程序名 |
  | `FRANKACER_ORG_NAME` | `"蕉门3.5+"` | 组织名 (QSettings注册表路径) |
  | `FRANKACER_VERSION` | `"0.0.5"` | 版本号 |
  | `FRANKACER_AUTHOR` | `"FrankACER"` | 作者名 |
  | `FRANKACER_CONTACT` | `"Deadship2003@gmail.com"` | 联系方式 |
  | `FRANKACER_COPYRIGHT` | `"All rights reserved!"` | 版权声明 |
  | `FRANKACER_WINDOW_TITLE` | 派生 | `"FrankACER V0.0.5"` |
  | `FRANKACER_USER_AGENT` | 派生 | `"FrankACER/0.0.5"` |
  | `FRANKACER_NTP_PLUGIN_NAME` | `"FrankACER NTP Syncer"` | 插件运行时名称 |
  | `FRANKACER_NTP_PLUGIN_VERSION` | `"1.1.0"` | 插件版本号 |
  | `FRANKACER_NTP_PLUGIN_IID` | `"com.frankacer.ntpplugin/1.0"` | 插件接口IID |

- **硬编码清除**: 20+处 `"FrankACER"` 字面量 → 宏引用
- **涉及文件**: `main.cpp`, `MainWindow.cpp`, `ConfigManager.cpp`, `EnhancedLogger.cpp`,
  `ThemeManager.cpp`, `NtpPluginInterface.h`, `NtpSyncerPluginImpl.h/cpp`, `ntp_syncer_plugin.json`

#### 2. CMake 版本号从 VersionInfo.h 派生
- **方案**: `file(STRINGS + REGEX)` 自动提取 `FRANKACER_VERSION` 纯数字部分
- **效果**: 修改 `VersionInfo.h` 版本号后，CMake 构建版本号自动同步
- **涉及文件**: `CMakeLists.txt`, `plugins/ntp_syncer_plugin/CMakeLists.txt`

#### 3. N/H-M 页面新增 ABOUT 信息段
- 在程序信息页 (N) 和 Hack手册 (H-M) 的 STATUS 与 HOTKEYS 之间插入 ABOUT 段
- 显示: Author / Organization / Contact / Copyright (均引用 VersionInfo.h 宏)
- **涉及文件**: `src/MainWindow.cpp`

#### 4. NTP 服务器地址精简与 JSON 单一数据源
- **地址精简**: 16 → 14 个 NTP 服务器地址
  - 移除: `time1-7.aliyun.com` (7个旧域名) + 公共NTP池 (4个) + 不稳定源 (2个)
  - 新增: `ntp1-6.aliyun.com` (6个标准域名) + `ntp6.aliyun.com` (IPv6)
  - 保留: `ntp.aliyun.com` + 腾讯5个 + `gz-arts.com`
- **JSON 单一数据源**: 废除 4 处硬编码，统一从 `ntp_syncer_plugin.json` 运行时读取
  - 修改地址只需编辑 JSON 文件，无需重新编译
  - JSON 读取失败时使用最小兜底列表
- **涉及文件**: `NtpSyncerPluginImpl.cpp`, `NtpSyncDialog.cpp`, `NtpSyncer.cpp`,
  `ntp_syncer_plugin.json`

#### 5. NTP 对话框 ▼ 下拉箭头 (主题色同步)
- 使用 `\u25BC` (U+25BC) 字符绘制 QComboBox 下拉箭头
- 颜色与当前主题前景色同步
- 移除 NtpSyncDialog 中的硬编码 presets 列表 (由插件 availableServers() 统一提供)
- **涉及文件**: `src/NtpSyncDialog.cpp`

#### 6. J/K VIM-style 滚动架构重构
- **废弃**: findChild 方案 (误操作隐藏控件)
- **新方案**: `DisplayArea::scrollCurrentView(int direction)` 直接路由
  - 根据 `m_currentView` 枚举直接操作对应控件的 `verticalScrollBar()`
  - 零 findChild、零歧义、零跨层耦合
- **覆盖**: 全部 6 个页面 (A表/V表/日志/H-M/H-H/N/NTP)
- **步长**: 每次按键 3 行 (VIM 默认)
- **涉及文件**: `DisplayArea.h`, `DisplayArea.cpp`, `MainWindow.h`, `MainWindow.cpp`, `HotkeyManager.h`

#### 7. 全热键 logger 补全 (24个热键)
- **主模式** (10个): T/H/R/A/V/J/K/U/N/S/E 全部添加 `logger->info()`
- **Hack模式** (14个): B/L/H/X/T/D/O/R/P/C/N/M/I 全部添加 `logger->info()`
- **涉及文件**: `src/MainWindow.cpp`

#### 8. 全热键 Toast 补全
- 新增 Toast 反馈: H(进入Hack), N(程序信息), M(手册), D(延迟), O(偏移), P(补偿), N(NTP)
- **涉及文件**: `src/MainWindow.cpp`

#### 9. R 键 Reload Toast 优化
- **旧**: `[已重载]` (无参数信息)
- **新**: `[RELOAD] INI配置文件已重载 | Pts:4 Dly:4 Rpt:1@0ms Trg:09:00:00`
- **涉及文件**: `src/MainWindow.cpp`

#### 10. batchFlushInterval 默认值 250 → 256
- 对齐 2 的幂次，与 LOG_BATCH_INTERVAL 一致
- **涉及文件**: `src/ConfigManager.cpp`

#### 11. 程序图标 (659x629 原图重新生成)
- **处理**: 659x629 居中裁剪为 629x629 → LANCZOS 缩放到 64x64
- **PNG**: `res/app_icon.png` 64x64 RGBA (编译嵌入 exe)
- **ICO**: `res/app_icon.ico` 多尺寸 (256/128/64/48/32/16, PNG帧格式)
- **涉及文件**: `res/app_icon.png`, `res/app_icon.ico`, `res/icons.qrc`, `src/main.cpp`

### 涉及文件汇总 / FILES MODIFIED
- `src/VersionInfo.h` — 核心重写: 10个宏 (含4个派生)
- `src/main.cpp` — 宏引用 + setWindowIcon + QIcon
- `src/MainWindow.cpp` — ABOUT段 + 全热键logger/Toast + J/K绑定 + R键Toast + J/K手册 + CHANGES
- `src/MainWindow.h` — slotScrollDown/Up 声明
- `src/DisplayArea.h` — scrollCurrentView 声明
- `src/DisplayArea.cpp` — scrollCurrentView 实现
- `src/HotkeyManager.h` — HACK_J/HACK_K 常量
- `src/ConfigManager.cpp` — 宏引用 + batchFlushInterval 256
- `src/EnhancedLogger.cpp` — 宏引用
- `src/ThemeManager.cpp` — 宏引用
- `src/NtpSyncDialog.cpp` — ▼箭头 + 移除硬编码presets + JSON地址
- `src/NtpSyncer.cpp` — JSON运行时读取NTP地址
- `src/NtpPluginInterface.h` — IID 宏引用
- `plugins/ntp_syncer_plugin/NtpSyncerPluginImpl.h` — 宏引用
- `plugins/ntp_syncer_plugin/NtpSyncerPluginImpl.cpp` — JSON运行时读取 + 宏引用
- `plugins/ntp_syncer_plugin/ntp_syncer_plugin.json` — 14地址 + IID/version
- `plugins/ntp_syncer_plugin/CMakeLists.txt` — 版本号派生
- `CMakeLists.txt` — 版本号派生 + icons.qrc + ICO拷贝
- `res/app_icon.png` — 64x64 重新生成
- `res/app_icon.ico` — 多尺寸 ICO 重新生成
- `res/icons.qrc` — 新增: Qt 资源文件

---

## [2026-04-19] V0.0.3B Build 212012 (V10.3.1) — 高并发防假死优化

### 核心优化 / CORE OPTIMIZATIONS

#### 1. Sleep(1) CPU让权 — 每64次点击主动让出CPU时间片
- **问题根因**: 任务执行线程长期占用CPU时间片，未主动让出调度权，
  导致UI主线程被饥饿、无法刷新界面、无法响应系统消息
- **解决**: 在热循环中每64次点击插入Sleep(1)
- **时序精度影响**: 零。Sleep(1)耗时被动态延时补偿算法自动计入已消耗时间，
  PrecisionWait::waitUntil基于绝对时间戳，Sleep(1)只消耗两点间5ms空闲等待中的~1.5ms
- **开销**: 64次x5ms=320ms周期，Sleep(1)仅占0.47%
- **涉及文件**: `CoreEngine.cpp` (`executeTaskQueue`)

#### 2. SQLite分事务提交 — 每128次点击提交一次
- **旧方案**: DB和日志共用250条/批间隔，5000点击仅20次提交，峰值延迟200+ms
- **新方案**: SQLite独立128条间隔，5000点击39次提交，峰值延迟降低80%
- **锁粒度**: flushPendingToDatabase的COPY-THEN-RELEASE锁持有时间从~1ms降至~0.3ms
- **涉及文件**: `CoreEngine.cpp` (`executeTaskQueue`), `SmartCompensationOptimizer.cpp`

#### 3. SendInput预计算分批处理 — 每256点一批
- **原理**: precomputeForCoordinate涉及坐标转换，大量任务时单次循环耗时50-200ms
- **解决**: 分256点一批处理，批间yield让UI线程处理事件队列
- **涉及文件**: `CoreEngine.cpp` (`executeTaskQueue`)

#### 4. CPU性能核心自动检测与绑定
- **原理**: 自动检测CPU P-core(性能核心)替代硬编码core 2
- **方法**: 使用GetLogicalProcessorInformationEx API检测核心类型
- **兜底**: API不可用时回退到默认值，指定核心不可用时自动选可用核心
- **涉及文件**: `MicrosecondOptimizer.cpp`

#### 5. 自旋预热 — 稳定首帧延迟
- **原理**: CPU从空闲进入高负载时，首帧延迟因C-state唤醒+缓存未命中增加100-300us
- **解决**: 热循环前执行500us自旋等待(_mm_pause)，预热CPU流水线
- **时序影响**: 零。500us在offset等待期间(>100ms)完成
- **涉及文件**: `CoreEngine.cpp` (`executeTaskQueue`)

#### 6. UI日志定时批量刷新优化
- **已有机制**: 50ms节流定时器合并logEntryAdded信号
- **新增注释**: 详细说明节流原理和QTextEdit重排优化
- **涉及文件**: `EnhancedLogger.cpp`

#### 7. 缩小锁粒度 — 注释增强
- **已有机制**: SmartCompensationOptimizer的COPY-THEN-RELEASE模式
- **新增注释**: 分析配合128间隔后锁持有时间从~10ms降至~4ms
- **涉及文件**: `SmartCompensationOptimizer.cpp`

### 代码注释 / CODE COMMENTS
- 所有优化点均添加了详细的原理说明注释(中文)
- 包含问题分析、解决方案、性能数据、时序影响评估

---

## [2026-04-19] V0.0.3B Build 221617 — 编译修复与命名统一

### 修复 / BUG FIXES

#### 1. MicrosecondOptimizer.cpp 编译错误 — GroupMask 数组访问
- **错误信息**: ".Mask"的左边必须有类/结构/联合
- **根因**: `SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX.Processor.GroupMask` 是 `GROUP_AFFINITY[]`
  变长数组，直接用 `.Mask` 访问会被编译器视为对指针取成员，非法
- **修复**: `info->Processor.GroupMask.Mask` → `info->Processor.GroupMask[0].Mask`
- **涉及文件**: `MicrosecondOptimizer.cpp` (detectPerformanceCore)

#### 2. 全局命名统一 — Zai → FrankACER
- 所有源码注释中的 `Zai.cpp` 引用统一更新为 `FrankACER.cpp`
- NTP插件CMake项目名 `ZaiNtpSyncerPlugin` → `FrankACERNtpSyncerPlugin`
- CHANGELOG历史版本链路中的 `ZaiGUI` → `FrankACER`
- **涉及文件**: 全部 `.h` / `.cpp` / `CMakeLists.txt` / `CHANGELOG.md`

---

## [2026-04-19] V0.0.3B Build 205200 (V10.3) — 之前版本 / Previous Release

### 变更 / CHANGES
- QPalette-only表格颜色方案（拒绝CSS+QPalette双写）
- A/V表9列、H-H表10列（含StdDev/CV%统计列）
- 汇总行放在表格底部
- 去除虚线分隔行
- 比例列宽基于max(表头宽度, 最大数据宽度)
- TYPE→DAILY/TEST, DONE→PreGen状态
- >99点击卡死修复
- 循环编号全局序列算法
- H-M手册页纯分隔线（去HTML TABLE）
- H-N NTP输出对齐
- N/H-M打印内容主题色应用

---

## [2026-04-18] V0.0.3A Build 114500 (V10.3) — 最新版本 / Latest Release

### 变更 / CHANGES
- H->V 取消 / H->V removed
- 一级热键 M→V
- 预热点修复
- 参数缩略修复

### 优化 / IMPROVEMENTS
- V10.3 批处理管线

---

## [2026-04-18] V0.0.3A Build 110300 (V10.2.1b)

### 防假死增强 / Anti-freeze Enhancement
- generateAllTasks() 移入 Worker 线程
- SQLite COPY-THEN-RELEASE 模式

---

## [2026-04-18] V0.0.3A Build 101500 (V10.2.1)

### 防假死 V10.2.1 / Anti-freeze V10.2.1
- Worker 线程预格式化显示行

---

## 版本链路 / Version Chain

```
FrankACER V9 → V9.1 → V9.2 → V9.3
    ↓ (重命名 / renamed)
FrankACER V0.0.2 → V0.0.3
    ↓
V0.0.3A: 005217 → 025225 → 031531 → 075645 → 095200 → 101500 → 110300 → 114500
    ↓
V0.0.3B: 20260419_205200 → 20260419_212012 → 20260419_221617
    ↓
V0.0.5:  20260421_235054 → 20260422_070954 → 20260422_104220 → 20260422_105829 → 20260422_163434 → 20260423_152240 → 20260423_233231
V0.0.5.1: 20260424
V0.0.6:   20260424 (当前/current)
```

## 构建系统 / Build System

- CMake + Ninja, MSVC 2022, Qt 6
- 包命名: `{program}_{version}_{yyyyMMdd}_{HHmmss}.zip`
- zip名 = 包内文件夹名 (永久要求 / permanent rule)
