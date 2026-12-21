#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"
if [[ -f .env ]]; then
    set -a
    source .env
    set +a
fi
printf 'Web API: http://%s:%s | processes=%s\n' "${HOST:-127.0.0.1}" "${PORT:-80}" "${WEB_WORKERS:-2}"
exec .venv/bin/python -m uvicorn main:app --app-dir server --host "${HOST:-127.0.0.1}" --port "${PORT:-80}" --workers "${WEB_WORKERS:-2}"
