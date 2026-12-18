"""运行: python3 test_rules.py   (使用临时数据库,不影响正式数据)"""
import os, tempfile, time
os.environ["MEMBER_DB"] = os.path.join(tempfile.mkdtemp(), "t.db")
os.environ.update(ADMIN_PHONE="13900000000", ADMIN_PASSWORD="adminpass", SMS_MODE="dev", DEV_CODE="123456")
from fastapi.testclient import TestClient
import core, db, main

def H(tok): return {"Authorization": f"Bearer {tok}"}
n = {"i": 0}
def reg(c, phone, dev, invite=""):
    c.post("/auth/sms/send", json={"phone": phone, "purpose": "register"})
    db.conn().execute("DELETE FROM sms_log")             # 测试里绕过 60 秒限流
    r = c.post("/auth/register", json={"phone": phone, "code": "123456", "password": "secret1", "invite_code": invite, "device_id": dev})
    assert r.status_code == 200, r.text; return r.json()

with TestClient(main.app) as c:
    adm = c.post("/auth/login", json={"phone": "13900000000", "password": "adminpass", "device_id": "adm"}).json()["token"]
    A = H(adm)

    # 1) 未付费新用户:0 次
    a = reg(c, "13800000001", "dev-a"); ta = H(a["token"])
    me = c.get("/me", headers=ta).json(); assert me["remaining"] == 0 and not me["is_member"], me
    assert c.post("/quota/reserve", headers=ta).status_code == 402
    print("✓ 未付费无额度")

    # 2) 人工收费 → 100 次,有效期 1 年
    uid_a = a["user_id"]
    r = c.post(f"/admin/users/{uid_a}/payment", headers=A, json={"amount": 500, "note": "微信转账"}).json()
    assert r["remaining"] == 100 and abs(r["member_expires_at"] - core.now() - core.YEAR) < 5, r
    print("✓ 付费 500 → 100 次 / 365 天")

    # 3) 计次:预扣-提交 / 预扣-退还
    t1 = c.post("/quota/reserve", headers=ta).json(); assert t1["remaining"] == 99
    assert c.post("/quota/commit", headers=ta, json={"run_token": t1["run_token"]}).json()["remaining"] == 99
    t2 = c.post("/quota/reserve", headers=ta).json(); assert t2["remaining"] == 98
    assert c.post("/quota/refund", headers=ta, json={"run_token": t2["run_token"]}).json()["remaining"] == 99
    assert c.post("/quota/refund", headers=ta, json={"run_token": t2["run_token"]}).json()["remaining"] == 99   # 重复退还不多加
    print("✓ 预扣/确认/退还,重复退还幂等")

    # 4) 邀请:B 用 A 的邀请码注册 → A +5,立即到账
    code_a = me["invite_code"]
    b = reg(c, "13800000002", "dev-b", invite=code_a)
    assert c.get("/me", headers=ta).json()["remaining"] == 104
    print("✓ 邀请成功 A +5 (99→104)")

    # 5) 邀请人没有会员 → 也立即有 5 次,有效期从今天起 1 年
    tb = H(b["token"]); mb = c.get("/me", headers=tb).json()
    assert mb["remaining"] == 0
    cc = reg(c, "13800000003", "dev-c", invite=mb["invite_code"])
    mb = c.get("/me", headers=tb).json()
    assert mb["remaining"] == 5 and not mb["is_member"], mb
    assert abs(mb["earliest_expiry"] - core.now() - core.YEAR) < 5
    assert c.post("/quota/reserve", headers=tb).status_code == 200
    print("✓ 无会员邀请人:+5 立即可用")

    # 6) 同设备重复注册不给奖励;邀请码无效报错;已注册手机号拒绝
    reg(c, "13800000004", "dev-c", invite=code_a)       # dev-c 已被 C 使用
    assert c.get("/me", headers=ta).json()["remaining"] == 104
    c.post("/auth/sms/send", json={"phone": "13800000005", "purpose": "register"})
    r = c.post("/auth/register", json={"phone": "13800000005", "code": "123456", "password": "secret1", "invite_code": "ZZZZZZ", "device_id": "dev-x"})
    assert r.json()["code"] == "bad_invite"
    print("✓ 同设备不重复奖励 / 无效邀请码")

    # 7) 续费重置:把 A 的有效期人为缩短,再续费 → 全部重置为 今天+1年,次数并入
    db.conn().execute("UPDATE grants SET expires_at=? WHERE user_id=? AND source IN('purchase','invite_reward')", (core.now() + 86400 * 10, uid_a))
    r = c.post(f"/admin/users/{uid_a}/payment", headers=A, json={"amount": 500, "note": "续费"}).json()
    assert r["remaining"] == 204, r
    assert all(abs(g["expires_at"] - core.now() - core.YEAR) < 5 for g in r["grants"]), r["grants"]
    print("✓ 续费:剩余并入 204 次,所有有效期重置为今天+1年")

    # 8) 到期归零
    db.conn().execute("UPDATE grants SET expires_at=? WHERE user_id=?", (core.now() - 5, uid_a))
    me = c.get("/me", headers=ta).json(); assert me["remaining"] == 0 and not me["is_member"]
    assert c.post("/quota/reserve", headers=ta).status_code == 402
    assert db.conn().execute("SELECT COUNT(*) FROM ledger WHERE user_id=? AND reason='expire'", (uid_a,)).fetchone()[0] >= 1
    print("✓ 到期:剩余次数归 0,并记 expire 流水")

    # 9) 管理员发试用
    r = c.post(f"/admin/users/{uid_a}/grant", headers=A, json={"quota": 3, "days": 7, "source": "trial", "reason": "试用"}).json()
    assert r["remaining"] == 3 and not r["is_member"]
    assert c.post("/quota/reserve", headers=ta).status_code == 200
    assert c.get("/admin/users", headers=ta).status_code == 403          # 普通用户进不了后台
    print("✓ 管理员发试用 3 次/7 天;普通用户无后台权限")

    # 10) 安全:密码错 5 次锁定;设备上限;验证码错误
    for _ in range(5): c.post("/auth/login", json={"phone": "13800000002", "password": "bad", "device_id": "dev-b"})
    assert c.post("/auth/login", json={"phone": "13800000002", "password": "secret1", "device_id": "dev-b"}).json()["code"] == "locked"
    db.conn().execute("UPDATE users SET locked_until=0")
    assert c.post("/auth/login", json={"phone": "13800000001", "password": "secret1", "device_id": "dev-a2"}).status_code == 200
    assert c.post("/auth/login", json={"phone": "13800000001", "password": "secret1", "device_id": "dev-a3"}).json()["code"] == "device_limit"
    c.post("/auth/sms/send", json={"phone": "13800000099", "purpose": "register"})
    for _ in range(5): c.post("/auth/register", json={"phone": "13800000099", "code": "000000", "password": "secret1", "device_id": "z"})
    assert c.post("/auth/register", json={"phone": "13800000099", "code": "123456", "password": "secret1", "device_id": "z"}).json()["code"] == "bad_code"
    print("✓ 登录锁定 / 设备上限 / 验证码错 5 次作废")

    print(c.get("/admin/stats", headers=A).json())
print("ALL PASSED")
