# V1 模块化工作台与前端重做 — 设计文档

> 历史设计/迭代记录：现行实现已改为正式Web，测试脚本、旧桌面代码及预览逻辑已删除。当前入口与配置以项目README为准。

> 日期：2026-12-20｜状态：用户已批准重构；交付方式已修订为浏览器 Web｜关联：[PRD](../../product/02-prd-strategy-checkup.md)、[产品架构](../../product/03-product-architecture.md)、[开发工作流](../../product/04-development-workflow.md)
> 方案：A（模块化工作台）已由用户选定；前端壳推荐 WebView2（若不同意请告知，则退化为 B 的 Win32 Tab 版）。

> **执行修订（用户最新指令优先）**：不再制作exe或WebView2壳，改为浏览器ES Modules前端 + 本地FastAPI服务 + C++ Python扩展。保留六模块、成本/体检算法、报告原文哈希和会员业务规则。下文WebView2、资源嵌入exe、安装包等桌面方案已由Web交付替代，实际运行与验收见[Web实现记录](2026-12-20-web-workbench-implementation.md)。

## 1. 一句话

把当前"一页表单 + 体检报告"的工作流改造成 **6 个模块的工作台**（工作台 / 策略库 / 回测 / 体检 / 报告 / 数据与合约），前端换成 **WebView2 壳 + 本地 Web 资源**，C++ 计算引擎、会员服务端、报告哈希/验真契约保持不变，并统一"研究终端"视觉语言。

## 2. 意图与为什么

**现状（读代码所得，2026-12-20）**

- 主窗口 `src/win32_ui.cpp`（1349 行）只有一个 `MainWindow` 页面：12 个策略按钮 + 品种/合约/交易所/日期/参数表单 + "基础回测 / 生成体检报告" + 4 个 KPI + 一张曲线 + 交易明细日志；成本参数在 `cost_dialog.cpp` 弹窗里；"打开报告 / 历史对比"是外部浏览器打开 HTML。
- 能力其实已经存在：`src/core/checkup.*`（20 个品种合约表、真实成本回测、6 项体检、25 点参数邻域扫描、指标）、`checkup_report.*`（本地 HTML/PDF/历史对比，存 `%LOCALAPPDATA%/StrategyCheckup/reports`）、`pdf_export.*`、`server/v1.py`（套餐、额度预扣/退还、报告登记、订单）。
- 但用户只能看到"一次运行"的入口，策略库、数据/合约、报告、历史都不是可单独进入、可反复回来的模块——所以体感是"只做了一个功能"。Win32 GDI 自绘也限制了图表交互、排版、热力图和响应式。

**目标（用户可感知的结果）**

1. 左侧导航 6 个模块，每个模块有自己的入口、内容、数据与主导动作，可深链接、可单独加厚。
2. 保留"选策略 → 填参数 → 一键体检 → 拿报告"的最短路径，不因模块化变啰嗦。
3. 界面是"给期货交易者的研究工作台"，不是通用 SaaS 卡片；报告、验真页与主界面同一套设计语言。
4. 计算仍在本机、策略参数不出本机；Web 页面零外部网络请求。

**非目标（V1 不做）**

- 不新增策略、不改 6 项体检算法与总评规则、不改成本模型口径。
- 不做纸面模拟跟踪、组合/多品种、套利模块（V2/V3）。
- 不接在线支付（保留服务端 `/v1/orders` + 后台确认）、不做自动开票、不改鉴权/计费规则。
- 不做纯 Web SaaS；不做移动端。

**反目标（技术上成立也算失败）**

- 只是把同一页拆成几个 Tab 的"假模块化"。
- Web 层变成必须联网的页面（CDN 字体、远程脚本）。
- 丢失现有"基础回测（免费 3 次/月）/ 完整体检（消耗报告额度）"的区别与预扣/退还逻辑。
- 破坏已登记报告的 SHA-256 验真（HTML 原文必须与登记的 `payload` 字节一致）。
- WebView2 运行时不存在的机器上出现白屏或崩溃。

## 3. 已确认的决策与备选方案

| 方案 | 做法 | 结论 |
|------|------|------|
| **A 模块化工作台 + WebView2** | 6 模块；WebView2 承载 UI；C++ 引擎经本地消息桥接 | ✅ 用户已选 |
| B 轻量 Tab 化 | 保留 Win32 单窗，顶部加 6 个 Tab | 未选：观感仍是工具，图表/排版受限，后续还要换壳返工 |
| C 扩功能版 | A 之外再加自选/纸上跟踪/参数优化/组合 | 未选：范围翻倍，V1 验证变慢 |

前端壳备选：继续 Win32 自绘（否：做不好工作台）；**WebView2（选）**；纯 Web 服务（否：策略与计算上云，与本地隐私卖点冲突）。

沿用的产品边界（已与用户确认）：首批用户散户；只做期货；前期仅第三方接口数据（新浪/akshare、Tushare）；定价后续讨论；V1 不含仿真交易。

## 4. 约束（来自现有代码，必须兼容）

| 现有事实 | 设计含义 |
|----------|----------|
| `core/checkup.h`：`Settings{contract, capital, slippage_ticks, lots}`；`contracts()` 20 个品种，仅填了 symbol/exchange/multiplier/tick，`margin=.1, limit=.1`、手续费为 0 默认 | 合约参数是"可编辑的研究假设"；V1 在"数据与合约"模块展示并持久化覆盖值，默认值沿用现有 |
| `assess()` 返回 6 项检查（成本压力/参数邻域/样本内外/分年度/盈利集中度/基准对比）+ `scan`（≤25 点）+ `verdict`；总评规则：成本/样本外/有效性失败→不通过，warning≥2→需谨慎，否则通过 | 体检页展示顺序与文案不改；不改算法 |
| `checkup_report.*`：报告存 `%LOCALAPPDATA%/StrategyCheckup/reports/SC-*.html/.pdf/.sha256/.data.csv`，保留最近 20 份；`SavedReport.id/payload`，服务端对 `payload` 做 SHA-256 | 目录、前缀、筛选、`payload` 语义保持不变；报告可改样式（新报告新哈希），旧报告仍可验真 |
| `server/v1.py` & `main.py`：`/auth/*`、`/me`、`/v1/me`、`/v1/plans`、`/v1/quota/reserve|commit|refund`、`/v1/reports`、`/verify/{id}`、`/v1/orders` | 服务端只改 `/verify/{id}` 的 HTML 样式；其余接口与字段不动 |
| `member_client.*`：token 仅在 C++ 内存；`ARBITRAGE_UI_PREVIEW` 跳过登录与计次 | token 不进入 JS；预览开关继续可用 |
| `data.cpp`：新浪/akshare 优先，Tushare 备用；分钟线约 1023 根；日内只 09:00–15:00 | 数据与合约模块显示数据源/覆盖提示；不改取数逻辑 |
| 构建：`build.ps1`（MSVC 直调）与 `CMakeLists.txt` 双轨，已有 `checkup_tests`、`report_export_smoke` | 两个构建脚本都要更新；现有测试必须继续通过 |
| 文案不一致（本次发现）：登录页标题/邀请文案仍是"套利回测工具"；Hero 写"100 次/年额度、5 次邀请、365 天"，与 V1 套餐（单份/个人 30 份/专业不限）不符 | 登录页与邀请文案统一改为"期货策略体检"；额度数字从 `/v1/me`、`/v1/plans` 读取，不写死 |

## 5. 信息架构

左侧导航固定 6 项，账户/套餐在右上角抽屉（不占导航项）。路由用 hash，可深链接：

`#/home`、`#/strategies`、`#/backtest?strategy=dual-ma&symbol=RB`、`#/checkup/<runId>`、`#/reports`、`#/reports/<reportId>`、`#/data`

| 模块 | V1 内容 | 数据来源 | 主导动作 | 以后加厚 |
|------|---------|----------|----------|----------|
| **工作台** `#/home` | 最近一次运行摘要（结论 + 4 指标 + 继续/看报告/再测一次）、最近 3 份报告、额度与套餐、数据源状态 | 本地 `history.json` + 报告目录 + `/v1/me` | 继续上次 / 新建回测 | 自选列表、每日提示 |
| **策略库** `#/strategies` | 12 张策略卡：原版（2）/扩展（10）分组；名称、一句话逻辑、参数摘要、周期（日线/分钟）、上次结论；卡片动作"去回测" | C++ 导出的策略目录（由 `strategy_parameters.h`/`checkup::strategy_name` 生成） | 选策略 → 回测 | 我的策略、可视化规则（V2） |
| **回测** `#/backtest` | 品种（20 品种自动补全，自动带出合约参数）、具体合约（留空=主连）、日期、策略参数（按目录动态渲染）、**成本假设面板**（乘数/最小变动/手续费/平今/保证金/涨跌停/资金/手数/滑点，可折叠、可恢复默认，不再弹窗）；基础回测/生成体检报告；结果：4 KPI + 权益/回撤图 + 交易列表 + 导出 CSV | `checkup::backtest`、`data`、合约覆盖表 | 运行 | 参数扫描、多品种、组合（V2） |
| **体检** `#/checkup/<runId>` | 结论（印章）、6 项检查表（结论 + 证据）、参数邻域热力图、指标明细（年化/Sharpe/Calmar/胜率/盈亏比/Profit Factor/最大连亏等）、交易列表；"生成报告"或"打开报告" | `checkup::assess` 结果（本地 history 保存） | 生成/打开报告 | Walk-Forward、蒙特卡洛 |
| **报告** `#/reports` | 报告列表（最近 20 份：日期、品种、策略、结论、引擎）；打开 HTML/PDF、复制验真链接、选最多 3 份并排对比（应用内对比页） | 报告目录 + 边车 meta | 打开/对比/验真 | 白标、分享、成交记录复核（V1.5） |
| **数据与合约** `#/data` | 20 个品种的合约表（乘数/最小变动/手续费/平今/保证金/涨跌停，可编辑）+ 恢复默认；"研究假设"声明；数据源与缓存状态（来自最近一次取数的 `provider`/`coverage` 提示） | `core/checkup::contracts()` + 本地 `contracts.json` + 最近运行的数据提示 | 保存覆盖值 | 用户自备数据、合规数据源、换月管理 |
| **账户**（右上抽屉） | 手机号、套餐、剩余报告份数、额度到期、邀请码（复制）、购买/续费说明、刷新状态、退出登录 | `/v1/me`、`/v1/plans` | 购买/续费（沿用人工确认） | 在线支付、发票 |

**工作台线框（1440×900）**

```
┌────────────────┬──────────────────────────────────────────────────────────────┐
│ 期货策略体检    │  RB 双均线 · 2024-01-02 ~ 2025-12-31 · 日线                   │
│ 研究终端 v1.0   │  结论：需谨慎（2 项警告）        [查看体检] [看报告] [再测]   │
│                │  ─────────────────────────────────────────────────────────  │
│ ● 工作台        │  净利 +18,420   年化 6.1%   最大回撤 -9.3%   交易 57        │
│ ○ 策略库        │  ─────────────────────────────────────────────────────────  │
│ ○ 回测          │  最近报告                              额度                   │
│ ○ 体检          │  12-18  RB 海龟    通过               剩余 12 份            │
│ ○ 报告          │  12-17  M 动量     不通过             个人版 · 至 2027-01   │
│ ○ 数据与合约    │  12-15  CU 双均线  需谨慎            [购买 / 续费]          │
│                │                                                            │
│                │  数据源：新浪（akshare）· 最近 12-20 10:32 · 分钟线近 1023 根  │
└────────────────┴──────────────────────────────────────────────────────────────┘
```

**回测页线框（关键变化：成本从弹窗进页面）**

```
┌─ 回测 ─────────────────────────────────────────────────────────────────────┐
│ 策略  [双均线 ▾]        品种 [RB]  合约 [    ] 主连   2024-01-02 → 2025-12-31│
│ 参数  快线 [10]  慢线 [30]                                          [重置]  │
│ ▸ 成本假设（RB 螺纹钢 · 乘数 10 · 最小变动 1）         [展开/折叠]            │
│ ──────────────────────────────────────────────────────────────────────────│
│ [基础回测（本月剩 3 次）]   [生成体检报告（用 1 份额度）]                     │
│ ──────────────────────────────────────────────────────────────────────────│
│ 结果：KPI ×4   权益/回撤图                             [导出 CSV]           │
│ 交易明细表（contract / 方向 / 开平时间 / 价格 / 手续费 / 净盈亏 / 持仓）      │
└────────────────────────────────────────────────────────────────────────────┘
```

## 6. 关键流程

1. **最短路径（保持一键）**：策略库卡片"去回测" → 预选策略与默认参数 → 填品种/日期 → "生成体检报告" → 结果页给出结论 → 报告自动保存并出现在报告列表。全程 ≤ 3 次点击 + 表单。
2. **基础回测**：同上但点"基础回测"；不消耗报告额度，受每月 3 次免费限制；只返回曲线/交易/KPI，不含 6 项体检；结果页提示"需要报告请生成体检报告"。
3. **体检 → 报告**：完整体检自动生成本地报告、登记服务端、返回 `verify_url`；体检页"打开报告"用系统默认浏览器（沿用现状），报告模块提供列表/对比/验真链接。
4. **运行状态机**：`idle → validating → reserving → running(data → backtest → assess) → registering → done`；任一步失败 → `refund`（若已预扣）→ 展示原因错误。运行期间禁用运行按钮与切换策略，其他模块只读可看。
5. **额度与预览**：`ARBITRAGE_UI_PREVIEW` 下跳过登录/预扣/登记（与现在一致），工作台显示"预览模式"。
6. **退出/重开**：V1 不持久化登录 token（沿用现状）；本地 `history.json`、`contracts.json`、报告文件跨启动保留。

## 7. 前端架构（WebView2）

**7.1 壳与资源**

- 用 WebView2（Evergreen Runtime）承载 UI；启动时 `GetAvailableCoreWebView2BrowserVersionString` 检测，缺失则原生弹窗给出安装指引（安装包内置 bootstrapper），不出现白屏。
- Web 资源（HTML/CSS/JS/字体/uPlot）嵌入 exe 资源，用 `WebResourceRequested` 拦截 `https://app.local/*` 返回；**不依赖本地 HTTP 服务、不依赖外网**。CSP：`default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'`。
- 无 Node 构建步骤：原生 ES Modules；图表用 vendored uPlot（MIT，约 40 KB）；热力图用 CSS grid；字体用子集化 woff2 内嵌（中文 Noto Sans SC 常用字 + 数字 IBM Plex Mono，控制在 ~1.5 MB 内；若嫌大，中文退回系统微软雅黑，数字保留 Plex Mono）。
- 旧 `win32_ui.cpp` 在迁移期保留为 `ARBITRAGE_UI_LEGACY` 回退编译开关；功能对齐并验收后删除。

**7.2 桥接协议（JS ↔ C++，JSON）**

- JS → C++：`window.chrome.webview.postMessage(JSON.stringify({id, method, params}))`
- C++ → JS：`PostWebMessageAsJson({"id", "ok", "data"|"error:{code,message}"})`；服务端推送用 `{"event":"...", "data":...}`（如 `run.progress`、`quota.updated`）。
- 所有回调在 UI 线程发出；回测/网络在 worker 线程执行，结果 `PostMessage` 回 UI 线程再发给 WebView2。

| method | 参数 → 返回 | 说明 |
|--------|-------------|------|
| `app.info` | → `{version, engine, preview, serverUrl}` | 启动信息 |
| `auth.status` / `auth.login` / `auth.register` / `auth.sendCode` / `auth.logout` | 与现有 `/auth/*` 同字段 → `{info}` | token 只存 C++；JS 只拿 `MemberInfo` |
| `account.me` / `account.plans` / `account.createOrder` | → 现有 `/v1/me`、`/v1/plans`、`/v1/orders` 结果 | 套餐价格由服务端配置 |
| `catalog.strategies` | → `[{key,name,group,description,params:[{key,label,default,min,max,hint}],intraday,scan:{x,y}}]` | 来自 `strategy_parameters.h` + `checkup::strategy_name` + 参数校验 |
| `catalog.contracts` | → `[{symbol,exchange,multiplier,tick,margin,limit,fee:{open,close,today},overridden}]` | 默认值 + `contracts.json` 覆盖合并 |
| `contracts.save` | `{symbol, patch}` → 保存后的合约 | 写 `contracts.json`；下次回测生效 |
| `backtest.run` | `{query, costs, full}` → `{runId, summary:{metrics, verdict?, checks?, scan?, report?}, rows?, trades?}` | 完整流程含 reserve/register/finish；失败退还额度 |
| `history.list` / `history.get` | → 最近 20 次运行（含体检摘要，不含原始 K 线） | 本地 `history.json` |
| `reports.list` | → `[{id, createdAt, symbol, strategyName, verdict, htmlPath, pdfPath, verifyUrl, meta}]` | 读报告目录 + `SC-*.meta.json` 边车；旧报告无 meta 时降级解析 |
| `reports.open` / `reports.compare` | `{id}` / `{ids:[..≤3]}` | 打开系统浏览器 / 返回对比数据（应用内对比页渲染） |
| `shell.openUrl` | `{url}` | 只允许 http(s)/file 白名单 |

**7.3 本地数据**

- `%LOCALAPPDATA%/StrategyCheckup/history.json`：最近 20 次运行的摘要（query、costs、metrics、verdict、checks、scan、reportId），供工作台/体检页重看；原始 K 线不进 JSON。
- `%LOCALAPPDATA%/StrategyCheckup/contracts.json`：合约覆盖值。
- `%LOCALAPPDATA%/StrategyCheckup/reports/SC-*`：沿用现有 `.html/.pdf/.sha256/.data.csv`，新增 `.meta.json`（列表用）。
- 报告 HTML 的 `payload`（写入 `.sha256` 并上传服务端登记的字符串）必须与落盘 HTML 字节一致——这是验真的前提，写代码时用单一生成函数输出两者。

**7.4 代码结构（建议）**

```
src/core/            现有 checkup.* / strategy_parameters.h / model.h（不动算法）
src/app/             backtest_service.*、member_client.*、catalog.*（策略目录）、
                     contract_store.*（覆盖值）、history_store.*、report_store.*
src/web/             webview_host.*（窗口/运行时检测）、bridge.*（方法分发）、
                     resources.*（内嵌资源拦截）
web/                 index.html、styles/tokens.css、styles/app.css、js/{router,store,api,views/*,charts}.js
                     vendor/uplot.min.js、fonts/*.woff2
src/win32_ui.cpp     迁移期保留（ARBITRAGE_UI_LEGACY）
```

**7.5 构建与发布**

- `build.ps1` 与 `CMakeLists.txt`：加入 WebView2 SDK（`WebView2.h` + `WebView2LoaderStatic.lib` 或 loader dll）、资源编译（.rc）与 `web/` 嵌入；保留 `ArbitrageToolPreview.exe`（`/DARBITRAGE_UI_PREVIEW`）。
- 安装包（Inno Setup/NSIS）：每用户安装到 `%LOCALAPPDATA%/Programs/StrategyCheckup`，创建快捷方式；运行前检查/引导 WebView2 Runtime；代码签名在后续版本补。
- 启动目标：冷启动 < 2s，登录后进入工作台；回测期间 UI 不卡。

## 8. 视觉与交互（frontend-design）

**主体**：中国期货交易者的"策略研究工作台"——密集数字、风险结论、可复核的报告。白天长时间看盘、偶尔打印报告，因此用浅色纸面而非深色终端。

**设计要点（刻意避开默认套路）**：不用奶油背景 + 陶土色、不用近黑 + 荧光绿、不用等宽圆角卡片堆 + 渐变装饰。唯一"记住的东西"是**结论印章**，其余克制。

**色彩 Token**

| 名称 | 值 | 用途 |
|------|----|------|
| `--paper` | `#F1F3F6` | 应用底色（冷灰蓝纸面） |
| `--surface` | `#FFFFFF` | 面板/表格底 |
| `--ink` | `#12212E` | 正文与导航底（深墨蓝） |
| `--muted` | `#5C6B7A` | 次要文字、标签 |
| `--line` | `#D5DDE5` | 分隔线/边框（主用细线，少用卡片） |
| `--brand` | `#1D4E79` | 主操作/链接（墨蓝） |
| `--brand-hover` | `#173E61` | 主操作悬停 |
| `--up` | `#C0392B` | 红涨：价格上行、盈利、多头 |
| `--down` | `#1E8A5C` | 绿跌：价格下行、亏损、空头 |
| `--warn` | `#A8641C` | 需谨慎、回撤曲线 |
| `--pass` | `#1F6B4F` | 通过 |
| `--fail` | `#B23A2E` | 不通过 |

- 语义色只用于数据与结论，不做装饰；红涨绿跌遵循国内期货习惯；回撤曲线用 `--warn`，避免出现"回撤=绿"的误读。
- 结论印章：圆形/方形墨印样式（通过/需谨慎/不通过），用于体检页首屏、报告封面、工作台最近一次、验真页；仅报告封面允许 -2° 轻微旋转。

**字体与排版**

- 中文与标题：`"Noto Sans SC"`（400/500/700，内嵌子集；退化到系统"微软雅黑"）；数字与表格：`"IBM Plex Mono"`（400/500），全部 `font-variant-numeric: tabular-nums`。
- 字号阶梯：12 / 13 / 15 / 18 / 24 / 32；正文行高 1.5，标题 1.2；正文行宽 ≤ 76 字符（表单/说明区）；表格行高 34–36px，数字右对齐。
- 标题不使用全大写英文眉标、不用"WORD — 片段"式标签；按钮文案即结果（"生成体检报告"→ 完成后"报告已生成"）。

**布局与组件**

- 左侧导航 200px（`--ink` 底、`--paper` 文字，选中项左侧 3px 品牌色条）；顶栏 52px；内容区 `max-width: 1320px`，24px 留白；面板用细线分隔，卡片只用于策略卡/报告行/工作台摘要三个真正独立的对象；圆角：输入 4px，标签 2px，面板 0。
- 图表：权益线 1.5px 墨蓝，回撤用琥珀面积；网格细线；十字光标提示框用等宽数字；支持键盘焦点与 tooltip。
- 热力图：5×5 网格，按净盈亏正负用红/绿强度（零值中性），行列标签为参数值；点击格子显示该组参数摘要（不触发重跑）。
- 动效只留两处：① 体检时 6 项检查依次亮起（有真实阶段事件才推进，不伪造进度）；② 结论印章落下（120ms 缩放+淡入）。`prefers-reduced-motion` 下全部取消；不做卡片悬浮上浮、不做逐段淡入。
- 空状态/错误态直接给下一步：例如"还没有回测。去策略库选一个策略，先跑一次基础回测。"；错误写清原因与修复动作，不道歉。
- 登录页：去掉 GDI 动画 K 线，改为左侧静态/极轻动效的 K 线纹理 + 一句话"先过体检，再上资金"，右侧表单沿用现有字段与校验；标题统一"期货策略体检"；额度/邀请数字从服务端读取。

**可访问性与 DPI**

- 键盘可达所有导航/表单/表格操作，焦点可见；颜色对比 ≥ WCAG AA；125%/150% DPI 布局不破；最小窗口 1180×760。

## 9. 报告、对比与验真

- **报告 HTML**：改用同一套 token 和印章；结构保持"结论 → 6 项检查表（含证据）→ 核心指标 → 权益/回撤（内联 SVG）→ 交易明细 → 数据来源与免责声明"。打印 CSS：A4、封面印章、表头不跨页断裂；PDF 仍走现有 `pdf_export`。
- **报告列表**：`reports.list` 读取 `SC-*.meta.json`；旧文件无 meta 时从 HTML 标题降级解析。按时间倒序，保留 20 份（沿用）。
- **对比页**：应用内页面（`#/reports/compare?ids=...`），3 列并排：结论、核心指标、6 项检查、参数与成本摘要、品种/区间；取代现在的外部 `index.html`（旧文件仍保留可打开）。
- **验真**：`/verify/{rid}` 改为统一视觉的只读页面（编号、SHA-256、引擎、登记时间、说明"仅证明登记内容一致，不背书收益"）；页面文字与哈希核对逻辑不变。
- **兼容性**：旧报告的 `.html/.sha256` 不动；旧链接仍可核对。新报告才使用新模板。

## 10. 验收标准

1. 6 个模块均可从左侧导航进入；hash 深链接可直接打开（刷新/重启后仍可回到对应页面）。
2. 从策略卡到拿到体检结论 ≤ 3 次点击 + 表单；"基础回测"与"生成体检报告"的额度差异、预扣/失败退还与现在完全一致。
3. 现有测试 `checkup_tests`、`report_export_smoke`、`strategy_tests`、`data_coverage_tests`、`legacy_parity` 全部通过；规则/引擎口径无变化。
4. 完整体检：本地生成 HTML → 上传登记 → `/verify/{id}` 可查；HTML 文件 SHA-256 与服务端登记值一致；额度正确扣减/失败退还；预览模式跳过计次。
5. 离线可用：Web 资源全部内嵌，无任何外部请求；断网时除登录/登记外功能可用。
6. 未安装 WebView2 的机器：给出明确安装引导，不白屏。
7. 视觉走查：主界面/体检/报告/验真四页使用同一 token；结论文案颜色与印章一致；打印报告不截断表头；`prefers-reduced-motion` 生效。
8. 1180×760 最小窗口、125%/150% DPI 下无横向滚动与控件重叠；键盘可完成一次完整体检。
9. 登录页与邀请文案不再出现"套利回测工具"和写死的"100 次/5 次/365 天"。
10. 回测运行期间 UI 可交互、可取消？——V1 不要求取消，但页面不冻结、按钮禁用状态清晰。

## 11. 工作量与顺序（单人，约 3 周 / 15 个工作日）

| 周 | 交付 | 验收 |
|----|------|------|
| 第 1 周 | WebView2 壳 + 资源内嵌 + 桥接（app/auth/account/catalog/contracts）+ 设计 token 与基础组件 + 登录页 + 工作台空态/真实态 | 预览模式可登录进工作台；`catalog.*` 返回 12 策略与 20 合约；无外网请求 |
| 第 2 周 | 策略库 + 回测页（参数动态表单 + 成本面板 + 运行 + 结果：KPI/图/交易表）+ 体检页（结论印章/6 项/热力图/指标）+ 运行状态机与额度 | 预览模式跑通"策略卡→回测→体检"；完整体检在测试服务器登记并返回验真链接 |
| 第 3 周 | 报告模块（列表/打开/对比/验真）+ 数据与合约（编辑+持久化）+ 报告/验真样式统一 + 安装包与 WebView2 检测 + 回归测试 + 空/错/加载态/DPI 走查 | 第 10 节 1–10 条全过；老报告仍可验真；`build.ps1` 与 CMake 均成功 |

## 12. 留给构建者决定（不必回来问）

- 前端框架：建议原生 ES Modules + 少量自写视图函数 + vendored uPlot；若用轻框架须无构建步骤或构建产物入库。
- 安装包技术（Inno Setup / NSIS / MSIX）、图标与 16px 线性图标集（内联 SVG）。
- 是否在迁移期保留 `ARBITRAGE_UI_LEGACY` 编译开关（建议保留到验收后）。
- 报告是在应用内预览还是默认浏览器打开（V1 建议后者，报告模块做摘要+对比）。
- 历史/边车 meta 的具体 JSON 字段命名（内部自洽即可）。
- 字体子集具体字符集与体积取舍。

## 13. 需要用户确认的点

1. **WebView2 壳**：接受安装包依赖/内嵌 WebView2 Runtime 吗？（不接受则退化为 B 的 Win32 Tab 版，工期 1–1.5 周但体验有上限。）
2. **品牌命名**：界面标题统一为"期货策略体检"（去掉"套利回测工具/ArbitrageTool"）可以吗？还是保留现名/另起名？
3. **范围优先级**：如果时间要压到 2 周，建议先砍"报告对比页"和"数据与合约编辑"，保留 6 模块导航与只读合约表——你能接受吗？
