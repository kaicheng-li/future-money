#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"
if ! command -v "${CXX:-c++}" >/dev/null 2>&1; then
    echo '缺少C++编译器。Ubuntu/Debian请先安装 build-essential 和 python3-dev。' >&2
    exit 1
fi
python3 -m venv .venv
.venv/bin/python - <<'PY'
import pathlib
import shutil
import sys
import sysconfig

header = pathlib.Path(sysconfig.get_path("include")) / "Python.h"
if not header.is_file():
    version = f"{sys.version_info.major}.{sys.version_info.minor}"
    print(f"缺少 Python {version} 开发头文件。", file=sys.stderr)
    print(f"当前解释器：{sys.executable}", file=sys.stderr)
    print(f"需要的文件：{header}", file=sys.stderr)
    if shutil.which("apt-get"):
        print(f"Ubuntu/Debian对应版本的安装命令：sudo apt-get install python{version}-dev", file=sys.stderr)
    print("自编译、pyenv或conda的Python需要补齐同一安装的头文件；其他版本的开发包不能替代。", file=sys.stderr)
    sys.exit(1)
PY
.venv/bin/python -m pip install -r requirements-web.txt
.venv/bin/python -m pip install --no-cache-dir --force-reinstall --no-deps .

if [[ -f web-next/package.json ]] && command -v npm >/dev/null 2>&1; then
    (cd web-next && npm ci && npm run build)
fi
