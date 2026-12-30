#!/usr/bin/env bash
# Автозапуск П.Е.Р.С.И.К. «ПРАЙМ» (Райи) для systemd-таймера на 07:00
export HOME="${HOME:-/home/user}"
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
export DBUS_SESSION_BUS_ADDRESS="${DBUS_SESSION_BUS_ADDRESS:-unix:path=${XDG_RUNTIME_DIR}/bus}"

# Определяем доступный графический дисплей (Wayland/X11), иначе offscreen
if [ -S "$XDG_RUNTIME_DIR/wayland-1" ] || [ -S "$XDG_RUNTIME_DIR/wayland-0" ]; then
    for wl in "$XDG_RUNTIME_DIR"/wayland-*; do
        [ -S "$wl" ] || continue
        case "$wl" in *.lock) continue ;; esac
        export WAYLAND_DISPLAY="$(basename "$wl")"
        break
    done
    export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-wayland}"
elif [ -S /tmp/.X11-unix/X1 ]; then
    export DISPLAY="${DISPLAY:-:1}"
    export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"
elif [ -S /tmp/.X11-unix/X0 ]; then
    export DISPLAY="${DISPLAY:-:0}"
    export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"
else
    export QT_QPA_PLATFORM="offscreen"
fi

PROJECT="$HOME/Проекты/raya_prime_dev"
export OPENCODE_PASSWORD="${OPENCODE_PASSWORD:-raya-prime-4096}"
LOG_DIR="/tmp/opencode"
mkdir -p "$LOG_DIR"
cd "$PROJECT" || exit 1

magnitude_ready() {
    curl -s --max-time 2 http://127.0.0.1:10100/health 2>/dev/null | grep -q '"activity":"Ready"'
}

# 1. Локальный инференс на 10100 (мост Райи -> Ollama; Magnitude зависает на RADV Carrizo)
if ! magnitude_ready; then
    if systemctl --user -q is-enabled raya-infer-proxy.service >/dev/null 2>&1; then
        systemctl --user start raya-infer-proxy.service >/dev/null 2>&1 || true
    else
        setsid /usr/bin/python3 "$PROJECT/integrations/local_infer_proxy.py" >"$LOG_DIR/magnitude_autostart.log" 2>&1 </dev/null &
    fi
fi

# 2. Графическая Райя (GUI) — если ещё не запущена
if ! pgrep -f "persic_prime.*--gui|persic_prime gui" >/dev/null 2>&1; then
    if [ -x "$PROJECT/build/persic_prime" ]; then
        setsid "$PROJECT/build/persic_prime" --gui --opencode >"$LOG_DIR/raya_gui_autostart.log" 2>&1 </dev/null &
    fi
fi
