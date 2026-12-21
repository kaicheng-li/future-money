"""Durable task queue shared by API processes and independent compute workers."""
import json
import secrets
import time

import db

LEASE_SECONDS = 120
SCHEMA = """
CREATE TABLE IF NOT EXISTS workbench_jobs(
 id TEXT PRIMARY KEY, user_id INTEGER NOT NULL REFERENCES users(id),
 params TEXT NOT NULL, stage TEXT NOT NULL, computed TEXT, result TEXT, error TEXT,
 created_at REAL NOT NULL, updated_at REAL NOT NULL,
 worker_id TEXT, lease_until REAL NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS ix_workbench_jobs_user ON workbench_jobs(user_id,created_at);
"""


class LeaseLost(Exception):
    pass


def encode(value):
    return json.dumps(value, ensure_ascii=False, allow_nan=False)


def init():
    db.conn().executescript(SCHEMA)
    with db.tx() as connection:
        columns = {row["name"] for row in connection.execute("PRAGMA table_info(workbench_jobs)")}
        if "worker_id" not in columns:
            connection.execute("ALTER TABLE workbench_jobs ADD COLUMN worker_id TEXT")
        if "lease_until" not in columns:
            connection.execute("ALTER TABLE workbench_jobs ADD COLUMN lease_until REAL NOT NULL DEFAULT 0")
        connection.execute("CREATE INDEX IF NOT EXISTS ix_workbench_jobs_pending ON workbench_jobs(lease_until,created_at) WHERE stage NOT IN ('done','failed')")


def submit(uid, params):
    jid = secrets.token_hex(16)
    now = time.time()
    db.conn().execute("INSERT INTO workbench_jobs(id,user_id,params,stage,created_at,updated_at) VALUES(?,?,?,'queued',?,?)",
                      (jid, uid, encode(params), now, now))
    return jid


def claim(worker_id):
    now = time.time()
    with db.tx() as connection:
        row = connection.execute("SELECT * FROM workbench_jobs WHERE stage NOT IN ('done','failed') AND (worker_id IS NULL OR lease_until<?) ORDER BY created_at LIMIT 1", (now,)).fetchone()
        if not row:
            return None
        connection.execute("UPDATE workbench_jobs SET worker_id=?,lease_until=?,updated_at=? WHERE id=?", (worker_id, now+LEASE_SECONDS, now, row["id"]))
        return dict(row)


def renew(jid, worker_id):
    now = time.time()
    return db.conn().execute("UPDATE workbench_jobs SET lease_until=? WHERE id=? AND worker_id=? AND lease_until>? AND stage NOT IN ('done','failed')",
                             (now+LEASE_SECONDS, jid, worker_id, now)).rowcount == 1


def release_owners(owners):
    if not owners:
        return
    connection = db.conn()
    connection.execute("PRAGMA busy_timeout=1000")
    placeholders = ",".join("?" for _ in owners)
    connection.execute(f"UPDATE workbench_jobs SET worker_id=NULL,lease_until=0 WHERE worker_id IN ({placeholders}) AND stage NOT IN ('done','failed')", owners)


def require_owner(connection, jid, worker_id):
    row = connection.execute("SELECT worker_id,lease_until FROM workbench_jobs WHERE id=?", (jid,)).fetchone()
    if not row or row["worker_id"] != worker_id or row["lease_until"] <= time.time():
        raise LeaseLost(jid)


def get(uid, jid):
    row = db.conn().execute("SELECT * FROM workbench_jobs WHERE id=? AND user_id=?", (jid, uid)).fetchone()
    return dict(row) if row else None


def update(jid, stage, worker_id, *, computed=None):
    now = time.time()
    count = db.conn().execute("UPDATE workbench_jobs SET stage=?,computed=COALESCE(?,computed),error=NULL,updated_at=? WHERE id=? AND worker_id=? AND lease_until>?",
                             (stage, encode(computed) if computed is not None else None, now, jid, worker_id, now)).rowcount
    if count != 1:
        raise LeaseLost(jid)


def complete(connection, jid, result, worker_id):
    require_owner(connection, jid, worker_id)
    connection.execute("UPDATE workbench_jobs SET stage='done',computed=NULL,result=?,error=NULL,worker_id=NULL,lease_until=0,updated_at=? WHERE id=?",
                       (encode(result), time.time(), jid))


def results(uid):
    rows = db.conn().execute("SELECT result FROM workbench_jobs WHERE user_id=? AND stage='done' ORDER BY created_at DESC", (uid,))
    return [json.loads(row["result"]) for row in rows]


def active(uid):
    return [dict(row) for row in db.conn().execute("SELECT id,stage FROM workbench_jobs WHERE user_id=? AND stage NOT IN ('done','failed') ORDER BY created_at", (uid,))]
