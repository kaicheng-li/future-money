"""会员服务 API。运行: uvicorn main:app --host 0.0.0.0 --port 8000"""
import os
from contextlib import asynccontextmanager
from typing import Optional
from fastapi import Depends, FastAPI, Header, Request
from fastapi.responses import FileResponse, JSONResponse
from pydantic import BaseModel
import core, db

@asynccontextmanager
async def lifespan(app):
    db.init(); core.ensure_admin(); yield

app = FastAPI(title="Arbitrage Member Service", lifespan=lifespan)
HERE = os.path.dirname(__file__)

@app.exception_handler(core.ApiError)
async def api_error(_, e: core.ApiError):
    return JSONResponse({"ok": False, "code": e.code, "message": e.msg}, status_code=e.status)

def bearer(authorization: Optional[str] = Header(None)):
    return authorization[7:] if authorization and authorization.startswith("Bearer ") else None

def current_user(token=Depends(bearer)): return core.user_from_token(token)

def admin_user(u=Depends(current_user)):
    if u["role"] != "admin": raise core.ApiError("forbidden", "需要管理员权限", 403)
    return u

# ---------- 认证 ----------
class SmsReq(BaseModel): phone: str; purpose: str = "register"
class RegisterReq(BaseModel): phone: str; code: str; password: str; invite_code: str = ""; device_id: str
class LoginReq(BaseModel): phone: str; password: str; device_id: str
class ResetReq(BaseModel): phone: str; code: str; new_password: str

@app.post("/auth/sms/send")
def sms_send(r: SmsReq): core.send_code(r.phone, r.purpose); return {"ok": True}
@app.post("/auth/register")
def register(r: RegisterReq): return {"ok": True, **core.register(r.phone, r.code, r.password, r.invite_code, r.device_id)}
@app.post("/auth/login")
def login(r: LoginReq): return {"ok": True, **core.login(r.phone, r.password, r.device_id)}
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
    return {"ok": True, "users": [_row(r) for r in rows]}

@app.get("/admin/users/{uid}")
def a_user(uid: int, a=Depends(admin_user)):
    c = db.conn()
    if not c.execute("SELECT 1 FROM users WHERE id=?", (uid,)).fetchone(): raise core.ApiError("no_user", "用户不存在", 404)
    s = core.summary(uid)
    ledger = [_row(r) for r in c.execute("SELECT * FROM ledger WHERE user_id=? ORDER BY id DESC LIMIT 50", (uid,))]
    pays = [_row(r) for r in c.execute("SELECT * FROM payments WHERE user_id=? ORDER BY id DESC", (uid,))]
    invs = [_row(r) for r in c.execute("SELECT i.*, u.phone invitee_phone FROM invites i JOIN users u ON u.id=i.invitee_id WHERE inviter_id=? ORDER BY i.id DESC", (uid,))]
    devs = [_row(r) for r in c.execute("SELECT * FROM devices WHERE user_id=?", (uid,))]
    return {"ok": True, "id": uid, **s, "ledger": ledger, "payments": pays, "invites": invs, "devices": devs}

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
    one = lambda q, *p: c.execute(q, p).fetchone()[0]
    return {"ok": True, "users": one("SELECT COUNT(*) FROM users WHERE role='user'"),
            "members": one("SELECT COUNT(DISTINCT user_id) FROM grants WHERE source='purchase' AND expires_at>? AND quota_remaining>0", t),
            "revenue": one("SELECT COALESCE(SUM(amount),0) FROM payments"),
            "runs_today": one("SELECT COUNT(*) FROM ledger WHERE reason='run' AND created_at>?", t - t % 86400),
            "new_today": one("SELECT COUNT(*) FROM users WHERE created_at>?", t - 86400)}

@app.get("/admin/audit")
def a_audit(a=Depends(admin_user)):
    return {"ok": True, "items": [_row(r) for r in db.conn().execute("SELECT * FROM audit_log ORDER BY id DESC LIMIT 100")]}

@app.get("/admin")
def admin_page(): return FileResponse(os.path.join(HERE, "admin.html"))
@app.get("/health")
def health(): return {"ok": True}
