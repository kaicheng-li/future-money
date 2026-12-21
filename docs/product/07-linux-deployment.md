# Linux应用运行说明

代码交付包含前端、Python服务和C++计算扩展。服务器接入、HTTPS及进程托管由运营者现有环境管理。

## 开发依赖

需要Python 3.12及匹配的开发头文件、venv、C++17编译器。Ubuntu/Debian对应 `python3-dev`、`python3-venv`、`build-essential`，由服务器管理者安装。构建不依赖CMake/Ninja，也不会下载服务端浏览器。

```bash
bash build.sh
```

脚本创建 `.venv`、安装Python依赖，通过pip编译并安装C++扩展至虚拟环境；不会安装系统包或修改服务器配置。缺少编译器或Python头文件会在构建前给出提示。

### 提示缺少Python开发头文件

以构建实际使用的解释器版本为准。Ubuntu/Debian在项目根目录执行：

```bash
checkup_pyver=$(.venv/bin/python -c 'import sys; print(f"{sys.version_info.major}.{sys.version_info.minor}")')
sudo apt-get update
sudo apt-get install -y "python${checkup_pyver}-dev"
bash build.sh
```

例如Python 3.12对应 `python3.12-dev`，不要用另一版本的开发包替代。自编译或通过pyenv/conda安装的Python，应补齐同一安装的头文件；系统软件包的头文件不一定对应其路径。

## 应用配置

将配置写入项目根目录 `.env`（可参考 `.env.example`）。两个启动脚本会自动加载并导出其中变量，不需要手工执行 `set -a` 或 `source`。`.env`中的同名变量覆盖启动终端已有值；计算CLI的 `--processes` 参数优先于文件中的 `COMPUTE_WORKERS`。没有 `.env` 时继续使用已有环境变量与代码默认值。

| 环境变量 | 用途 |
|---|---|
| `ADMIN_PHONE`、`ADMIN_PASSWORD` | 启动时创建或更新管理员 |
| `SMS_WEBHOOK_URL` | 注册与重置密码使用的真实短信网关 |
| `MEMBER_DB` | SQLite数据库文件路径，默认 `server/member.db` |
| `WORKBENCH_DATA` | 报告、账户历史、合约覆盖和行情缓存根目录 |
| `V1_PRICE_SINGLE/PERSONAL/PROFESSIONAL` | 套餐售价，单位分，0禁用下单 |
| `TUSHARE_TOKEN` | 可选行情备用源 |
| `COOKIE_SECURE` | HTTPS访问时设为1；用http://直接访问必须为0，否则浏览器不保存登录Cookie，表现为账密正确也登录不进去 |
| `WEB_WORKERS` | Web接口进程数，启动脚本默认2 |
| `COMPUTE_WORKERS` | 独立计算进程数，当前4核服务器配置4；CLI默认0表示按可用CPU核数 |
| `HOST`、`PORT` | 启动脚本监听地址与端口，默认 `127.0.0.1:80` |

数据库文件的父目录及数据根目录须由应用运行用户读写。未设置 `WORKBENCH_DATA` 时使用 `${XDG_DATA_HOME:-~/.local/share}/StrategyCheckup`。

Web接口与计算任务分别运行，使用相同的 `MEMBER_DB` 和 `WORKBENCH_DATA`：

```bash
# Web接口进程
bash start-web.sh
```

在另一进程中运行计算服务：

```bash
bash start-worker.sh
```

两个入口都必须运行。Web提供页面、`/api/rpc`、任务查询和 `/admin`，只把任务写入SQLite；计算进程从队列领取任务，调用C++扩展，保存报告及结果。不会因已有计算而拒绝其他用户提交。

任务领取使用SQLite事务，计算进程持续续租（120秒租约，每10秒更新）；计算进程退出后，其他进程可在租约到期后继续处理中断任务。已有计算结果继续登记，否则重新计算，使用原预扣凭证。Web重启不影响独立计算服务。

当前配置面向4核、50GB、100人以内访问：2个Web接口进程＋4个独立计算进程。用户访问并发和实际计算并发分别控制，任务峰值通过持久队列接收，不等同于同时运行100个CPU计算。

## 已有数据

沿用原数据库，保留账户、套餐、试用、订单和登记记录。已有报告的HTML、PDF、哈希、行情CSV及归属meta应一并保留。新报告位于 `web/<账户id>/reports`，不会自动删除；旧共享目录通过归属记录读取。旧账户历史JSON继续读取，新运行历史保存在SQLite中。停止旧服务并一致地备份SQLite后，再按你的目录规划迁移数据；无需更改业务表。

## 验证范围

本机已验证pip构建原生扩展、账号隔离、超过20份报告保留、报告哈希、任务恢复及不重复扣次。在2个真实Web进程和4个独立计算进程下，100个登录账号同时提交全部接收，100份真实行情报告全部完成。该次本机集中提交的响应p95为3.61秒，最大4.69秒。另验证20个并发领取者只有1个取得同一任务，以及过期租约恢复和旧持有者不能修改任务。

本机为Windows；上述数字不是4核Linux服务器的实测或吞吐保证。Ubuntu原生构建CI已配置，本次没有远程运行CI或操作服务器。

## PDF导出

打开HTML报告后，点击“打印 / 另存为PDF”，在自己的浏览器打印窗口选择保存PDF。服务器不生成PDF文件，不需要Playwright或Chromium。

## 计算服务退出

更新后的计算服务支持Ctrl+C或SIGTERM：信号处理只设置标记，主进程停止接收工作并通知子进程退出；最多等待3秒后结束未响应子进程。只有确认子进程已经停止，才释放它所持的任务租约。排队、预扣和已保存的计算结果仍在SQLite中，下次启动可继续处理，不重复扣次。

Web服务与计算服务是两个独立进程。仅运行 `start-worker.sh` 不会提供网页。Web启动会显示实际监听地址，便于与现有服务器的上游端口核对。
