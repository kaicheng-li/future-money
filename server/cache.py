"""Redis layer for HA session caching, shared market data cache, task notifications, and SSE pub/sub."""
import asyncio
import json
import logging
import os
import time
import uuid

REDIS_URL = os.environ.get("REDIS_URL", "").strip()

_sync_client = None
_async_client = None
_mem_cache = {}


def enabled() -> bool:
    return bool(REDIS_URL)


def sync_client():
    global _sync_client
    if not REDIS_URL:
        return None
    if _sync_client is None:
        import redis
        _sync_client = redis.Redis.from_url(
            REDIS_URL,
            decode_responses=True,
            socket_connect_timeout=2,
            socket_timeout=5,
            health_check_interval=30,
        )
    return _sync_client


def async_client():
    global _async_client
    if not REDIS_URL:
        return None
    if _async_client is None:
        import redis.asyncio as aioredis
        _async_client = aioredis.from_url(
            REDIS_URL,
            decode_responses=True,
            socket_connect_timeout=2,
            socket_timeout=5,
            health_check_interval=30,
        )
    return _async_client


def ping() -> bool:
    c = sync_client()
    if c is None:
        return True
    try:
        return bool(c.ping())
    except Exception:
        return False


def get_json(key: str):
    c = sync_client()
    if c is not None:
        try:
            raw = c.get(key)
            return json.loads(raw) if raw is not None else None
        except Exception:
            logging.debug("Redis get failed for %s", key)
            return None
    entry = _mem_cache.get(key)
    if entry and entry[0] > time.time():
        return entry[1]
    _mem_cache.pop(key, None)
    return None


def set_json(key: str, value, ttl: int = 60):
    c = sync_client()
    raw = json.dumps(value, ensure_ascii=False, allow_nan=False)
    if c is not None:
        try:
            c.setex(key, ttl, raw)
            return
        except Exception:
            logging.debug("Redis set failed for %s", key)
    _mem_cache[key] = (time.time() + ttl, value)


def delete(key: str):
    c = sync_client()
    if c is not None:
        try:
            c.delete(key)
        except Exception:
            pass
    _mem_cache.pop(key, None)


# ---------- Task queue wakeup & real-time SSE Pub/Sub ----------

def notify_worker(job_id: str):
    c = sync_client()
    if c is None:
        return
    try:
        c.lpush("sc:jobs:notify", job_id)
        c.ltrim("sc:jobs:notify", 0, 1000)
    except Exception:
        pass


def wait_for_work(timeout: float = 1.0) -> bool:
    c = sync_client()
    if c is None:
        time.sleep(min(timeout, 0.25))
        return False
    try:
        res = c.brpop("sc:jobs:notify", timeout=max(1, int(timeout)))
        return res is not None
    except Exception:
        time.sleep(0.25)
        return False


def publish_job_event(job_id: str, stage: str, *, result=None, error: str = None):
    c = sync_client()
    if c is None:
        return
    payload = {"id": job_id, "stage": stage}
    if result is not None:
        payload["result"] = result
    if error is not None:
        payload["error"] = error
    try:
        raw = json.dumps(payload, ensure_ascii=False, allow_nan=False)
    except Exception:
        # Non-serialisable payload (e.g. NaN in metrics): still notify the stage so clients never hang.
        fallback = {"id": job_id, "stage": stage}
        if error is not None:
            fallback["error"] = error
        raw = json.dumps(fallback, ensure_ascii=False)
    try:
        c.publish(f"sc:job:{job_id}", raw)
    except Exception:
        pass


async def open_job_subscription(job_id: str):
    """Subscribe before taking a DB snapshot so no stage transition is missed."""
    ac = async_client()
    if ac is None:
        return None
    pubsub = ac.pubsub()
    await pubsub.subscribe(f"sc:job:{job_id}")
    return pubsub


async def iter_job_events(pubsub, timeout: float = 15.0):
    """Yield raw JSON strings from an already-open subscription, or None on heartbeat ticks."""
    while True:
        msg = await pubsub.get_message(ignore_subscribe_messages=True, timeout=timeout)
        if msg and msg.get("data"):
            yield msg["data"]
        else:
            yield None


async def close_job_subscription(pubsub):
    if pubsub is None:
        return
    try:
        await pubsub.unsubscribe()
    except Exception:
        pass
    try:
        await pubsub.close()
    except Exception:
        pass


async def subscribe_job_events(job_id: str):
    """Async generator yielding JSON strings for SSE."""
    ac = async_client()
    if ac is None:
        return
    pubsub = ac.pubsub()
    await pubsub.subscribe(f"sc:job:{job_id}")
    try:
        while True:
            msg = await pubsub.get_message(ignore_subscribe_messages=True, timeout=15.0)
            if msg and msg.get("data"):
                yield msg["data"]
            else:
                yield None  # heartbeat tick
    finally:
        await pubsub.unsubscribe(f"sc:job:{job_id}")
        await pubsub.close()


# ---------- Shared Market Data Cache (Singleflight) ----------

def get_market_cache(cache_key: str):
    c = sync_client()
    if c is None:
        return None
    try:
        return c.get(f"sc:mkt:{cache_key}")
    except Exception:
        return None


def set_market_cache(cache_key: str, text: str, ttl: int = 21600):
    c = sync_client()
    if c is None:
        return
    try:
        c.setex(f"sc:mkt:{cache_key}", ttl, text)
    except Exception:
        pass


def acquire_market_lock(cache_key: str, ttl: int = 30) -> str | None:
    c = sync_client()
    if c is None:
        return None
    token = uuid.uuid4().hex
    try:
        ok = c.set(f"sc:lock:mkt:{cache_key}", token, nx=True, ex=ttl)
        return token if ok else ""
    except Exception:
        return None


def release_market_lock(cache_key: str, token: str):
    c = sync_client()
    if c is None or not token:
        return
    try:
        if c.get(f"sc:lock:mkt:{cache_key}") == token:
            c.delete(f"sc:lock:mkt:{cache_key}")
    except Exception:
        pass
