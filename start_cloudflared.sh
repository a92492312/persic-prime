#!/usr/bin/env bash
pkill -f "cloudflared tunnel" 2>/dev/null || true
nohup cloudflared tunnel --url http://127.0.0.1:8765 >/tmp/cloudflared.log 2>&1 &
sleep 4
URL=$(grep -oE 'https://[a-z0-9-]+\.trycloudflare\.com' /tmp/cloudflared.log | head -n1)
echo "$URL" > /tmp/raya_public_url.txt
echo "✔ Внешний HTTPS-туннель к ПК активен: $URL"
echo "✔ Прямая ссылка на APK с телефона: ${URL}/raya_prime.apk"
