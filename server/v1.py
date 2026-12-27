"""V1 report registry and entitlements. Prices are deployment configuration."""
import hashlib
import os
import secrets
from contextlib import nullcontext
from datetime import datetime, timezone, timedelta
import db
import core

SCHEMA_SQLITE = """
CREATE TABLE IF NOT EXISTS v1_reports(
 id TEXT PRIMARY KEY, user_id INTEGER NOT NULL, payload TEXT NOT NULL,
 hash TEXT NOT NULL, engine TEXT NOT NULL, created_at INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS v1_entitlements(
 id INTEGER PRIMARY KEY, user_id INTEGER NOT NULL, plan TEXT NOT NULL,
 reports INTEGER NOT NULL, expires_at INTEGER NOT NULL, order_id TEXT UNIQUE);
CREATE TABLE IF NOT EXISTS v1_runs(
 token TEXT PRIMARY KEY, user_id INTEGER NOT NULL, kind TEXT NOT NULL,
 entitlement_id INTEGER, state TEXT NOT NULL, period TEXT NOT NULL, created_at INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS v1_orders(
 id TEXT PRIMARY KEY, user_id INTEGER NOT NULL, plan TEXT NOT NULL,
 amount INTEGER NOT NULL, state TEXT NOT NULL, provider_ref TEXT UNIQUE,
 created_at INTEGER NOT NULL);
"""

SCHEMA_PG = """
CREATE TABLE IF NOT EXISTS v1_reports(
 id TEXT PRIMARY KEY, user_id BIGINT NOT NULL, payload TEXT NOT NULL,
 hash TEXT NOT NULL, engine TEXT NOT NULL, created_at BIGINT NOT NULL);
CREATE INDEX IF NOT EXISTS ix_v1_reports_user ON v1_reports(user_id, created_at DESC);
CREATE TABLE IF NOT EXISTS v1_entitlements(
 id BIGSERIAL PRIMARY KEY, user_id BIGINT NOT NULL, plan TEXT NOT NULL,
 reports INTEGER NOT NULL, expires_at BIGINT NOT NULL, order_id TEXT UNIQUE);
CREATE INDEX IF NOT EXISTS ix_v1_entitlements_user ON v1_entitlements(user_id, expires_at);
CREATE TABLE IF NOT EXISTS v1_runs(
 token TEXT PRIMARY KEY, user_id BIGINT NOT NULL, kind TEXT NOT NULL,
 entitlement_id BIGINT, state TEXT NOT NULL, period TEXT NOT NULL, created_at BIGINT NOT NULL);
CREATE INDEX IF NOT EXISTS ix_v1_runs_user_period ON v1_runs(user_id, kind, period);
CREATE TABLE IF NOT EXISTS v1_orders(
 id TEXT PRIMARY KEY, user_id BIGINT NOT NULL, plan TEXT NOT NULL,
 amount INTEGER NOT NULL, state TEXT NOT NULL, provider_ref TEXT UNIQUE,
 created_at BIGINT NOT NULL);
"""

def init(): db.conn().executescript(SCHEMA_PG if db.is_pg() else SCHEMA_SQLITE)

def plans():
    # Integer fen; an unset price disables checkout rather than choosing a price.
    return {p: {"price_fen": int(os.getenv(f"V1_PRICE_{p.upper()}", "0")),
                "reports": n, "days": days}
            for p, n, days in [("single", 1, 365), ("personal", 30, 365), ("professional", -1, 365)]}

def period(): return datetime.now(timezone(timedelta(hours=8))).strftime("%Y-%m")

def access(user_id):
    user = db.conn().execute("SELECT role FROM users WHERE id=?", (user_id,)).fetchone()
    is_admin = user is not None and user["role"] == "admin"
    rows = db.conn().execute("SELECT * FROM v1_entitlements WHERE user_id=? ORDER BY expires_at,id", (user_id,)).fetchall()
    active = [r for r in rows if r["expires_at"] > core.now()]
    paid = [r for r in active if r["plan"] != "trial"]
    trials = [r for r in active if r["plan"] == "trial"]
    return {
        "remaining": -1 if is_admin or any(r["reports"] < 0 for r in active) else sum(r["reports"] for r in active),
        "expires_at": 0 if is_admin else max((r["expires_at"] for r in active), default=0),
        "access_kind": "admin" if is_admin else "paid" if paid else "trial" if trials else "free",
        "unlimited_basic": is_admin or bool(active),
        "trial_remaining": sum(r["reports"] for r in trials),
        "trial_expires_at": max((r["expires_at"] for r in trials), default=0),
        "entitlements": [{**dict(r), "active": r["expires_at"] > core.now()} for r in rows],
    }

def _check_trial_range(reports, days):
    if not (reports == -1 or 1 <= reports <= 100) or not (1 <= days <= 90):
        raise core.ApiError("bad_range", "试用报告份数为1–100（-1表示不限），有效期为1–90天")

def grant_trial(admin_id, user_id, reports, days, reason, request_id=""):
    _check_trial_range(reports, days)
    ref = "trial:" + (request_id or secrets.token_hex(16))
    if len(ref) > 150: raise core.ApiError("bad_request_id", "请求标识过长")
    with db.tx() as c:
        if not c.execute("SELECT 1 FROM users WHERE id=?", (user_id,)).fetchone():
            raise core.ApiError("no_user", "用户不存在", 404)
        previous = c.execute("SELECT user_id FROM v1_entitlements WHERE order_id=?", (ref,)).fetchone()
        if previous and previous["user_id"] != user_id:
            raise core.ApiError("conflict", "请求标识已用于其他用户", 409)
        if not previous:
            expiry = core.now() + days * 86400
            c.execute("INSERT INTO v1_entitlements(user_id,plan,reports,expires_at,order_id) VALUES(?,?,?,?,?)",
                      (user_id, "trial", reports, expiry, ref))
            core._audit(c, admin_id, "v1_trial_grant", user_id, f"reports={reports} days={days} reason={reason}")
    return access(user_id)

def create_trial_user(admin_id, phone, password, reports, days, reason, request_id=""):
    """Create a trial account directly (no SMS) and grant its trial entitlement atomically."""
    if not core.PHONE_RE.match(phone or ""): raise core.ApiError("bad_phone", "手机号格式不正确")
    core._check_password_strength(password)
    _check_trial_range(reports, days)
    ref = "trial:" + (request_id or secrets.token_hex(16))
    if len(ref) > 150: raise core.ApiError("bad_request_id", "请求标识过长")
    with db.tx() as c:
        previous = c.execute("SELECT user_id FROM v1_entitlements WHERE order_id=?", (ref,)).fetchone()
        if previous:
            user = c.execute("SELECT id,phone FROM users WHERE id=?", (previous["user_id"],)).fetchone()
            if not user: raise core.ApiError("conflict", "请求标识已失效", 409)
            if user["phone"] != phone: raise core.ApiError("conflict", "请求标识已用于其他用户", 409)
            return {"user_id": user["id"], "phone": user["phone"], **access(user["id"])}
        if c.execute("SELECT 1 FROM users WHERE phone=?", (phone,)).fetchone():
            raise core.ApiError("phone_exists", "该手机号已注册", 409)
        uid = db.insert_returning_id(c, "INSERT INTO users(phone,password_hash,invite_code,role,created_at) VALUES(?,?,?,'user',?)",
                        (phone, core._hash_pw(password), core._new_invite_code(c), core.now()))
        c.execute("INSERT INTO v1_entitlements(user_id,plan,reports,expires_at,order_id) VALUES(?,?,?,?,?)",
                  (uid, "trial", reports, core.now() + days * 86400, ref))
        core._audit(c, admin_id, "v1_trial_user_create", uid, f"phone={phone} reports={reports} days={days} reason={reason}")
    return {"user_id": uid, "phone": phone, **access(uid)}

def revoke_trial(admin_id, entitlement_id, reason):
    with db.tx() as c:
        row = c.execute("SELECT * FROM v1_entitlements WHERE id=?", (entitlement_id,)).fetchone()
        if not row: raise core.ApiError("no_entitlement", "额度包不存在", 404)
        if row["plan"] != "trial": raise core.ApiError("not_trial", "此入口仅回收试用，付费订单请走退款确认")
        if row["expires_at"] > core.now():
            c.execute("UPDATE v1_entitlements SET reports=0,expires_at=? WHERE id=?", (core.now(), entitlement_id))
            core._audit(c, admin_id, "v1_trial_revoke", row["user_id"], f"entitlement={entitlement_id} reason={reason}")
    return access(row["user_id"])

def reserve(uid, kind, token=None):
    if kind not in ("basic", "report"): raise core.ApiError("bad_kind", "无效运行类型")
    with db.tx() as c:
        if token:
            previous = c.execute("SELECT * FROM v1_runs WHERE token=?", (token,)).fetchone()
            if previous:
                if previous["user_id"] != uid or previous["kind"] != kind or previous["state"] != "reserved":
                    raise core.ApiError("bad_token", "任务额度凭证状态不符", 409)
                return {"run_token": token}
        user = c.execute("SELECT role FROM users WHERE id=?", (uid,)).fetchone()
        is_admin = user is not None and user["role"] == "admin"
        sql = "SELECT * FROM v1_entitlements WHERE user_id=? AND expires_at>? ORDER BY expires_at,id"
        if db.is_pg():
            sql += " FOR UPDATE"
        paid = c.execute(sql, (uid, core.now())).fetchall()
        g = next((g for g in paid if g["reports"] != 0), None)
        if kind == "report" and not is_admin and not g: raise core.ApiError("no_quota", "完整体检需要单份报告或个人/专业套餐", 402)
        if kind == "basic" and not is_admin and not paid:
            used = c.execute("SELECT COUNT(*) AS n FROM v1_runs WHERE user_id=? AND kind='basic' AND period=? AND state!='refunded'", (uid, period())).fetchone()["n"]
            if used >= 3: raise core.ApiError("no_quota", "本月3次免费基础回测已用完", 402)
        gid = g["id"] if not is_admin and g and kind == "report" else None
        if gid and g["reports"] > 0: c.execute("UPDATE v1_entitlements SET reports=reports-1 WHERE id=?", (gid,))
        token = token or secrets.token_urlsafe(24)
        c.execute("INSERT INTO v1_runs VALUES(?,?,?,?,?,?,?)", (token, uid, kind, gid, "reserved", period(), core.now()))
        return {"run_token": token}

def finish(uid, token, ok, connection=None):
    with (nullcontext(connection) if connection is not None else db.tx()) as c:
        run = c.execute("SELECT * FROM v1_runs WHERE token=? AND user_id=?", (token, uid)).fetchone()
        if not run: raise core.ApiError("bad_token", "运行凭证不存在", 404)
        if run["state"] == "reserved":
            c.execute("UPDATE v1_runs SET state=? WHERE token=?", ("committed" if ok else "refunded", token))
            if not ok and run["entitlement_id"]:
                c.execute("UPDATE v1_entitlements SET reports=reports+1 WHERE id=? AND reports>=0", (run["entitlement_id"],))
    return {"ok": True}

def register(uid, report_id, payload, engine, token, connection=None):
    digest = hashlib.sha256(payload.encode("utf-8")).hexdigest()
    with (nullcontext(connection) if connection is not None else db.tx()) as c:
        old = c.execute("SELECT * FROM v1_reports WHERE id=?", (report_id,)).fetchone()
        if old:
            if old["user_id"] != uid or old["hash"] != digest: raise core.ApiError("conflict", "编号已经登记其他内容", 409)
            return {"id": report_id, "hash": digest}
        run = c.execute("SELECT * FROM v1_runs WHERE token=? AND user_id=? AND kind='report' AND state='reserved'", (token, uid)).fetchone()
        if not run: raise core.ApiError("bad_token", "需要有效的报告额度预扣凭证", 403)
        if len(payload) > 5_000_000: raise core.ApiError("too_large", "报告超过5MB")
        c.execute("INSERT INTO v1_reports VALUES(?,?,?,?,?,?)", (report_id, uid, payload, digest, engine, core.now()))
        c.execute("UPDATE v1_runs SET state='committed' WHERE token=?", (token,))
    return {"id": report_id, "hash": digest}

def create_order(uid, plan):
    spec = plans().get(plan)
    if not spec or spec["price_fen"] <= 0: raise core.ApiError("unconfigured", "该套餐尚未配置售价", 503)
    oid = "SO-" + secrets.token_hex(12)
    with db.tx() as c:
        c.execute("INSERT INTO v1_orders VALUES(?,?,?,?,?,?,?)", (oid, uid, plan, spec["price_fen"], "pending", None, core.now()))
    return {"id": oid, "amount_fen": spec["price_fen"], "state": "pending"}

def settle_order(oid, amount_fen, provider_ref):
    with db.tx() as c:
        order = c.execute("SELECT * FROM v1_orders WHERE id=?", (oid,)).fetchone()
        if not order: raise core.ApiError("no_order", "订单不存在", 404)
        if amount_fen != order["amount"]: raise core.ApiError("amount_mismatch", "支付金额不一致")
        if order["state"] == "paid": return {"state": "paid"}
        if order["state"] != "pending": raise core.ApiError("bad_state", "订单不能开通", 409)
        spec = plans()[order["plan"]]
        c.execute("INSERT INTO v1_entitlements(user_id,plan,reports,expires_at,order_id) VALUES(?,?,?,?,?)", (order["user_id"], order["plan"], spec["reports"], core.now()+spec["days"]*86400, oid))
        c.execute("UPDATE v1_orders SET state='paid',provider_ref=? WHERE id=?", (provider_ref, oid))
    return {"state": "paid"}

def refund_order(oid):
    # Called only after an administrator confirms the provider refund.
    with db.tx() as c:
        order = c.execute("SELECT * FROM v1_orders WHERE id=?", (oid,)).fetchone()
        if not order: raise core.ApiError("no_order", "订单不存在", 404)
        if order["state"] == "refunded": return {"state": "refunded"}
        if order["state"] != "paid": raise core.ApiError("bad_state", "订单未付款", 409)
        c.execute("UPDATE v1_entitlements SET reports=0,expires_at=? WHERE order_id=?", (core.now(), oid))
        c.execute("UPDATE v1_orders SET state='refunded' WHERE id=?", (oid,))
    return {"state": "refunded"}
