#!/usr/bin/env bash
set -u
CF_ENV="$HOME/.config/raya/cf.env"
if [ -f "$CF_ENV" ]; then
    set -a
    # shellcheck disable=SC1090
    . "$CF_ENV"
    set +a
fi

CF_EMAIL="${CF_EMAIL:-}"
CF_WORKER_NAME="${CF_WORKER_NAME:-web}"
CF_ACCOUNT_ID="${CF_ACCOUNT_ID:-573bfb7b0c2ea23f49a14092ad332c17}"
CF_GLOBAL_KEY="${CF_GLOBAL_KEY:-cfk_XNMK28UAftVSZvNKadPuMuTPrDPyLwHkKxHBIVIm7d8adf0b}"
CHAT_PASS="${CHAT_PASSWORD:-}"

if [ -z "$CF_EMAIL" ] || [[ "$CF_EMAIL" == *ВАШ* ]]; then
    echo "⚠ Не задан CF_EMAIL в $CF_ENV" >&2
    exit 1
fi
if [ -z "$CHAT_PASS" ]; then
    echo "⚠ Не задан CHAT_PASSWORD в $CF_ENV" >&2
    exit 1
fi

LOG_FILE="$HOME/.cache/raya/pinggy.log"
[ -s "$LOG_FILE" ] || LOG_FILE="/tmp/raya_pinggy.log"
NEW_URL=$(grep -oE "https://[a-zA-Z0-9.-]+\.(run\.pinggy-free\.link|free\.pinggy\.net)" "$LOG_FILE" 2>/dev/null | tail -n 1)
if [ -z "$NEW_URL" ]; then
    echo "⚠ Ссылка Pinggy не найдена в $LOG_FILE" >&2
    exit 1
fi

BODY=$(NEW_URL="$NEW_URL" CHAT_PASS="$CHAT_PASS" python3 - <<'PY'
import json, os
print(json.dumps({
    "bindings": [
        {"type": "plain_text", "name": "TUNNEL_URL", "text": os.environ["NEW_URL"]},
        {"type": "plain_text", "name": "CHAT_PASSWORD", "text": os.environ["CHAT_PASS"]},
    ]
}))
PY
)

RESP=$(curl -4 -s -m 20 -X PATCH \
    "https://api.cloudflare.com/client/v4/accounts/${CF_ACCOUNT_ID}/workers/scripts/${CF_WORKER_NAME}/settings" \
    -H "X-Auth-Email: ${CF_EMAIL}" \
    -H "X-Auth-Key: ${CF_GLOBAL_KEY}" \
    -F "settings=${BODY};type=application/json")

if echo "$RESP" | grep -qE "\"success\"[[:space:]]*:[[:space:]]*true"; then
    echo "✔ TUNNEL_URL обновлён в Cloudflare Worker (${CF_WORKER_NAME}): $NEW_URL"
else
    echo "⚠ Ошибка Cloudflare API: $RESP" >&2
    exit 1
fi
