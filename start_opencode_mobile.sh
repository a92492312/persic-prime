#!/usr/bin/env bash
set -e

cd ~/Проекты/raya_prime_dev || exit 1

# Поиск бинарника opencode
OPENCODE_BIN="$(command -v opencode || echo "$HOME/.local/npm/bin/opencode")"
if [ ! -x "$OPENCODE_BIN" ] && ! command -v opencode >/dev/null 2>&1; then
    echo "Ошибка: opencode не найден. Установите через: npm install -g opencode-ai"
    exit 1
fi

# Проверка наличия cloudflared
if ! command -v cloudflared >/dev/null 2>&1; then
    echo "Ошибка: cloudflared не установлен. В Arch Linux ставится через: sudo pacman -S cloudflared"
    exit 1
fi

# Остановка старых процессов, если они были запущены
pkill -f "opencode serve --hostname 0.0.0.0 --port 4096" 2>/dev/null || true
pkill -f "cloudflared tunnel --protocol http2 --url http://127.0.0.1:4096" 2>/dev/null || true
sleep 1

# Генерация пароля для защиты доступа из интернета
PASS="qaz1wsx2"
export OPENCODE_SERVER_PASSWORD="$PASS"

# 1. Запуск веб-сервера OpenCode в фоне (в v2.5.1 команда называется serve, а не web)
nohup "$OPENCODE_BIN" serve --hostname 0.0.0.0 --port 4096 > /tmp/opencode_web.log 2>&1 &
sleep 2

# 1.5. Прокси авторизации (логин youkai92 / пароль qaz1wsx2)
PYBIN="$HOME/Проекты/raya_prime_dev/discord/venv/bin/python"
[ -x "$PYBIN" ] || PYBIN=python3
nohup "$PYBIN" "$HOME/Проекты/raya_prime_dev/opencode_auth_proxy.py" > /tmp/opencode_proxy.log 2>&1 &
sleep 1

# 2. Запуск Cloudflare Tunnel в фоне
rm -f /tmp/opencode_tunnel.log
nohup cloudflared tunnel --protocol http2 --url http://127.0.0.1:4097 > /tmp/opencode_tunnel.log 2>&1 &

echo "Поднимаем туннель, ждём ссылку (около 5 секунд)..."
URL=""
for i in $(seq 1 15); do
    URL=$(grep -oE 'https://[a-zA-Z0-9.-]+\.trycloudflare\.com' /tmp/opencode_tunnel.log | head -n 1)
    [ -n "$URL" ] && break
    sleep 1
done

if [ -z "$URL" ]; then
    echo "Не удалось получить ссылку. Лог туннеля:"
    cat /tmp/opencode_tunnel.log
    exit 1
fi

echo "=========================================="
echo "✔ OpenCode Mobile запущен и доступен из сети!"
echo "Ссылка для телефона: $URL"
echo "Логин:  youkai92"
echo "Пароль: $PASS"
echo "=========================================="
echo "Для остановки выполните: pkill -f 'opencode serve|cloudflared tunnel'"
