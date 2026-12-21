import os, sqlite3, threading

DB_PATH = os.environ.get("MEMBER_DB", os.path.join(os.path.dirname(__file__), "member.db"))
_local = threading.local()

SCHEMA = """
CREATE TABLE IF NOT EXISTS users(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  phone TEXT UNIQUE NOT NULL,
  password_hash TEXT NOT NULL,
  invite_code TEXT UNIQUE NOT NULL,
  invited_by INTEGER REFERENCES users(id),
  role TEXT NOT NULL DEFAULT 'user',
  status TEXT NOT NULL DEFAULT 'active',
  fail_count INTEGER NOT NULL DEFAULT 0,
  locked_until INTEGER NOT NULL DEFAULT 0,
  created_at INTEGER NOT NULL,
  last_login_at INTEGER
);
-- 额度包:每次 购买/奖励/试用/管理员赠送 = 一行。消耗时优先用最早到期的。
CREATE TABLE IF NOT EXISTS grants(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  user_id INTEGER NOT NULL REFERENCES users(id),
  source TEXT NOT NULL,              -- purchase | invite_reward | trial | admin_grant
  quota_total INTEGER NOT NULL,
  quota_remaining INTEGER NOT NULL,
  start_at INTEGER NOT NULL,
  expires_at INTEGER NOT NULL,
  expired_logged INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS ix_grants_user ON grants(user_id);
-- 额度流水:只增不改,对账依据
CREATE TABLE IF NOT EXISTS ledger(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  user_id INTEGER NOT NULL,
  grant_id INTEGER,
  delta INTEGER NOT NULL,
  reason TEXT NOT NULL,              -- purchase|run|refund|invite_reward|trial|admin_grant|admin_adjust|expire
  ref TEXT,
  created_at INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS ix_ledger_user ON ledger(user_id);
-- 人工收费记录(会员费流水)
CREATE TABLE IF NOT EXISTS payments(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  user_id INTEGER NOT NULL,
  amount REAL NOT NULL,
  note TEXT,
  admin_id INTEGER NOT NULL,
  grant_id INTEGER,
  created_at INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS invites(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  inviter_id INTEGER NOT NULL,
  invitee_id INTEGER UNIQUE NOT NULL,
  rewarded INTEGER NOT NULL DEFAULT 0,
  skip_reason TEXT,
  created_at INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS sms_codes(
  phone TEXT NOT NULL, purpose TEXT NOT NULL,
  code_hash TEXT NOT NULL, expires_at INTEGER NOT NULL,
  attempts INTEGER NOT NULL DEFAULT 0, created_at INTEGER NOT NULL,
  PRIMARY KEY(phone, purpose)
);
CREATE TABLE IF NOT EXISTS sms_log(phone TEXT NOT NULL, created_at INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS sessions(
  token_hash TEXT PRIMARY KEY, user_id INTEGER NOT NULL,
  device_id TEXT NOT NULL, created_at INTEGER NOT NULL, expires_at INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS devices(
  user_id INTEGER NOT NULL, device_id TEXT NOT NULL,
  first_seen INTEGER NOT NULL, last_seen INTEGER NOT NULL,
  PRIMARY KEY(user_id, device_id)
);
CREATE TABLE IF NOT EXISTS runs(
  token TEXT PRIMARY KEY, user_id INTEGER NOT NULL, grant_id INTEGER NOT NULL,
  state TEXT NOT NULL,               -- reserved | committed | refunded
  created_at INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS audit_log(
  id INTEGER PRIMARY KEY AUTOINCREMENT, admin_id INTEGER NOT NULL,
  action TEXT NOT NULL, target_user INTEGER, detail TEXT, created_at INTEGER NOT NULL
);
"""

def conn():
    c = getattr(_local, "c", None)
    if c is None:
        c = sqlite3.connect(DB_PATH, timeout=30, isolation_level=None)  # 手动事务
        c.row_factory = sqlite3.Row
        c.execute("PRAGMA journal_mode=WAL"); c.execute("PRAGMA foreign_keys=ON")
        _local.c = c
    return c

def init():
    conn().executescript(SCHEMA)

def close():
    c = getattr(_local, "c", None)
    if c is not None:
        c.close()
        del _local.c

class tx:
    """BEGIN IMMEDIATE 事务,保证扣额度等操作原子。"""
    def __enter__(self):
        self.c = conn(); self.c.execute("BEGIN IMMEDIATE"); return self.c
    def __exit__(self, et, ev, tb):
        self.c.execute("ROLLBACK" if et else "COMMIT"); return False
