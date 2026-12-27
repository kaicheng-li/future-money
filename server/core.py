"""会员/额度核心业务逻辑。所有"能不能用、还剩几次"的判断只在这里发生。"""
import hashlib, hmac, os, re, secrets, time
import bcrypt
import db, cache

YEAR = 365 * 86400
PLAN_PRICE = float(os.environ.get("PLAN_PRICE", 500))
PLAN_QUOTA = int(os.environ.get("PLAN_QUOTA", 100))
INVITE_REWARD = int(os.environ.get("INVITE_REWARD", 5))
INVITE_MONTHLY_CAP = int(os.environ.get("INVITE_MONTHLY_CAP", 20))   # 每人每 30 天最多获得几次邀请奖励
MAX_DEVICES = int(os.environ.get("MAX_DEVICES", 2))
RESERVE_TIMEOUT = int(os.environ.get("RESERVE_TIMEOUT", 1800))        # 预扣超时自动退还(秒)
SMS_MODE = os.environ.get("SMS_MODE", "webhook")
SESSION_TTL = 30 * 86400
PHONE_RE = re.compile(r"^1\d{10}$")
EMAIL_RE = re.compile(r"^[A-Za-z0-9._%+\-]+@[A-Za-z0-9\-]+(\.[A-Za-z0-9\-]+)+$")

def normalize_account(value):
    value = (value or "").strip()
    return value.lower() if "@" in value else value

def valid_account(value):
    return bool(PHONE_RE.match(value or "") or EMAIL_RE.match(value or ""))

class ApiError(Exception):
    def __init__(self, code, msg, status=400):
        self.code, self.msg, self.status = code, msg, status

def now(): return int(time.time())
def _h(s): return hashlib.sha256(s.encode()).hexdigest()

# ---------------- 短信验证码 ----------------
def _deliver_sms(phone, code, purpose):
    if SMS_MODE == "webhook":      # 接入任意短信服务:把它封装成一个 HTTP 接口,地址放环境变量
        import httpx
        r = httpx.post(os.environ["SMS_WEBHOOK_URL"], json={"phone": phone, "code": code, "purpose": purpose}, timeout=10)
        r.raise_for_status(); return
    raise RuntimeError("unknown SMS_MODE")

def send_code(phone, purpose):
    if SMS_MODE != "webhook" or not os.environ.get("SMS_WEBHOOK_URL"):
        raise ApiError("sms_unconfigured", "短信服务未配置，请联系管理员", 503)
    if not PHONE_RE.match(phone): raise ApiError("bad_phone", "手机号格式不正确")
    if purpose not in ("register", "reset"): raise ApiError("bad_purpose", "参数错误")
    c = db.conn(); t = now()
    with db.tx() as c:
        exists = c.execute("SELECT 1 FROM users WHERE phone=?", (phone,)).fetchone()
        if purpose == "register" and exists: raise ApiError("phone_exists", "该手机号已注册,请直接登录")
        if purpose == "reset" and not exists: raise ApiError("no_user", "该手机号未注册")
        last = c.execute("SELECT MAX(created_at) m FROM sms_log WHERE phone=?", (phone,)).fetchone()["m"]
        if last and t - last < 60: raise ApiError("too_fast", "发送过于频繁,请 60 秒后再试", 429)
        day = c.execute("SELECT COUNT(*) n FROM sms_log WHERE phone=? AND created_at>?", (phone, t - 86400)).fetchone()["n"]
        if day >= 10: raise ApiError("sms_limit", "今日验证码次数已达上限", 429)
        code = f"{secrets.randbelow(10**6):06d}"
        c.execute("INSERT INTO sms_codes(phone,purpose,code_hash,expires_at,attempts,created_at) VALUES(?,?,?,?,0,?) ON CONFLICT (phone,purpose) DO UPDATE SET code_hash=EXCLUDED.code_hash, expires_at=EXCLUDED.expires_at, attempts=0, created_at=EXCLUDED.created_at", (phone, purpose, _h(code), t + 300, t))
        c.execute("INSERT INTO sms_log VALUES(?,?)", (phone, t))
    _deliver_sms(phone, code, purpose)

def check_code(c, phone, purpose, code):
    """在事务内校验;错误次数也要落库,所以失败时不能抛异常回滚——返回 bool。"""
    row = c.execute("SELECT * FROM sms_codes WHERE phone=? AND purpose=?", (phone, purpose)).fetchone()
    if not row or row["expires_at"] < now() or row["attempts"] >= 5: return False
    if not hmac.compare_digest(row["code_hash"], _h(code or "")):
        c.execute("UPDATE sms_codes SET attempts=attempts+1 WHERE phone=? AND purpose=?", (phone, purpose)); return False
    c.execute("DELETE FROM sms_codes WHERE phone=? AND purpose=?", (phone, purpose)); return True

# ---------------- 账号 ----------------
def _new_invite_code(c):
    alphabet = "ABCDEFGHJKMNPQRSTUVWXYZ23456789"
    while True:
        code = "".join(secrets.choice(alphabet) for _ in range(6))
        if not c.execute("SELECT 1 FROM users WHERE invite_code=?", (code,)).fetchone(): return code

def _hash_pw(pw): return bcrypt.hashpw(pw.encode(), bcrypt.gensalt()).decode()
def _check_pw(pw, h): return bcrypt.checkpw(pw.encode(), h.encode())

def _check_password_strength(pw):
    if not pw or len(pw) < 6 or len(pw) > 64: raise ApiError("weak_password", "密码长度需为 6~64 位")

ADMIN_CONSOLE_DEVICE = "admin-web"   # 管理后台不是客户端设备:不占用设备名额

def _touch_device(c, user_id, device_id, allow_new=True):
    t = now()
    if device_id == ADMIN_CONSOLE_DEVICE:
        user = c.execute("SELECT role FROM users WHERE id=?", (user_id,)).fetchone()
        if not user or user["role"] != "admin": raise ApiError("forbidden", "需要管理员权限", 403)
        return
    row = c.execute("SELECT 1 FROM devices WHERE user_id=? AND device_id=?", (user_id, device_id)).fetchone()
    if row: c.execute("UPDATE devices SET last_seen=? WHERE user_id=? AND device_id=?", (t, user_id, device_id)); return
    n = c.execute("SELECT COUNT(*) n FROM devices WHERE user_id=?", (user_id,)).fetchone()["n"]
    user = c.execute("SELECT role FROM users WHERE id=?", (user_id,)).fetchone()
    is_admin = user is not None and user["role"] == "admin"
    if not is_admin and n >= MAX_DEVICES: raise ApiError("device_limit", f"登录设备已达上限({MAX_DEVICES} 台),请联系管理员重置", 403)
    c.execute("INSERT INTO devices VALUES(?,?,?,?)", (user_id, device_id, t, t))

def _new_session(c, user_id, device_id):
    token = secrets.token_urlsafe(32); t = now()
    c.execute("INSERT INTO sessions VALUES(?,?,?,?,?)", (_h(token), user_id, device_id, t, t + SESSION_TTL))
    c.execute("UPDATE users SET last_login_at=? WHERE id=?", (t, user_id))
    return token

def register(email, password, invite_code, device_id):
    email = normalize_account(email)
    if not EMAIL_RE.match(email): raise ApiError("bad_email", "请输入有效的邮箱地址")
    _check_password_strength(password)
    if not device_id or len(device_id) > 128: raise ApiError("bad_device", "设备标识缺失")
    invite_code = (invite_code or "").strip().upper()
    with db.tx() as c:
        if c.execute("SELECT 1 FROM users WHERE phone=?", (email,)).fetchone(): raise ApiError("email_exists", "该邮箱已注册,请直接登录")
        inviter = None
        if invite_code:
            inviter = c.execute("SELECT * FROM users WHERE invite_code=? AND status='active'", (invite_code,)).fetchone()
            if not inviter: raise ApiError("bad_invite", "邀请码无效")
        device_seen = c.execute("SELECT 1 FROM devices WHERE device_id=?", (device_id,)).fetchone() is not None
        t = now()
        uid = db.insert_returning_id(c, "INSERT INTO users(phone,password_hash,invite_code,invited_by,created_at) VALUES(?,?,?,?,?)",
                        (email, _hash_pw(password), _new_invite_code(c), inviter["id"] if inviter else None, t))
        _touch_device(c, uid, device_id)
        reward_info = None
        if inviter:
            skip = None
            if device_seen: skip = "device_reused"               # 该设备已注册/登录过别的账号
            else:
                n = c.execute("SELECT COUNT(*) n FROM invites WHERE inviter_id=? AND rewarded=1 AND created_at>?",
                              (inviter["id"], t - 30 * 86400)).fetchone()["n"]
                if n >= INVITE_MONTHLY_CAP: skip = "monthly_cap"
            c.execute("INSERT INTO invites(inviter_id,invitee_id,rewarded,skip_reason,created_at) VALUES(?,?,?,?,?)",
                      (inviter["id"], uid, 0 if skip else 1, skip, t))
            if not skip:
                _sweep(c, inviter["id"])
                # 邀请人有有效会员:奖励与会员同到期;否则从今天起 1 年。无论有没有会员,立即可用。
                m = c.execute("SELECT MAX(expires_at) m FROM grants WHERE user_id=? AND source='purchase' AND expires_at>?",
                              (inviter["id"], t)).fetchone()["m"]
                _add_grant(c, inviter["id"], "invite_reward", INVITE_REWARD, m or t + YEAR, ref=f"invitee:{uid}")
        token = _new_session(c, uid, device_id)
    return {"token": token, "user_id": uid}

def login(account, password, device_id):
    if not device_id: raise ApiError("bad_device", "设备标识缺失")
    account = normalize_account(account)
    t = now()
    with db.tx() as c:
        u = c.execute("SELECT * FROM users WHERE phone=?", (account,)).fetchone()
        if not u: raise ApiError("bad_credentials", "账号或密码错误", 401)
        if u["locked_until"] > t: raise ApiError("locked", "尝试次数过多,请 15 分钟后再试", 429)
        if not _check_pw(password or "", u["password_hash"]):
            fc = u["fail_count"] + 1
            c.execute("UPDATE users SET fail_count=?, locked_until=? WHERE id=?", (0 if fc >= 5 else fc, t + 900 if fc >= 5 else 0, u["id"]))
            c.execute("COMMIT"); c.execute("BEGIN" if db.is_pg() else "BEGIN IMMEDIATE")
            raise ApiError("bad_credentials", "账号或密码错误", 401)
        if u["status"] != "active": raise ApiError("banned", "账号已被停用,请联系管理员", 403)
        c.execute("UPDATE users SET fail_count=0, locked_until=0 WHERE id=?", (u["id"],))
        _touch_device(c, u["id"], device_id)
        return {"token": _new_session(c, u["id"], device_id), "user_id": u["id"], "role": u["role"]}

def reset_password(phone, code, new_password):
    _check_password_strength(new_password)
    with db.tx() as c:
        if not check_code(c, phone, "reset", code):
            c.execute("COMMIT"); c.execute("BEGIN" if db.is_pg() else "BEGIN IMMEDIATE")
            raise ApiError("bad_code", "验证码错误或已过期")
        c.execute("UPDATE users SET password_hash=?, fail_count=0, locked_until=0 WHERE phone=?", (_hash_pw(new_password), phone))
        c.execute("DELETE FROM sessions WHERE user_id=(SELECT id FROM users WHERE phone=?)", (phone,))

def user_from_token(token):
    if not token: raise ApiError("unauthorized", "请先登录", 401)
    th = _h(token)
    cached = cache.get_json(f"sc:sess:{th}")
    if cached is not None:
        if cached.get("expires_at", 0) > now():
            if cached.get("status") != "active": raise ApiError("banned", "账号已被停用", 403)
            return cached
        cache.delete(f"sc:sess:{th}")
    c = db.conn()
    row = c.execute("SELECT u.* FROM sessions s JOIN users u ON u.id=s.user_id WHERE s.token_hash=? AND s.expires_at>?",
                    (th, now())).fetchone()
    if not row: raise ApiError("unauthorized", "登录已失效,请重新登录", 401)
    if row["status"] != "active": raise ApiError("banned", "账号已被停用", 403)
    user_dict = dict(row)
    cache.set_json(f"sc:sess:{th}", {k: user_dict[k] for k in ("id", "phone", "role", "status", "invite_code")}, ttl=60)
    # store expires_at for cached validation
    user_dict_cached = {k: user_dict[k] for k in ("id", "phone", "role", "status", "invite_code")}
    user_dict_cached["expires_at"] = now() + 60
    cache.set_json(f"sc:sess:{th}", user_dict_cached, ttl=60)
    return user_dict

def logout(token):
    th = _h(token)
    cache.delete(f"sc:sess:{th}")
    db.conn().execute("DELETE FROM sessions WHERE token_hash=?", (th,))

# ---------------- 额度 ----------------
def _add_grant(c, user_id, source, qty, expires_at, ref=None, start=None):
    t = start or now()
    gid = db.insert_returning_id(c, "INSERT INTO grants(user_id,source,quota_total,quota_remaining,start_at,expires_at) VALUES(?,?,?,?,?,?)",
                    (user_id, source, qty, qty, t, expires_at))
    c.execute("INSERT INTO ledger(user_id,grant_id,delta,reason,ref,created_at) VALUES(?,?,?,?,?,?)",
              (user_id, gid, qty, source if source != "purchase" else "purchase", ref, now()))
    return gid

def _sweep(c, user_id):
    """过期额度包清零并记流水;超时未决的预扣按已使用处理。"""
    t = now()
    for g in c.execute("SELECT * FROM grants WHERE user_id=? AND expires_at<=? AND quota_remaining>0 AND expired_logged=0", (user_id, t)).fetchall():
        c.execute("INSERT INTO ledger(user_id,grant_id,delta,reason,created_at) VALUES(?,?,?,?,?)",
                  (user_id, g["id"], -g["quota_remaining"], "expire", t))
        c.execute("UPDATE grants SET quota_remaining=0, expired_logged=1 WHERE id=?", (g["id"],))
    # 超时仍未确认/退还的预扣:视为已使用(不自动退还,防止用户屏蔽 commit 请求白嫖;崩溃造成的损失由管理员补发)
    c.execute("UPDATE runs SET state='committed' WHERE user_id=? AND state='reserved' AND created_at<?", (user_id, t - RESERVE_TIMEOUT))

def _refund_run(c, r):
    c.execute("UPDATE runs SET state='refunded' WHERE token=?", (r["token"],))
    c.execute("UPDATE grants SET quota_remaining=quota_remaining+1, expired_logged=0 WHERE id=?", (r["grant_id"],))
    c.execute("INSERT INTO ledger(user_id,grant_id,delta,reason,ref,created_at) VALUES(?,?,?,?,?,?)",
              (r["user_id"], r["grant_id"], 1, "refund", r["token"], now()))

def reserve(user_id):
    with db.tx() as c:
        _sweep(c, user_id)
        sql = "SELECT * FROM grants WHERE user_id=? AND quota_remaining>0 AND expires_at>? ORDER BY expires_at ASC, id ASC LIMIT 1"
        if db.is_pg():
            sql += " FOR UPDATE"
        g = c.execute(sql, (user_id, now())).fetchone()
        if not g: raise ApiError("no_quota", "剩余次数不足或会员已到期,请续费", 402)
        c.execute("UPDATE grants SET quota_remaining=quota_remaining-1 WHERE id=?", (g["id"],))
        token = secrets.token_urlsafe(18)
        c.execute("INSERT INTO runs VALUES(?,?,?,?,?)", (token, user_id, g["id"], "reserved", now()))
        c.execute("INSERT INTO ledger(user_id,grant_id,delta,reason,ref,created_at) VALUES(?,?,?,?,?,?)",
                  (user_id, g["id"], -1, "run", token, now()))
        return {"run_token": token, "remaining": _available(c, user_id)}

def finish_run(user_id, token, ok):
    with db.tx() as c:
        r = c.execute("SELECT * FROM runs WHERE token=? AND user_id=?", (token, user_id)).fetchone()
        if not r: raise ApiError("bad_token", "无效的运行凭证", 404)
        if r["state"] == "reserved":
            if ok: c.execute("UPDATE runs SET state='committed' WHERE token=?", (token,))
            else: _refund_run(c, r)
        return {"remaining": _available(c, user_id)}

def _available(c, user_id):
    return c.execute("SELECT COALESCE(SUM(quota_remaining),0) n FROM grants WHERE user_id=? AND expires_at>?", (user_id, now())).fetchone()["n"]

def summary(user_id):
    with db.tx() as c:
        _sweep(c, user_id)
        u = c.execute("SELECT * FROM users WHERE id=?", (user_id,)).fetchone(); t = now()
        gs = c.execute("SELECT * FROM grants WHERE user_id=? AND quota_remaining>0 AND expires_at>? ORDER BY expires_at", (user_id, t)).fetchall()
        member = c.execute("SELECT MAX(expires_at) m FROM grants WHERE user_id=? AND source='purchase' AND expires_at>?", (user_id, t)).fetchone()["m"]
        inv = c.execute("SELECT COUNT(*) n, COALESCE(SUM(rewarded),0) r FROM invites WHERE inviter_id=?", (user_id,)).fetchone()
        return {
            "phone": u["phone"], "email": u["phone"] if "@" in u["phone"] else "", "role": u["role"], "invite_code": u["invite_code"],
            "remaining": sum(g["quota_remaining"] for g in gs),
            "earliest_expiry": gs[0]["expires_at"] if gs else None,
            "member_expires_at": member, "is_member": member is not None,
            "invited_count": inv["n"], "reward_count": inv["r"], "reward_per_invite": INVITE_REWARD,
            "grants": [{"source": g["source"], "remaining": g["quota_remaining"], "expires_at": g["expires_at"]} for g in gs],
            "price": PLAN_PRICE, "plan_quota": PLAN_QUOTA, "server_time": t,
            "payment_hint": os.environ.get("PAYMENT_HINT", f"请联系管理员转账 ¥{PLAN_PRICE:g} 开通会员(支付后由管理员确认,约 1 个工作日内到账)"),
        }

# ---------------- 管理员 ----------------
def _audit(c, admin_id, action, target, detail):
    c.execute("INSERT INTO audit_log(admin_id,action,target_user,detail,created_at) VALUES(?,?,?,?,?)", (admin_id, action, target, detail, now()))

def admin_payment(admin_id, user_id, amount, note):
    """人工收费确认:新增 100 次,并把该用户未过期的购买/奖励额度有效期统一重置为 今天+1 年。"""
    if amount is None or amount <= 0: raise ApiError("bad_amount", "金额必须大于 0")
    with db.tx() as c:
        if not c.execute("SELECT 1 FROM users WHERE id=?", (user_id,)).fetchone(): raise ApiError("no_user", "用户不存在", 404)
        _sweep(c, user_id); t = now(); exp = t + YEAR
        c.execute("UPDATE grants SET expires_at=? WHERE user_id=? AND source IN('purchase','invite_reward') AND expires_at>? AND expires_at<?",
                  (exp, user_id, t, exp))
        gid = _add_grant(c, user_id, "purchase", PLAN_QUOTA, exp, ref=note)
        c.execute("INSERT INTO payments(user_id,amount,note,admin_id,grant_id,created_at) VALUES(?,?,?,?,?,?)", (user_id, amount, note, admin_id, gid, t))
        _audit(c, admin_id, "payment", user_id, f"amount={amount} note={note}")
    return summary(user_id)

def admin_grant(admin_id, user_id, quota, days, source, reason):
    if source not in ("trial", "admin_grant"): raise ApiError("bad_source", "类型错误")
    if not (1 <= quota <= 1000) or not (1 <= days <= 3650): raise ApiError("bad_range", "次数 1~1000,天数 1~3650")
    with db.tx() as c:
        if not c.execute("SELECT 1 FROM users WHERE id=?", (user_id,)).fetchone(): raise ApiError("no_user", "用户不存在", 404)
        _add_grant(c, user_id, source, quota, now() + days * 86400, ref=reason)
        _audit(c, admin_id, f"grant:{source}", user_id, f"quota={quota} days={days} reason={reason}")
    return summary(user_id)

def admin_set_status(admin_id, user_id, status):
    if status not in ("active", "banned"): raise ApiError("bad_status", "状态错误")
    with db.tx() as c:
        c.execute("UPDATE users SET status=? WHERE id=?", (status, user_id))
        if status == "banned": c.execute("DELETE FROM sessions WHERE user_id=?", (user_id,))
        _audit(c, admin_id, f"status:{status}", user_id, "")

def admin_reset_devices(admin_id, user_id):
    with db.tx() as c:
        c.execute("DELETE FROM devices WHERE user_id=?", (user_id,)); c.execute("DELETE FROM sessions WHERE user_id=?", (user_id,))
        _audit(c, admin_id, "reset_devices", user_id, "")

def ensure_admin():
    phone, pw = os.environ.get("ADMIN_EMAIL") or os.environ.get("ADMIN_PHONE"), os.environ.get("ADMIN_PASSWORD")
    if not phone or not pw:
        print("[WARN] 未设置 ADMIN_EMAIL / ADMIN_PHONE / ADMIN_PASSWORD,不会创建管理员账号"); return
    phone = normalize_account(phone)
    with db.tx() as c:
        u = c.execute("SELECT * FROM users WHERE phone=?", (phone,)).fetchone()
        if u: c.execute("UPDATE users SET role='admin', password_hash=? WHERE id=?", (_hash_pw(pw), u["id"]))
        else: c.execute("INSERT INTO users(phone,password_hash,invite_code,role,created_at) VALUES(?,?,?,?,?)", (phone, _hash_pw(pw), _new_invite_code(c), "admin", now()))
