"""Portable I/O for the C++ engine; Redis shared singleflight cache + local file fallback."""
import hashlib
import os
import tempfile
import time
from pathlib import Path

import httpx

import cache

_base = Path(os.getenv("XDG_DATA_HOME") or Path.home() / ".local/share")
DATA = Path(os.getenv("WORKBENCH_DATA", str(_base / "StrategyCheckup"))).resolve()
MARKET_TTL = 21600  # 6 hours


def http_request(url, body=""):
    key = hashlib.sha256(url.encode()).hexdigest()
    if not body:
        # 1. Fast path: Redis shared cache across all workers
        cached = cache.get_market_cache(key)
        if cached:
            return cached
        # 2. Local disk cache fallback
        disk_cache = DATA / "cache" / (key + ".json")
        if disk_cache.exists() and time.time() - disk_cache.stat().st_mtime < MARKET_TTL:
            text = disk_cache.read_text(encoding="utf-8")
            cache.set_market_cache(key, text, ttl=MARKET_TTL)
            return text

    # 3. Singleflight lock in Redis so 100 concurrent users don't stampede upstream
    lock_token = None if body else cache.acquire_market_lock(key, ttl=30)
    if lock_token == "":
        # Another worker is fetching; wait briefly and read cache
        for _ in range(25):
            time.sleep(0.2)
            cached = cache.get_market_cache(key)
            if cached:
                return cached

    try:
        with httpx.Client(timeout=30, follow_redirects=True, headers={"User-Agent": "StrategyCheckup/1.0"}) as client:
            response = (
                client.post(url, content=body.encode(), headers={"Content-Type": "application/json"})
                if body
                else client.get(url)
            )
            response.raise_for_status()
            text = response.text
        if not text:
            raise RuntimeError("行情服务返回空数据")
        if not body:
            cache.set_market_cache(key, text, ttl=MARKET_TTL)
            disk_cache = DATA / "cache" / (key + ".json")
            disk_cache.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=disk_cache.parent, delete=False) as output:
                output.write(text)
                temporary = Path(output.name)
            temporary.replace(disk_cache)
        return text
    finally:
        if lock_token:
            cache.release_market_lock(key, lock_token)
