"""工作台与会员API。项目根目录运行 bash start-web.sh。"""
import logging
import os
from contextlib import asynccontextmanager
from typing import Optional
from fastapi import Depends, FastAPI, Header, Request
from fastapi.responses import FileResponse, JSONResponse
from pydantic import BaseModel
import core, db, v1, tasks, cache

@asynccontextmanager
async def lifespan(app):
    db.init(); v1.init(); core.ensure_admin()
    tasks.init()
    try:
        yield
    finally:
        db.close()

app = FastAPI(title="Arbitrage Member Service", lifespan=lifespan)
HERE = os.path.dirname(__file__)

@app.exception_handler(core.ApiError)
async def api_error(_, e: core.ApiError):
    return JSONResponse({"ok": False, "code": e.code, "message": e.msg}, status_code=e.status)

@app.exception_handler(Exception)
async def unhandled_error(request: Request, e: Exception):
    logging.getLogger("futuretools").exception("unhandled error: %s %s", request.method, request.url.path)
    return JSONResponse({"ok": False, "code": "server_error", "message": "服务内部错误，请稍后重试"}, status_code=500)

def bearer(authorization: Optional[str] = Header(None)):
    return authorization[7:] if authorization and authorization.startswith("Bearer ") else None

def current_user(token=Depends(bearer)): return core.user_from_token(token)

def admin_user(u=Depends(current_user)):
    if u["role"] != "admin": raise core.ApiError("forbidden", "需要管理员权限", 403)
    return u

# ---------- 认证 ----------
class SmsReq(BaseModel): phone: str; purpose: str = "register"
class RegisterReq(BaseModel):
    email: Optional[str] = None; phone: Optional[str] = None; code: str = ""
    password: str; invite_code: str = ""; device_id: str
class LoginReq(BaseModel):
    email: Optional[str] = None; phone: Optional[str] = None
    password: str; device_id: str
class ResetReq(BaseModel): phone: str; code: str; new_password: str

@app.post("/auth/sms/send")
def sms_send(r: SmsReq): core.send_code(r.phone, r.purpose); return {"ok": True}
@app.post("/auth/register")
def register(r: RegisterReq): return {"ok": True, **core.register(r.email or r.phone, r.password, r.invite_code, r.device_id)}
@app.post("/auth/login")
def login(r: LoginReq): return {"ok": True, **core.login(r.email or r.phone, r.password, r.device_id)}
@app.post("/auth/reset_password")
def reset(r: ResetReq): core.reset_password(r.phone, r.code, r.new_password); return {"ok": True}
@app.post("/auth/logout")
def logout(token=Depends(bearer), u=Depends(current_user)): core.logout(token); return {"ok": True}

# ---------- 用户 ----------
@app.get("/me")
def me(u=Depends(current_user)): return {"ok": True, **core.summary(u["id"])}

class RunReq(BaseModel): run_token: str
@app.post("/quota/reserve")
def reserve(u=Depends(current_user)): return {"ok": True, **core.reserve(u["id"])}
@app.post("/quota/commit")
def commit(r: RunReq, u=Depends(current_user)): return {"ok": True, **core.finish_run(u["id"], r.run_token, True)}
@app.post("/quota/refund")
def refund(r: RunReq, u=Depends(current_user)): return {"ok": True, **core.finish_run(u["id"], r.run_token, False)}

# ---------- 管理员 ----------
class PayReq(BaseModel): amount: float; note: str = ""
class GrantReq(BaseModel): quota: int; days: int; source: str = "trial"; reason: str = ""
class StatusReq(BaseModel): status: str

def _row(r): return dict(r)

@app.get("/admin/users")
def a_users(q: str = "", limit: int = 50, a=Depends(admin_user)):
    c = db.conn(); like = f"%{q}%"; t = core.now()
    rows = c.execute("""SELECT u.id,u.phone,u.role,u.status,u.invite_code,u.created_at,u.last_login_at,
        COALESCE((SELECT SUM(quota_remaining) FROM grants g WHERE g.user_id=u.id AND g.expires_at>?),0) remaining,
        (SELECT MAX(expires_at) FROM grants g WHERE g.user_id=u.id AND g.source='purchase' AND g.expires_at>?) member_expires_at
        FROM users u WHERE u.phone LIKE ? OR u.invite_code LIKE ? ORDER BY u.id DESC LIMIT ?""", (t, t, like, like.upper(), min(limit, 200))).fetchall()
    return {"ok": True, "users": [{**_row(r), "v1": v1.access(r["id"])} for r in rows]}

@app.get("/admin/users/{uid}")
def a_user(uid: int, a=Depends(admin_user)):
    c = db.conn()
    if not c.execute("SELECT 1 FROM users WHERE id=?", (uid,)).fetchone(): raise core.ApiError("no_user", "用户不存在", 404)
    s = core.summary(uid)
    ledger = [_row(r) for r in c.execute("SELECT * FROM ledger WHERE user_id=? ORDER BY id DESC LIMIT 50", (uid,))]
    pays = [_row(r) for r in c.execute("SELECT * FROM payments WHERE user_id=? ORDER BY id DESC", (uid,))]
    invs = [_row(r) for r in c.execute("SELECT i.*, u.phone invitee_phone FROM invites i JOIN users u ON u.id=i.invitee_id WHERE inviter_id=? ORDER BY i.id DESC", (uid,))]
    devs = [_row(r) for r in c.execute("SELECT * FROM devices WHERE user_id=?", (uid,))]
    orders = [_row(r) for r in c.execute("SELECT id,plan,amount,state,created_at FROM v1_orders WHERE user_id=? ORDER BY created_at DESC", (uid,))]
    return {"ok": True, "id": uid, **s, "ledger": ledger, "payments": pays, "invites": invs, "devices": devs, "v1": v1.access(uid), "v1_orders": orders}

class TrialReq(BaseModel): reports: int = 3; days: int = 7; reason: str = ""; request_id: str = ""
class RevokeTrialReq(BaseModel): reason: str = ""
class CreateTrialUserReq(BaseModel):
    phone: str; password: str; reports: int = 3; days: int = 7; reason: str = ""; request_id: str = ""

@app.post("/admin/users")
def a_create_trial_user(r: CreateTrialUserReq, a=Depends(admin_user)):
    return {"ok": True, **v1.create_trial_user(a["id"], r.phone, r.password, r.reports, r.days, r.reason, r.request_id)}

@app.post("/admin/v1/users/{uid}/trial")
def a_trial(uid: int, r: TrialReq, a=Depends(admin_user)):
    return {"ok": True, **v1.grant_trial(a["id"],uid,r.reports,r.days,r.reason,r.request_id)}

@app.post("/admin/v1/entitlements/{eid}/revoke_trial")
def a_revoke_trial(eid: int, r: RevokeTrialReq, a=Depends(admin_user)):
    return {"ok": True, **v1.revoke_trial(a["id"],eid,r.reason)}

@app.post("/admin/users/{uid}/payment")
def a_pay(uid: int, r: PayReq, a=Depends(admin_user)): return {"ok": True, **core.admin_payment(a["id"], uid, r.amount, r.note)}
@app.post("/admin/users/{uid}/grant")
def a_grant(uid: int, r: GrantReq, a=Depends(admin_user)): return {"ok": True, **core.admin_grant(a["id"], uid, r.quota, r.days, r.source, r.reason)}
@app.post("/admin/users/{uid}/status")
def a_status(uid: int, r: StatusReq, a=Depends(admin_user)): core.admin_set_status(a["id"], uid, r.status); return {"ok": True}
@app.post("/admin/users/{uid}/reset_devices")
def a_reset(uid: int, a=Depends(admin_user)): core.admin_reset_devices(a["id"], uid); return {"ok": True}

@app.get("/admin/stats")
def a_stats(a=Depends(admin_user)):
    c = db.conn(); t = core.now()
    one = lambda q, *p: c.execute(q, p).fetchone()["n"]
    return {"ok": True, "users": one("SELECT COUNT(*) AS n FROM users WHERE role='user'"),
            "members": one("SELECT COUNT(DISTINCT user_id) AS n FROM grants WHERE source='purchase' AND expires_at>? AND quota_remaining>0", t),
            "revenue": one("SELECT COALESCE(SUM(amount),0) AS n FROM payments"),
            "runs_today": one("SELECT COUNT(*) AS n FROM ledger WHERE reason='run' AND created_at>?", t - t % 86400),
            "new_today": one("SELECT COUNT(*) AS n FROM users WHERE created_at>?", t - t % 86400),
            "v1_members": one("SELECT COUNT(DISTINCT user_id) AS n FROM v1_entitlements WHERE expires_at>?", t),
            "v1_trials": one("SELECT COUNT(DISTINCT user_id) AS n FROM v1_entitlements WHERE plan='trial' AND expires_at>? AND reports>0", t),
            "v1_runs_today": one("SELECT COUNT(*) AS n FROM v1_runs WHERE state!='refunded' AND created_at>?", t - t % 86400)}

@app.get("/admin/audit")
def a_audit(a=Depends(admin_user)):
    return {"ok": True, "items": [_row(r) for r in db.conn().execute("SELECT * FROM audit_log ORDER BY id DESC LIMIT 100")]}

@app.get("/admin")
def admin_page(): return FileResponse(os.path.join(HERE, "admin.html"))
@app.get("/health")
def health(): return {"ok": True}

# V1 APIs; legacy account/quota endpoints remain compatible.
from fastapi.responses import HTMLResponse
import html
class V1RunReq(BaseModel): kind: str = "basic"
class V1ReportReq(BaseModel): id: str; payload: str; engine: str; run_token: str
class V1OrderReq(BaseModel): plan: str
class V1ConfirmReq(BaseModel): amount_fen: int; provider_ref: str
@app.post("/v1/quota/reserve")
def v1_reserve(r: V1RunReq, u=Depends(current_user)): return {"ok": True, **v1.reserve(u["id"], r.kind)}
@app.post("/v1/quota/commit")
def v1_commit(r: RunReq, u=Depends(current_user)): return v1.finish(u["id"], r.run_token, True)
@app.post("/v1/quota/refund")
def v1_refund(r: RunReq, u=Depends(current_user)): return v1.finish(u["id"], r.run_token, False)
@app.post("/v1/reports")
def v1_register(r: V1ReportReq, u=Depends(current_user)):
    registered = v1.register(u["id"], r.id, r.payload, r.engine, r.run_token)
    return {"ok": True, **registered, "verify_url": "/verify/" + registered["id"]}
@app.get("/verify/{rid}", response_class=HTMLResponse)
def verify(rid: str):
    report = db.conn().execute("SELECT id,hash,engine,created_at FROM v1_reports WHERE id=?", (rid,)).fetchone()
    if not report: raise core.ApiError("no_report", "报告尚未登记", 404)
    return "<meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'><style>body{background:#f1f3f6;color:#12212e;font:15px/1.7 system-ui;margin:0;padding:7vh 24px}main{max-width:850px;margin:auto;background:white;border:1px solid #d5dde5;padding:40px}h1{color:#1d4e79;font-size:26px}p{overflow-wrap:anywhere}code{font-family:Consolas,monospace}.seal{display:inline-block;border:3px double #1d4e79;color:#1d4e79;padding:10px 18px;letter-spacing:3px}small{color:#5c6b7a}</style><main><span class='seal'>登记核对</span><h1>报告登记核对</h1><p>编号："+html.escape(report["id"])+"</p><p>SHA-256："+report["hash"]+"</p><p>引擎："+html.escape(report["engine"])+"</p><p>登记对象为HTML原始报告，请将HTML文件的SHA-256与此值比较。PDF是排版导出文件，哈希不同；请使用对应HTML核对登记内容。仅证明登记内容一致，不背书收益。</p><small>期货策略体检 · 研究工作台</small></main>"
@app.get("/v1/plans")
def v1_plans(): return {"ok": True, "plans": v1.plans(), "free_basic_per_month": 3}
@app.post("/v1/orders")
def v1_order(r: V1OrderReq, u=Depends(current_user)): return {"ok": True, **v1.create_order(u["id"], r.plan)}
@app.get("/v1/orders/{oid}")
def v1_order_state(oid: str, u=Depends(current_user)):
    order = db.conn().execute("SELECT id,plan,amount,state FROM v1_orders WHERE id=? AND user_id=?", (oid,u["id"])).fetchone()
    if not order: raise core.ApiError("no_order", "订单不存在", 404)
    return {"ok": True, **dict(order)}
@app.post("/admin/v1/orders/{oid}/confirm")
def v1_confirm(oid: str, r: V1ConfirmReq, a=Depends(admin_user)): return {"ok": True, **v1.settle_order(oid,r.amount_fen,r.provider_ref)}
@app.post("/admin/v1/orders/{oid}/refund_confirmed")
def v1_refund_confirmed(oid: str, a=Depends(admin_user)): return {"ok": True, **v1.refund_order(oid)}
@app.get("/healthz")
def healthz():
    db.conn().execute("SELECT 1")
    redis_ok = cache.ping()
    if not redis_ok:
        raise core.ApiError("redis_down", "Redis连接异常", 503)
    return {"ok": True, "db": "postgres" if db.is_pg() else "sqlite", "redis": cache.enabled()}

@app.get("/v1/me")
def v1_me(u=Depends(current_user)):
    info=core.summary(u["id"])
    rights=v1.access(u["id"])
    info.update(remaining=rights["remaining"], member_expires_at=rights["expires_at"],
                is_member=rights["access_kind"] in ("admin","paid","trial"), is_admin=rights["access_kind"]=="admin", access_kind=rights["access_kind"],
                trial_remaining=rights["trial_remaining"], trial_expires_at=rights["trial_expires_at"])
    info["payment_hint"]="V1售价由管理员配置。当前保留人工确认订单；微信/支付宝自动支付尚未开通。"
    return {"ok":True,**info}

import workbench
workbench.install(app)
# SPA fallback is handled by workbench.install() — do not add another here.
