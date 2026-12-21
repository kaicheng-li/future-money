# 当前代码架构与保留清单

交付目标：Linux正式Web。只有一套正式登录、账户权益、任务计算和报告登记链路；试用按账号发放，没有全局预览入口。

```text
浏览器：web/ 六模块界面
  ↓ 同源HTTP接口
FastAPI：server/main.py
  ├─ workbench.py：会话、RPC、任务提交、历史、报告访问和交易CSV
  ├─ core.py：认证、短信、账户、邀请、管理员基础操作
  ├─ v1.py：正式套餐、试用、报告额度、订单和登记
  ├─ tasks.py：SQLite任务队列、原子领取、租约和状态
  ├─ worker.py：独立计算进程，消费队列并调用C++扩展
  └─ db.py：SQLite及事务
        ↓ 独立计算进程中的原生函数调用
C++扩展：src/web/native.cpp
  ├─ src/core/：策略、成本、指标、回测、六项体检
  ├─ src/data.*、json.*、data_coverage.h：行情及覆盖说明
  ├─ src/checkup_report.*：HTML报告与浏览器打印入口
  └─ src/web/runtime_bridge.* → server/workbench_runtime.py
       HTTP、数据目录、标准哈希库
```

## 保留什么

| 文件或目录 | 用途 |
|---|---|
| `web/` | 浏览器正式界面，六个视图和公共组件 |
| `server/` | 正式服务、管理员后台、数据库与依赖声明 |
| `src/` | 真实C++引擎和Python绑定，均在当前构建或调用链中 |
| `build.sh`、`start-web.sh`、`start-worker.sh` | 原生Linux构建、Web接口及独立计算入口 |
| `pyproject.toml`、`setup.py`、`MANIFEST.in`、`requirements-web.txt` | pip构建C++扩展与安装Python依赖 |
| `.env.example` | 应用环境变量模板；两个启动脚本自动加载根目录 `.env` |
| `.github/workflows/ci.yml` | Ubuntu编译C++扩展，无部署步骤或测试脚本入口 |
| `docs/`、`README.md` | 现行运行/权限/架构说明，以及原始产品与设计资料 |
| `server/member.db*` | 已有业务数据，原样保留，不作为源码交付内容 |

账户与邀请逻辑仍读取历史会员表，不能将这些表或其依赖当作缓存清除。正式Web报告额度使用 `v1` 权益，历史数据兼容不代表存在预览模式。

## 删除什么

Windows的 `.ps1` 入口、旧EXE与 `.pyd`、本机虚拟环境、Visual Studio缓存、构建目录、测试脚本及产物、Python缓存、过期实现记录。

同时移除旧C++ CSV导出、旧结果结构与字段，以及桌面时期的本地历史索引HTML生成代码。正式Web的交易CSV、指标、报告比较继续保留。

pip编译过程中会生成 `build/`，安装的扩展位于 `.venv` 的site-packages中。构建产物不作为源码交付。

## 数据与运行约束

数据库路径由 `MEMBER_DB` 指定，报告、用户历史、合约覆盖和行情缓存根目录由 `WORKBENCH_DATA` 指定。服务器目录由运营者配置，代码不绑定某种部署方式。

任务参数、计算结果和状态保存在SQLite的 `workbench_jobs` 表中。API进程只接收提交/查询；独立计算进程通过事务领取任务，不同进程不能同时取得同一任务。

针对当前4核、50GB、100人以内访问，配置2个Web接口进程和4个计算进程。`WEB_WORKERS` 与 `COMPUTE_WORKERS` 分别控制数量；计算CLI未指定数量或设为0时按可用CPU核数运行。更多任务持久排队，计算不阻塞Web进程。

计算任务有120秒租约，运行中每10秒续租；进程异常退出后，其他进程在租约到期后接手。失去租约的旧进程不能提交结果或退还别的进程正在使用的额度。已保存计算结果继续登记，未保存的计算重新运行；复用预扣凭证，报告登记、额度确认和任务完成在同一事务提交。

依赖和应用配置见[Linux应用运行说明](product/07-linux-deployment.md)。

新报告按 `web/<账户id>/reports/` 隔离保存，不自动删除；旧共享目录的报告仍通过归属meta和登记记录校验账号后读取。运行历史完整保存到SQLite，旧 `history.json` 继续只读兼容。PDF由用户浏览器打印，服务端没有Chromium/Playwright依赖。

计算服务收到停止信号时先停止调度，最多等待3秒后结束未退出子进程；确认子进程停止后才释放其任务租约，避免旧进程与恢复进程同时提交。父子进程之间不再共享用于信号退出的Event锁。
