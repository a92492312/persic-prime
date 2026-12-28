#!/usr/bin/env bash
# Автозапуск П.Е.Р.С.И.К. «ПРАЙМ» (Райи) для systemd-таймера на 07:00
export HOME="${HOME:-/home/user}"
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
export DISPLAY="${DISPLAY:-:1}"
export DBUS_SESSION_BUS_ADDRESS="${DBUS_SESSION_BUS_ADDRESS:-unix:path=${XDG_RUNTIME_DIR}/bus}"

PROJECT="$HOME/Проекты/raya_prime_dev"
LOG_DIR="/tmp/opencode"
mkdir -p "$LOG_DIR"
cd "$PROJECT" || exit 1

# 1. Локальный сервер Magnitude на 10100 (если ещё не запущен)
if ! curl -s --max-time 2 http://127.0.0.1:10100/inference/v1/models >/dev/null 2>&1; then
    if command -v magnitude >/dev/null 2>&1; then
        nohup nice -n 15 ionice -c 3 magnitude serve >"$LOG_DIR/magnitude_autostart.log" 2>&1 &
    fi
fi

# 2. Графическая Райя (GUI) — если ещё не запущена
if ! pgrep -f "persic_prime.*--gui|persic_prime gui" >/dev/null 2>&1; then
    if [ -x "$PROJECT/build/persic_prime" ]; then
        nohup "$PROJECT/build/persic_prime" gui >"$LOG_DIR/raya_gui_autostart.log" 2>&1 &
    fi
fi
