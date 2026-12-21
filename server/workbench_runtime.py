"""Portable I/O for the C++ engine; Linux and Windows share one implementation."""
import hashlib
import os
import time
import tempfile
from pathlib import Path

import httpx

_base = Path(os.getenv("XDG_DATA_HOME") or Path.home() / ".local/share")
DATA = Path(os.getenv("WORKBENCH_DATA", str(_base / "StrategyCheckup"))).resolve()


def http_request(url, body=""):
    cache = DATA / "cache" / (hashlib.sha256(url.encode()).hexdigest() + ".json")
    if not body and cache.exists() and time.time() - cache.stat().st_mtime < 21600:
        return cache.read_text(encoding="utf-8")
    with httpx.Client(timeout=30, follow_redirects=True, headers={"User-Agent": "StrategyCheckup/1.0"}) as client:
        response = client.post(url, content=body.encode(), headers={"Content-Type": "application/json"}) if body else client.get(url)
        response.raise_for_status()
        text = response.text
    if not text:
        raise RuntimeError("行情服务返回空数据")
    if not body:
        cache.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=cache.parent, delete=False) as output:
            output.write(text)
            temporary = Path(output.name)
        temporary.replace(cache)
    return text

