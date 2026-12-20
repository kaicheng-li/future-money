# 套利回测工具 C++ 重构版

BOLL / MACD 按原始源码 `BOLL.py` / `MACD.py`（PycharmProjects/pythonProject）重写的原生 Windows C++ 版本，目标是单 exe、无 Python/Qt 运行时依赖。

## 当前设计

- 原生 Win32 UI：登录页 + BOLL/MACD 回测页。
- 界面采用轻量桌面工作台布局：原生日期控件、策略切换、指标卡、累计盈亏/回撤曲线、回测日志和运行状态。
- 品种代码必填（如 `RB`）；期货代码留空 = 主连（新浪 `RB0`），填写 = 具体合约（如 `2601` → `RB2601`）。
- 行情优先 akshare 数据源（新浪）；新浪没有所选区间时改用 Tushare `fut_daily`（主力 `RB.SHF`、合约 `RB2601.SHF`，后缀取自交易所下拉框），token 从 `TUSHARE_TOKEN` 环境变量读取。
- 开始日前 100 天作为指标预热；预热段与回测段按日期去重（原程序开始日会重复一行）。
- 源码对照：`python tests/legacy_parity.py <pythonProject 目录> <legacy_parity 可执行文件>`。
- BOLL 参数固定为 26 日均线、上下 2 倍标准差；MACD 为 12/26/9。
- BOLL 的输入标为“BOLL指标”，MACD 标为“MACD指标”，默认留空，分别记忆输入；按原版 EXE 的策略指令恢复计算、留空/非空分支、收益记录与异常行为，不再把这两个输入当作成交滑点。原版交易列的空值与数值 0 在 CSV 中分别保留。
- 新增策略显示各自参数：双均线的快慢周期、布林均值回归的周期与标准差倍数、海龟的入场/离场周期、菲阿里四价的 K 线周期、Dual Thrust 的 K1/K2 与 K 线周期、R-Breaker 的观察/反转/突破系数。菲阿里与 Dual Thrust 支持 1/5/15/30/60 分钟，R-Breaker 当前固定 5 分钟。成交滑点独立输入，单位为价格点数，各策略分别记忆输入；运行前校验参数，日志记录本次实际参数。
- 新增双均线（10/30 日）、布林均值回归（20 日、2 倍标准差）、海龟（20 日入场、10 日离场）。三种日线策略在收盘形成信号，次日开盘成交；回测起始日前的数据仅用于预热指标。
- 新增菲阿里四价、Dual Thrust、R-Breaker 日内策略。使用新浪近期期货 5 分钟行情和上一交易日日线，信号在分钟 K 线收盘生成，下一根开盘成交，日盘最后一根收盘平仓；只回测 09:00–15:00。新浪分钟接口只返回最近约 1023 根；所选时间超出可用范围时，使用区间内取得的数据继续回测，在日志和状态栏提示。日志显示请求日期及实际行情起止时间。整个区间无数据时才停止，并提示本次返回的数据范围。
- 当前收益按每手价格点数计算，尚未加入合约乘数、手续费及保证金。网格、跨期、跨品种、做市和 Alpha 对冲还需要多仓位、双合约或盘口数据与参数配置，未在此版本启用。
- 回测结果支持导出 CSV。
- 本地登录默认 `admin/admin123`，可用 `ARBITRAGE_USER`、`ARBITRAGE_PASSWORD` 环境变量覆盖。

## 架构分层

- 视觉层：`win32_ui.cpp`，只处理窗口、控件、主题、GDI 绘图和用户交互。
- 应用层：`backtest_service.cpp`，编排数据获取、策略执行、统计分析和 CSV 导出。
- 领域/逻辑层：`data.cpp`、`strategy.cpp`、`analytics.cpp`，不依赖 Win32 UI。
- 组合入口：`app.cpp`，负责初始化运行环境并装配服务与界面。

## 构建

在 PowerShell 中：

```powershell
./build.ps1
```

视觉调试时可构建跳过登录页的预览版本：

```powershell
./build.ps1 -Preview
```

也可以用 Visual Studio 打开 `CMakeLists.txt`。当前环境的 CMake 生成器对 VS 18 的自动检测不稳定，`build.ps1` 直接调用 MSVC，交付构建以它为准。

## 会员系统(新增)
- `server/`:会员服务端(FastAPI + SQLite),含管理后台 `/admin`,说明见 `server/README.md`。
- `src/member_client.*`:客户端联网层(WinHTTP);`win32_ui.cpp` 的登录/注册窗口、主界面会员状态栏、回测前预扣次数均已接入。
- 服务器地址:默认 `http://www.futuretool.site`，正式版编译后可直接使用；环境变量 `ARBITRAGE_SERVER` 优先于默认地址，也可通过编译宏 `MEMBER_SERVER_URL` 修改默认值。地址不带 `/admin`，通过 Nginx 的 80 端口连接，无需添加 `:8000`。
- 旧的 `admin/admin123` 本地登录已删除;`ARBITRAGE_UI_PREVIEW` 预览版仍跳过登录与计次。
- 构建增加了 `/utf-8` 与 `advapi32`(读取机器 GUID 作设备标识)。
