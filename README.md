# 套利回测工具 C++ 重构版

这是旧版 `BoLL.exe` / `MACD.exe` 的原生 Windows C++ 重构骨架，目标是单 exe、无 Python/Qt 运行时依赖。

## 当前设计

- 原生 Win32 UI：登录页 + BOLL/MACD 回测页。
- 界面采用轻量桌面工作台布局：原生日期控件、策略切换、指标卡、累计盈亏/回撤曲线、回测日志和运行状态。
- 历史日线使用各期货交易所公开的官方行情接口或文件。
- 上期所、上期能源、郑商所、广期所已接入；大商所和中金所的 Excel/ZIP 官方格式正在适配。
- 输入具体合约时精确匹配；输入品种代码时按每日持仓量（其次成交量）生成主力连续序列。
- 数据请求跳过周末，采用有限并发和连接超时；官方站点不可达时会快速结束并显示错误，不会无限加载。
- BOLL 参数固定为 26 日均线、上下 2 倍标准差；MACD 为 12/26/9。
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
