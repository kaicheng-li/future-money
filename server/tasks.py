"""Durable task queue shared by API processes and independent compute workers (PostgreSQL + Redis)."""
import json
import secrets
import time

import cache
import db

LEASE_SECONDS = 120
SCHEMA_SQLITE = """
CREATE TABLE IF NOT EXISTS workbench_jobs(
 id TEXT PRIMARY KEY, user_id INTEGER NOT NULL REFERENCES users(id),
 params TEXT NOT NULL, stage TEXT NOT NULL, computed TEXT, result TEXT, error TEXT,
 created_at REAL NOT NULL, updated_at REAL NOT NULL,
 worker_id TEXT, lease_until REAL NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS ix_workbench_jobs_user ON workbench_jobs(user_id,created_at);
"""

SCHEMA_PG = """
CREATE TABLE IF NOT EXISTS workbench_jobs(
 id TEXT PRIMARY KEY, user_id BIGINT NOT NULL REFERENCES users(id),
 params TEXT NOT NULL, stage TEXT NOT NULL, computed TEXT, result TEXT, error TEXT,
 created_at DOUBLE PRECISION NOT NULL, updated_at DOUBLE PRECISION NOT NULL,
 worker_id TEXT, lease_until DOUBLE PRECISION NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS ix_workbench_jobs_user ON workbench_jobs(user_id,created_at DESC);
CREATE INDEX IF NOT EXISTS ix_workbench_jobs_pending ON workbench_jobs(lease_until,created_at) WHERE stage NOT IN ('done','failed');
"""


class LeaseLost(Exception):
    pass


def encode(value):
    return json.dumps(value, ensure_ascii=False, allow_nan=False)


def init():
    if db.is_pg():
        db.conn().executescript(SCHEMA_PG)
        return
    db.conn().executescript(SCHEMA_SQLITE)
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
    db.conn().execute(
        "INSERT INTO workbench_jobs(id,user_id,params,stage,created_at,updated_at) VALUES(?,?,?,'queued',?,?)",
        (jid, uid, encode(params), now, now),
    )
    cache.notify_worker(jid)
    cache.publish_job_event(jid, "queued")
    return jid


def claim(worker_id):
    now = time.time()
    with db.tx() as connection:
        sql = (
            "SELECT * FROM workbench_jobs "
            "WHERE stage NOT IN ('done','failed') AND (worker_id IS NULL OR lease_until<?) "
            "ORDER BY created_at LIMIT 1"
        )
        if db.is_pg():
            sql += " FOR UPDATE SKIP LOCKED"
        row = connection.execute(sql, (now,)).fetchone()
        if not row:
            return None
        connection.execute(
            "UPDATE workbench_jobs SET worker_id=?,lease_until=?,updated_at=? WHERE id=?",
            (worker_id, now + LEASE_SECONDS, now, row["id"]),
        )
        return dict(row)


def renew(jid, worker_id):
    now = time.time()
    return (
        db.conn()
        .execute(
            "UPDATE workbench_jobs SET lease_until=? WHERE id=? AND worker_id=? AND lease_until>? AND stage NOT IN ('done','failed')",
            (now + LEASE_SECONDS, jid, worker_id, now),
        )
        .rowcount
        == 1
    )


def release_owners(owners):
    if not owners:
        return
    connection = db.conn()
    if not db.is_pg():
        connection.execute("PRAGMA busy_timeout=1000")
    placeholders = ",".join("?" for _ in owners)
    connection.execute(
        f"UPDATE workbench_jobs SET worker_id=NULL,lease_until=0 WHERE worker_id IN ({placeholders}) AND stage NOT IN ('done','failed')",
        tuple(owners),
    )


def require_owner(connection, jid, worker_id):
    row = connection.execute("SELECT worker_id,lease_until FROM workbench_jobs WHERE id=?", (jid,)).fetchone()
    if not row or row["worker_id"] != worker_id or row["lease_until"] <= time.time():
        raise LeaseLost(jid)


def get(uid, jid):
    row = db.conn().execute("SELECT * FROM workbench_jobs WHERE id=? AND user_id=?", (jid, uid)).fetchone()
    return dict(row) if row else None


def update(jid, stage, worker_id, *, computed=None):
    now = time.time()
    count = (
        db.conn()
        .execute(
            "UPDATE workbench_jobs SET stage=?,computed=COALESCE(?,computed),error=NULL,updated_at=? WHERE id=? AND worker_id=? AND lease_until>?",
            (stage, encode(computed) if computed is not None else None, now, jid, worker_id, now),
        )
        .rowcount
    )
    if count != 1:
        raise LeaseLost(jid)
    cache.publish_job_event(jid, stage)


def complete(connection, jid, result, worker_id):
    require_owner(connection, jid, worker_id)
    connection.execute(
        "UPDATE workbench_jobs SET stage='done',computed=NULL,result=?,error=NULL,worker_id=NULL,lease_until=0,updated_at=? WHERE id=?",
        (encode(result), time.time(), jid),
    )


def fail(connection, jid, error_msg):
    connection.execute(
        "UPDATE workbench_jobs SET stage='failed',error=?,worker_id=NULL,lease_until=0,updated_at=? WHERE id=?",
        (error_msg, time.time(), jid),
    )


def _summarize_row(row):
    """Extract lightweight summary fields without shipping heavy equity/trades/scan arrays."""
    data = json.loads(row["result"])
    return {
        "id": data.get("id", row["id"]),
        "createdAt": data.get("createdAt", row["created_at"]),
        "full": bool(data.get("full")),
        "query": data.get("query", {}),
        "costs": data.get("costs", {}),
        "metrics": data.get("metrics", {}),
        "verdict": data.get("verdict"),
        "engine": data.get("engine"),
        "provider": data.get("provider"),
        "coverage": data.get("coverage"),
        "report": data.get("report"),
        "tradeCount": len(data.get("trades") or []),
    }


def results(uid):
    rows = db.conn().execute(
        "SELECT id,created_at,result FROM workbench_jobs WHERE user_id=? AND stage='done' ORDER BY created_at DESC",
        (uid,),
    )
    return [json.loads(row["result"]) for row in rows]


def summaries(uid, limit=20, offset=0, symbol=None, mode=None):
    rows = db.conn().execute(
        "SELECT id,created_at,result FROM workbench_jobs WHERE user_id=? AND stage='done' ORDER BY created_at DESC",
        (uid,),
    ).fetchall()
    items = []
    for row in rows:
        s = _summarize_row(row)
        q = s.get("query") or {}
        if symbol and q.get("symbol") != symbol:
            continue
        if mode is not None and q.get("mode") != mode:
            continue
        items.append(s)
    total = len(items)
    return {"items": items[offset : offset + limit], "total": total}


def active(uid):
    return [
        dict(row)
        for row in db.conn().execute(
            "SELECT id,stage,params,created_at FROM workbench_jobs WHERE user_id=? AND stage NOT IN ('done','failed') ORDER BY created_at DESC",
            (uid,),
        )
    ]
