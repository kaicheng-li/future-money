"""Database layer: PostgreSQL (production HA via DATABASE_URL) with SQLite fallback."""
import os
import re
import sqlite3
import threading
from contextlib import contextmanager

DATABASE_URL = os.environ.get("DATABASE_URL", "").strip()
DB_PATH = os.environ.get("MEMBER_DB", os.path.join(os.path.dirname(__file__), "member.db"))
IS_PG = DATABASE_URL.startswith(("postgresql://", "postgres://"))

_local = threading.local()
_pg_pool = None
_pool_lock = threading.Lock()


def is_pg() -> bool:
    return IS_PG


def _translate_sql(sql: str) -> str:
    """Translate SQLite-style '?' placeholders to PostgreSQL '%s' outside string literals."""
    if not IS_PG or "?" not in sql:
        return sql
    out = []
    in_single = False
    i = 0
    n = len(sql)
    while i < n:
        ch = sql[i]
        if ch == "'":
            out.append(ch)
            if in_single and i + 1 < n and sql[i + 1] == "'":
                out.append("'")
                i += 2
                continue
            in_single = not in_single
        elif ch == "?" and not in_single:
            out.append("%s")
        else:
            out.append(ch)
        i += 1
    return "".join(out)


class _PGCursor:
    def __init__(self, cur):
        self._cur = cur

    @property
    def lastrowid(self):
        row = self._cur.fetchone() if self._cur.description else None
        if row is not None:
            return row["id"] if isinstance(row, dict) else row[0]
        return None

    @property
    def rowcount(self):
        return self._cur.rowcount

    def fetchone(self):
        return self._cur.fetchone()

    def fetchall(self):
        return self._cur.fetchall()

    def __iter__(self):
        return iter(self._cur)


class _PGConn:
    def __init__(self, raw, pool=None):
        self._raw = raw
        self._pool = pool

    def execute(self, sql: str, params=()):
        cur = self._raw.cursor()
        cur.execute(_translate_sql(sql), params)
        return _PGCursor(cur)

    def executescript(self, script: str):
        # Execute statements one by one for PostgreSQL DDL compatibility
        for stmt in _split_sql(script):
            if stmt.strip():
                self._raw.execute(stmt)

    def commit(self):
        self._raw.commit()

    def rollback(self):
        self._raw.rollback()

    def close(self):
        if self._pool is not None:
            self._pool.putconn(self._raw)
        else:
            self._raw.close()


def _split_sql(script: str):
    stmts, buf, in_single = [], [], False
    i, n = 0, len(script)
    while i < n:
        ch = script[i]
        if ch == "'":
            in_single = not in_single
            buf.append(ch)
        elif ch == "-" and not in_single and i + 1 < n and script[i + 1] == "-":
            while i < n and script[i] != "\n":
                i += 1
        elif ch == ";" and not in_single:
            stmts.append("".join(buf))
            buf = []
        else:
            buf.append(ch)
        i += 1
    if buf:
        stmts.append("".join(buf))
    return stmts


def _get_pg_pool():
    global _pg_pool
    if _pg_pool is None:
        with _pool_lock:
            if _pg_pool is None:
                from psycopg.rows import dict_row
                from psycopg_pool import ConnectionPool
                min_size = int(os.environ.get("PG_POOL_MIN", "2"))
                max_size = int(os.environ.get("PG_POOL_MAX", "20"))
                _pg_pool = ConnectionPool(
                    DATABASE_URL,
                    min_size=min_size,
                    max_size=max_size,
                    kwargs={"row_factory": dict_row, "autocommit": True},
                )
    return _pg_pool


SCHEMA_SQLITE = """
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
CREATE TABLE IF NOT EXISTS grants(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  user_id INTEGER NOT NULL REFERENCES users(id),
  source TEXT NOT NULL,
  quota_total INTEGER NOT NULL,
  quota_remaining INTEGER NOT NULL,
  start_at INTEGER NOT NULL,
  expires_at INTEGER NOT NULL,
  expired_logged INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS ix_grants_user ON grants(user_id);
CREATE TABLE IF NOT EXISTS ledger(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  user_id INTEGER NOT NULL,
  grant_id INTEGER,
  delta INTEGER NOT NULL,
  reason TEXT NOT NULL,
  ref TEXT,
  created_at INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS ix_ledger_user ON ledger(user_id);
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
  state TEXT NOT NULL,
  created_at INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS audit_log(
  id INTEGER PRIMARY KEY AUTOINCREMENT, admin_id INTEGER NOT NULL,
  action TEXT NOT NULL, target_user INTEGER, detail TEXT, created_at INTEGER NOT NULL
);
"""

SCHEMA_PG = """
CREATE TABLE IF NOT EXISTS users(
  id BIGSERIAL PRIMARY KEY,
  phone TEXT UNIQUE NOT NULL,
  password_hash TEXT NOT NULL,
  invite_code TEXT UNIQUE NOT NULL,
  invited_by BIGINT REFERENCES users(id),
  role TEXT NOT NULL DEFAULT 'user',
  status TEXT NOT NULL DEFAULT 'active',
  fail_count INTEGER NOT NULL DEFAULT 0,
  locked_until BIGINT NOT NULL DEFAULT 0,
  created_at BIGINT NOT NULL,
  last_login_at BIGINT
);
CREATE TABLE IF NOT EXISTS grants(
  id BIGSERIAL PRIMARY KEY,
  user_id BIGINT NOT NULL REFERENCES users(id),
  source TEXT NOT NULL,
  quota_total INTEGER NOT NULL,
  quota_remaining INTEGER NOT NULL,
  start_at BIGINT NOT NULL,
  expires_at BIGINT NOT NULL,
  expired_logged INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS ix_grants_user ON grants(user_id);
CREATE TABLE IF NOT EXISTS ledger(
  id BIGSERIAL PRIMARY KEY,
  user_id BIGINT NOT NULL,
  grant_id BIGINT,
  delta INTEGER NOT NULL,
  reason TEXT NOT NULL,
  ref TEXT,
  created_at BIGINT NOT NULL
);
CREATE INDEX IF NOT EXISTS ix_ledger_user ON ledger(user_id);
CREATE TABLE IF NOT EXISTS payments(
  id BIGSERIAL PRIMARY KEY,
  user_id BIGINT NOT NULL,
  amount DOUBLE PRECISION NOT NULL,
  note TEXT,
  admin_id BIGINT NOT NULL,
  grant_id BIGINT,
  created_at BIGINT NOT NULL
);
CREATE TABLE IF NOT EXISTS invites(
  id BIGSERIAL PRIMARY KEY,
  inviter_id BIGINT NOT NULL,
  invitee_id BIGINT UNIQUE NOT NULL,
  rewarded INTEGER NOT NULL DEFAULT 0,
  skip_reason TEXT,
  created_at BIGINT NOT NULL
);
CREATE TABLE IF NOT EXISTS sms_codes(
  phone TEXT NOT NULL, purpose TEXT NOT NULL,
  code_hash TEXT NOT NULL, expires_at BIGINT NOT NULL,
  attempts INTEGER NOT NULL DEFAULT 0, created_at BIGINT NOT NULL,
  PRIMARY KEY(phone, purpose)
);
CREATE TABLE IF NOT EXISTS sms_log(phone TEXT NOT NULL, created_at BIGINT NOT NULL);
CREATE INDEX IF NOT EXISTS ix_sms_log_phone ON sms_log(phone, created_at);
CREATE TABLE IF NOT EXISTS sessions(
  token_hash TEXT PRIMARY KEY, user_id BIGINT NOT NULL,
  device_id TEXT NOT NULL, created_at BIGINT NOT NULL, expires_at BIGINT NOT NULL
);
CREATE INDEX IF NOT EXISTS ix_sessions_user ON sessions(user_id);
CREATE TABLE IF NOT EXISTS devices(
  user_id BIGINT NOT NULL, device_id TEXT NOT NULL,
  first_seen BIGINT NOT NULL, last_seen BIGINT NOT NULL,
  PRIMARY KEY(user_id, device_id)
);
CREATE TABLE IF NOT EXISTS runs(
  token TEXT PRIMARY KEY, user_id BIGINT NOT NULL, grant_id BIGINT NOT NULL,
  state TEXT NOT NULL,
  created_at BIGINT NOT NULL
);
CREATE TABLE IF NOT EXISTS audit_log(
  id BIGSERIAL PRIMARY KEY, admin_id BIGINT NOT NULL,
  action TEXT NOT NULL, target_user BIGINT, detail TEXT, created_at BIGINT NOT NULL
);
"""


def conn():
    if IS_PG:
        c = getattr(_local, "pg_conn", None)
        if c is None:
            pool = _get_pg_pool()
            raw = pool.getconn()
            c = _PGConn(raw, pool)
            _local.pg_conn = c
        return c
    c = getattr(_local, "c", None)
    if c is None:
        c = sqlite3.connect(DB_PATH, timeout=30, isolation_level=None)
        c.row_factory = sqlite3.Row
        c.execute("PRAGMA journal_mode=WAL")
        c.execute("PRAGMA foreign_keys=ON")
        _local.c = c
    return c


def init():
    conn().executescript(SCHEMA_PG if IS_PG else SCHEMA_SQLITE)


def close():
    if IS_PG:
        c = getattr(_local, "pg_conn", None)
        if c is not None:
            c.close()
            del _local.pg_conn
    else:
        c = getattr(_local, "c", None)
        if c is not None:
            c.close()
            del _local.c


class tx:
    """Atomic transaction: BEGIN IMMEDIATE on SQLite, BEGIN on PostgreSQL."""

    def __enter__(self):
        self.c = conn()
        self.c.execute("BEGIN" if IS_PG else "BEGIN IMMEDIATE")
        return self.c

    def __exit__(self, et, ev, tb):
        self.c.execute("ROLLBACK" if et else "COMMIT")
        return False


def insert_returning_id(c, sql: str, params=()):
    """Execute an INSERT and return the generated primary key ID across PG and SQLite."""
    if IS_PG:
        return c.execute(sql.rstrip().rstrip(";") + " RETURNING id", params).fetchone()["id"]
    return c.execute(sql, params).lastrowid
