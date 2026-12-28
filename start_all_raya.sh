#!/usr/bin/env bash
pgrep -f "deepseek_browser_bridge.py" >/dev/null || setsid ~/Проекты/raya_prime_dev/venv_browser/bin/python ~/Проекты/raya_prime_dev/deepseek_browser_bridge.py </dev/null > ~/.cache/raya/ds_bridge.log 2>&1 &
cd ~/Проекты/raya_prime_dev || exit 1

export OMP_NUM_THREADS=3
export OPENBLAS_NUM_THREADS=3
export LLAMA_ARG_THREADS=3
export CMAKE_BUILD_PARALLEL_LEVEL=3
export MAKEFLAGS="-j3"
export PATH="$HOME/.opencode/bin:$HOME/.local/npm/bin:$PATH"
export OPENCODE_PASSWORD="${OPENCODE_PASSWORD:-raya-prime-4096}"

OPENCODE_BIN="$(command -v opencode || true)"
[ -x "$OPENCODE_BIN" ] || OPENCODE_BIN="$HOME/.opencode/bin/opencode"
[ -x "$OPENCODE_BIN" ] || OPENCODE_BIN="$HOME/.local/npm/bin/opencode"

# 1. Запуск фонового headless-сервера OpenCode на порту 4096 (только локально)
if [ -x "$OPENCODE_BIN" ] && ! pgrep -f "opencode serve --hostname 127.0.0.1 --port 4096" >/dev/null; then
    nohup "$OPENCODE_BIN" serve --hostname 127.0.0.1 --port 4096 > /tmp/opencode_serve.log 2>&1 &
    sleep 2
fi

# 2. Запуск GUI Райи (persic_prime --gui --opencode)
if [ -x "./build/persic_prime" ] && ! pgrep -x persic_prime >/dev/null; then
    nohup ./build/persic_prime --gui --opencode > /tmp/raya_gui.log 2>&1 &
fi

# 3. Запуск веб-моста для сайта Cloudflare (:8090 -> :8765)
pkill -f "web_chat.py" 2>/dev/null || true
nohup python3 ~/Проекты/raya_prime_dev/web_chat.py > /tmp/raya_web.log 2>&1 &

# 4. Запуск Discord-бота (GUI обычно уже запускает его сам — не дублируем)
if [ -f /tmp/raya_discord.pid ]; then
    kill "$(cat /tmp/raya_discord.pid)" 2>/dev/null || true
    rm -f /tmp/raya_discord.pid
fi
DISCORD_AUTOSTART="$(grep -E '^discord_autostart=' "$HOME/.config/PersicPrime/Terminal.conf" 2>/dev/null | tail -1 | cut -d= -f2 | tr -d '[:space:]')"
if [ "$DISCORD_AUTOSTART" != "false" ]; then
    BOT_PID="$(python3 - <<'PY'
import os
target = os.path.realpath(os.path.expanduser("~/Проекты/raya_prime_dev/discord/bot.py"))
for entry in os.listdir("/proc"):
    if not entry.isdigit() or int(entry) == os.getpid():
        continue
    try:
        args = open(f"/proc/{entry}/cmdline", "rb").read().split(b"\0")
        if not any(b"python" in a.lower() for a in args if a):
            continue
        cwd = os.readlink(f"/proc/{entry}/cwd")
        for a in args:
            if not a.endswith(b"bot.py"):
                continue
            s = a.decode()
            path = os.path.realpath(s if os.path.isabs(s) else os.path.join(cwd, s))
            if path == target:
                print(entry)
                raise SystemExit
    except Exception:
        pass
PY
)"
    if [ -z "$BOT_PID" ]; then
        PY="$HOME/Проекты/raya_prime_dev/discord/venv/bin/python"
        [ -x "$PY" ] || PY=python3
        (cd ~/Проекты/raya_prime_dev/discord && nohup "$PY" -u "$HOME/Проекты/raya_prime_dev/discord/bot.py" > /tmp/raya_discord.log 2>&1 & echo $! > /tmp/raya_discord.pid)
    fi
fi

# 5. Запуск туннеля Pinggy и автообновление TUNNEL_URL в Cloudflare
pkill -f "a.pinggy.io" 2>/dev/null || true
rm -f $HOME/.cache/raya/pinggy.log
nohup bash -c "while true; do ssh -T -p 443 -o StrictHostKeyChecking=no -o ServerAliveInterval=15 -R0:127.0.0.1:8090 a.pinggy.io >> $HOME/.cache/raya/pinggy.log 2>&1 & SSH_PID=\$!; sleep 6; ~/Проекты/raya_prime_dev/update_cf_tunnel.sh; wait \$SSH_PID; sleep 3; done" >/dev/null 2>&1 &

echo "✔ Фоновый OpenCode (:4096), GUI persic_prime и мосты запущены!"
