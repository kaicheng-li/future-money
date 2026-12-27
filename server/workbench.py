"""Local browser workbench. The C++ engine and existing membership rules are reused."""
import asyncio
import csv
import io
import json
import os
import re
import secrets
import threading
import time
from pathlib import Path
from fastapi import APIRouter, Request, Body
from fastapi.responses import FileResponse, Response, JSONResponse, StreamingResponse
from fastapi.staticfiles import StaticFiles
import cache, core, db, v1, tasks, audit
from workbench_runtime import DATA

ROOT = Path(__file__).resolve().parents[1]
try:
    import _checkup as engine
except ImportError:
    engine = None
lock = threading.RLock()
router = APIRouter()

def native():
    if engine is None: raise core.ApiError("engine_missing", "计算服务未就绪，请联系管理员", 503)
    return engine

def user(request):
    return core.user_from_token(request.cookies.get("workbench_session"))

def folder(uid):
    path = DATA / "web" / str(uid)
    path.mkdir(parents=True, exist_ok=True)
    return path

def read(path, default):
    return json.loads(path.read_text(encoding="utf-8")) if path.exists() else default

def write(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_suffix(".tmp")
    temp.write_text(json.dumps(value, ensure_ascii=False, allow_nan=False), encoding="utf-8")
    temp.replace(path)

def history(uid):
    with lock: old = read(folder(uid) / "history.json", [])
    merged = {run["id"]: run for run in old}
    merged.update({run["id"]: run for run in tasks.results(uid)})
    return sorted(merged.values(), key=lambda run: run["createdAt"], reverse=True)

def catalog(uid):
    result = native().catalog()
    with lock: overrides = read(folder(uid) / "contracts.json", {})
    result["contracts"] = [{**c, **overrides.get(c["symbol"], {}), "overridden": c["symbol"] in overrides} for c in result["contracts"]]
    return result

def account(uid):
    result = core.summary(uid)
    rights = v1.access(uid)
    used = db.conn().execute("SELECT COUNT(*) AS n FROM v1_runs WHERE user_id=? AND kind='basic' AND period=? AND state!='refunded'", (uid,v1.period())).fetchone()["n"]
    result.update(remaining=rights["remaining"], free_remaining=None if rights["unlimited_basic"] else max(0,3-used),
                  member_expires_at=rights["expires_at"], access_kind=rights["access_kind"],
                  is_admin=rights["access_kind"]=="admin", is_member=rights["access_kind"] in ("admin","paid","trial"),
                  trial_remaining=rights["trial_remaining"], trial_expires_at=rights["trial_expires_at"],
                  plans=v1.plans())
    return result

def report_roots(uid):
    return [folder(uid) / "reports", DATA / "reports"]


def report_path(uid, rid):
    for root in report_roots(uid):
        path = root / (rid + ".html")
        meta = read(path.with_suffix(".meta.json"), {})
        if path.exists() and meta.get("userId") == uid:
            return path
    raise core.ApiError("no_report", "报告不存在", 404)


def reports(uid):
    registered = {r["id"] for r in db.conn().execute("SELECT id FROM v1_reports WHERE user_id=?", (uid,))}
    result = {}
    for root in report_roots(uid):
        for path in root.glob("SC-*.html"):
            meta = read(path.with_suffix(".meta.json"), {})
            if meta.get("userId") != uid or path.stem not in registered:
                continue
            result[path.stem] = {"id":path.stem,"createdAt":meta.get("createdAt",path.stat().st_mtime),
                                "strategyName":meta.get("strategyName","历史报告"),"symbol":meta.get("symbol","—"),
                                "verdict":meta.get("verdict","旧版报告"),"engine":meta.get("engine","旧版"),
                                "verifyUrl":meta.get("verifyUrl",""),"runId":meta.get("runId"),"metrics":meta.get("metrics",{})}
    return sorted(result.values(), key=lambda report: report["createdAt"], reverse=True)


def run_job(job_id, uid, params, worker_id):
    try:
        record = tasks.get(uid, job_id)
        if record["stage"] in ("done", "failed"):
            return
        full = bool(params.get("full"))
        query = params["query"]
        costs = params.get("costs", {})
        if record["computed"]:
            result = json.loads(record["computed"])
        else:
            tasks.update(job_id, "reserving", worker_id)
            v1.reserve(uid, "report" if full else "basic", token=job_id)
            tasks.update(job_id, "running", worker_id)
            result = native().run(query, costs, full, uid)
            tasks.update(job_id, "computed", worker_id, computed=result)
        report = result["report"] if full else None
        if full:
            tasks.update(job_id, "registering", worker_id)
            verify_url = "/verify/" + report["id"]
            meta = {"id":report["id"],"runId":job_id,"userId":uid,"createdAt":record["created_at"],
                    "symbol":query["symbol"],"strategyName":native().catalog()["strategies"][query["mode"]]["name"],
                    "verdict":result["verdict"],"engine":result["engine"],"metrics":result["metrics"],"verifyUrl":verify_url}
            write(Path(report["path"]).with_suffix(".meta.json"), meta)
            result["report"] = {"id":report["id"],"hash":report["hash"],"verifyUrl":verify_url}
        else:
            result["report"] = None
        result.update(id=job_id, createdAt=record["created_at"], query=query, costs=costs, full=full)
        # Report registration, quota confirmation and task completion commit together.
        with db.tx() as connection:
            tasks.require_owner(connection, job_id, worker_id)
            if full:
                v1.register(uid, report["id"], report["payload"], result["engine"], job_id, connection=connection)
            else:
                v1.finish(uid, job_id, True, connection=connection)
            tasks.complete(connection, job_id, result, worker_id)
        cache.publish_job_event(job_id, "done", result={"id": job_id, "full": full, "verdict": result.get("verdict"), "report": result.get("report")})
    except tasks.LeaseLost:
        return
    except Exception as error:
        with db.tx() as connection:
            try:
                tasks.require_owner(connection, job_id, worker_id)
            except tasks.LeaseLost:
                return
            run = connection.execute("SELECT token FROM v1_runs WHERE token=? AND user_id=?", (job_id, uid)).fetchone()
            if run:
                v1.finish(uid, job_id, False, connection=connection)
            tasks.fail(connection, job_id, str(error))
        cache.publish_job_event(job_id, "failed", error=str(error))
    finally:
        db.close()


@router.post("/api/rpc")
def rpc(request: Request, body: dict = Body(...)):
    method=body.get("method"); p=body.get("params") or {}
    response=JSONResponse({"ok":True,"data":{}})
    if method=="app.info": return {"ok":True,"data":{"version":"web-1.0","engine":native().version}}
    if method=="auth.status":
        try: u=user(request);return {"ok":True,"data":account(u["id"])}
        except core.ApiError:return {"ok":True,"data":None}
    if method=="auth.sendCode":core.send_code(p["phone"],p.get("purpose","register"));return {"ok":True,"data":{}}
    if method in ("auth.login","auth.register"):
        device=request.cookies.get("workbench_device") or secrets.token_hex(20)
        if method=="auth.login": auth=core.login(p.get("email") or p.get("phone"), p["password"], device)
        else:auth=core.register(p.get("email") or p.get("phone"), p["password"], p.get("invite_code",""), device)
        response=JSONResponse({"ok":True,"data":account(auth["user_id"])})
        response.set_cookie("workbench_session",auth["token"],httponly=True,secure=os.getenv("COOKIE_SECURE", "0")=="1",samesite="strict")
        response.set_cookie("workbench_device",device,httponly=True,secure=os.getenv("COOKIE_SECURE", "0")=="1",samesite="strict",max_age=365*86400)
        return response
    if method=="auth.logout":
        token=request.cookies.get("workbench_session")
        if token:core.logout(token)
        response.delete_cookie("workbench_session");return response
    u=user(request);uid=u["id"]
    if method=="account.me":data=account(uid)
    elif method=="account.plans":data=v1.plans()
    elif method=="account.createOrder":
        data=v1.create_order(uid,p["plan"])
    elif method=="catalog.strategies":data=catalog(uid)["strategies"]
    elif method=="catalog.contracts":data=catalog(uid)["contracts"]
    elif method=="contracts.save":
        symbol=p["symbol"];default=next(c for c in native().catalog()["contracts"] if c["symbol"]==symbol)
        with lock:
            values=read(folder(uid)/"contracts.json",{})
            if p.get("reset"):values.pop(symbol,None)
            else:
                patch={k:float(v) for k,v in p["patch"].items() if k in default and k not in ("symbol","exchange")}
                if any(not __import__('math').isfinite(v) or v<0 for v in patch.values()):raise core.ApiError("bad_cost","成本必须为有效非负数")
                values[symbol]=patch
            write(folder(uid)/"contracts.json",values)
        data=catalog(uid)["contracts"]
    elif method=="history.list":data=history(uid)
    elif method=="history.summaries":
        limit=min(int(p.get("limit",20)),100); offset=max(int(p.get("offset",0)),0)
        symbol=p.get("symbol") or None; mode=p.get("mode")
        data=tasks.summaries(uid,limit=limit,offset=offset,symbol=symbol,mode=mode)
    elif method=="history.get":
        row=tasks.get(uid,p["id"])
        if row and row.get("result"):data=json.loads(row["result"])
        else:
            data=next((r for r in history(uid) if r["id"]==p["id"]),None)
        if not data:raise core.ApiError("no_run","运行记录不存在",404)
    elif method=="backtest.run":
        native()
        data={"runId":tasks.submit(uid,p)}
    elif method=="jobs.active":data=tasks.active(uid)
    elif method=="reports.list":data=reports(uid)
    elif method=="reports.compare":
        ids=p.get("ids",[])
        if len(ids)>3:raise core.ApiError("compare_limit","最多比较3份报告")
        available={r["report"]["id"]:r for r in history(uid) if r.get("report")}
        data=[available[rid] for rid in ids if rid in available]
    elif method=="audit.parse":
        # 解析 CSV 文本，仅做字段校验，不运行体检
        text=p.get("csv","")
        if not text:raise core.ApiError("bad_request","请提供 csv 字段",400)
        if len(text)>2*1024*1024:raise core.ApiError("too_large","CSV 文件不能超过 2 MB",400)
        try:
            trades=audit.parse_csv(text)
        except ValueError as e:
            raise core.ApiError("parse_error",str(e),400)
        symbols=list({audit._extract_symbol(t["contract"]) for t in trades})
        date_range=(min(t["entry_date"] for t in trades),max(t["exit_date"] for t in trades)) if trades else ("","")
        data={"trade_count":len(trades),"symbols":symbols,"date_range":date_range,
              "preview":[{k:v for k,v in t.items() if k!="_row"} for t in trades[:5]]}
    elif method=="audit.run":
        # 运行完整成交记录体检（消耗 1 次基础回测额度）
        text=p.get("csv","")
        if not text:raise core.ApiError("bad_request","请提供 csv 字段",400)
        if len(text)>2*1024*1024:raise core.ApiError("too_large","CSV 文件不能超过 2 MB",400)
        try:
            trades=audit.parse_csv(text)
        except ValueError as e:
            raise core.ApiError("parse_error",str(e),400)
        overrides=p.get("overrides") or {}
        # 体检本身不阻塞，但调用快，直接在请求进程里跑
        # （成交记录体检不运行 C++ 引擎，不需要 worker）
        try:
            result=audit.run_audit(trades,overrides)
        except Exception as e:
            raise core.ApiError("audit_error",f"体检运行失败：{e}",500)
        data=result
    elif method=="audit.contract_specs":
        # 返回内置合约规格供前端展示 / 供用户覆盖
        data=audit.CONTRACT_SPECS
    elif method=="audit.signal_check":
        # 信号一致性校验：用户成交 vs 策略模板信号
        text=p.get("csv","")
        if not text:raise core.ApiError("bad_request","请提供 csv 字段",400)
        if len(text)>2*1024*1024:raise core.ApiError("too_large","CSV 文件不能超过 2 MB",400)
        try:
            trades=audit.parse_csv(text)
        except ValueError as e:
            raise core.ApiError("parse_error",str(e),400)
        strategy_mode=int(p.get("strategy_mode",0))
        strategy_params=p.get("strategy_params") or ["","","",""]
        symbol=p.get("symbol","RB")
        exchange=p.get("exchange","上期所")
        try:
            result=audit.compare_with_strategy(trades,strategy_mode,strategy_params,symbol,exchange,uid)
        except Exception as e:
            raise core.ApiError("signal_error",f"信号校验失败：{e}",500)
        data=result
    else:raise core.ApiError("no_method","未知接口",404)
    return {"ok":True,"data":data}

@router.get("/api/jobs/{jid}")
def job(jid:str,request:Request):
    uid=user(request)["id"]
    record=tasks.get(uid,jid)
    if not record:raise core.ApiError("no_run","运行任务不存在",404)
    result={"id":jid,"stage":record["stage"]}
    if record["result"]:result["result"]=json.loads(record["result"])
    if record["error"]:result["error"]=record["error"]
    return result

@router.get("/api/jobs/{jid}/events")
async def job_events(jid:str,request:Request):
    uid=user(request)["id"]
    record=tasks.get(uid,jid)
    if not record:raise core.ApiError("no_run","运行任务不存在",404)

    stage_rank={"queued":0,"reserving":1,"running":2,"computed":3,"registering":4,"done":5,"failed":5}

    def event_payload(rec):
        payload={"id":jid,"stage":rec["stage"]}
        if rec.get("error"):payload["error"]=rec["error"]
        if rec["stage"]=="done" and rec.get("result"):
            res=json.loads(rec["result"])
            payload["result"]={"id":jid,"full":bool(res.get("full")),"verdict":res.get("verdict"),"report":res.get("report")}
        return payload

    async def event_stream():
        pubsub=None
        if cache.enabled() and record["stage"] not in ("done","failed"):
            try:pubsub=await cache.open_job_subscription(jid)
            except Exception:pubsub=None
        try:
            current=tasks.get(uid,jid) or record
            known=current["stage"]
            yield f"data: {json.dumps(event_payload(current), ensure_ascii=False)}\n\n"
            if known in ("done","failed"):return
            if pubsub is not None:
                async for raw in cache.iter_job_events(pubsub):
                    if await request.is_disconnected():break
                    if raw is None:
                        yield ": ping\n\n"
                        continue
                    try:parsed=json.loads(raw)
                    except Exception:continue
                    stage=parsed.get("stage")
                    if stage!="failed" and stage_rank.get(stage,-1)<=stage_rank.get(known,-1):
                        continue   # snapshot/duplicate already ahead of this event; never move backwards
                    known=stage or known
                    yield f"data: {raw}\n\n"
                    if stage in ("done","failed"):break
            else:
                while not await request.is_disconnected():
                    await asyncio.sleep(0.5)
                    cur=tasks.get(uid,jid)
                    if not cur:break
                    if cur["stage"]!=known or cur["stage"] in ("done","failed"):
                        known=cur["stage"]
                        yield f"data: {json.dumps(event_payload(cur), ensure_ascii=False)}\n\n"
                        if known in ("done","failed"):break
        finally:
            if pubsub is not None:await cache.close_job_subscription(pubsub)

    return StreamingResponse(event_stream(), media_type="text/event-stream", headers={"Cache-Control":"no-cache","X-Accel-Buffering":"no"})

@router.get("/api/reports/{rid}")
def report_file(rid:str,request:Request,download:bool=False):
    uid=user(request)["id"]
    if not re.fullmatch(r"SC-[\w-]+",rid) or rid not in {r["id"] for r in reports(uid)}:raise core.ApiError("no_report","报告不存在",404)
    return FileResponse(report_path(uid,rid),media_type="text/html",filename=(rid+".html") if download else None)

@router.get("/api/runs/{rid}/trades.csv")
def export_csv(rid:str,request:Request):
    uid=user(request)["id"];run=next((r for r in history(uid) if r["id"]==rid),None)
    if not run:raise core.ApiError("no_export","运行记录不存在",404)
    rows=run.get("trades") or []
    fields=list(rows[0]) if rows else ["direction","lots","entry_time","exit_time","entry","exit","commission","slippage","net","holding_bars","entry_reason"]
    output=io.StringIO();writer=csv.DictWriter(output,fieldnames=fields,extrasaction="ignore");writer.writeheader();writer.writerows(rows)
    return Response("\ufeff"+output.getvalue(),media_type="text/csv",headers={"Content-Disposition":f'attachment; filename="trades-{rid}.csv"'})

def install(app):
    app.include_router(router)
    dist_dir=ROOT/"web-next"/"dist"
    use_next=(dist_dir/"index.html").exists()
    assets_dir=(dist_dir/"assets") if use_next else (ROOT/"web")
    index_file=(dist_dir/"index.html") if use_next else (ROOT/"web"/"index.html")
    app.mount("/assets",StaticFiles(directory=assets_dir),name="web-assets")
    csp="default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'self'; frame-src 'self'"
    @app.get("/")
    def index():return FileResponse(index_file,headers={"Content-Security-Policy":csp})
    if use_next:
        @app.get("/{spa_path:path}")
        def spa_fallback(spa_path:str):
            # Only block actual API/server routes, let all frontend routes through
            if spa_path.startswith(("api/","auth/","v1/","verify/","health","healthz","admin","quota/","me")):
                raise core.ApiError("not_found","接口不存在",404)
            # Serve real files first (e.g. favicon.ico, robots.txt)
            candidate=dist_dir/spa_path
            if candidate.is_file():return FileResponse(candidate)
            # Everything else → SPA index (React Router handles it)
            return FileResponse(index_file,headers={"Content-Security-Policy":csp})
