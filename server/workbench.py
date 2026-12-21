"""Local browser workbench. The C++ engine and existing membership rules are reused."""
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
from fastapi.responses import FileResponse, Response, JSONResponse
from fastapi.staticfiles import StaticFiles
import core, db, v1, tasks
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
    used = db.conn().execute("SELECT COUNT(*) FROM v1_runs WHERE user_id=? AND kind='basic' AND period=? AND state!='refunded'", (uid,v1.period())).fetchone()[0]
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
            connection.execute("UPDATE workbench_jobs SET stage='failed',error=?,worker_id=NULL,lease_until=0,updated_at=? WHERE id=?",
                               (str(error), time.time(), job_id))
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
        if method=="auth.login": auth=core.login(p["phone"],p["password"],device)
        else:auth=core.register(p["phone"],p["code"],p["password"],p.get("invite_code",""),device)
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
    elif method=="history.get":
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

@router.get("/api/reports/{rid}")
def report_file(rid:str,request:Request,download:bool=False):
    uid=user(request)["id"]
    if not re.fullmatch(r"SC-[\w-]+",rid) or rid not in {r["id"] for r in reports(uid)}:raise core.ApiError("no_report","报告不存在",404)
    return FileResponse(report_path(uid,rid),media_type="text/html",filename=(rid+".html") if download else None)

@router.get("/api/runs/{rid}/trades.csv")
def export_csv(rid:str,request:Request):
    uid=user(request)["id"];run=next((r for r in history(uid) if r["id"]==rid),None)
    if not run or not run["full"]:raise core.ApiError("no_export","完整体检后可导出交易CSV",403)
    output=io.StringIO();rows=run["trades"]
    writer=csv.DictWriter(output,fieldnames=list(rows[0]) if rows else ["entry_time","exit_time","net"]);writer.writeheader();writer.writerows(rows)
    return Response("\ufeff"+output.getvalue(),media_type="text/csv",headers={"Content-Disposition":f'attachment; filename="trades-{rid}.csv"'})

def install(app):
    app.include_router(router)
    app.mount("/assets",StaticFiles(directory=ROOT/"web"),name="web-assets")
    @app.get("/")
    def index():return FileResponse(ROOT/"web"/"index.html",headers={"Content-Security-Policy":"default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'self'; frame-src 'self'"})
