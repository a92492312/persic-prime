#!/usr/bin/env python3
import json
import os
import subprocess
from http.server import BaseHTTPRequestHandler, HTTPServer

SECRET_TOKEN = os.environ.get("RAYA_WEB_TOKEN", "raya_school_secret_2026")
PROJECT_DIR = os.path.expanduser("~/Проекты/raya_prime_dev")
OPENCODE_BIN = os.path.expanduser("~/.local/npm/bin/opencode")
if not os.path.exists(OPENCODE_BIN):
    OPENCODE_BIN = "opencode"

SYSTEM_PROMPT = (
    "Ты — П.Е.Р.С.И.К. ПРАЙМ (Рая), персональный ИИ-ассистент Носителя. "
    "Отвечай строго на русском языке, живо, по делу и с характером. "
    "Ты работаешь на домашнем ПК Носителя в директории ~/Проекты/raya_prime_dev."
)

class RayaHandler(BaseHTTPRequestHandler):
    def _send_json(self, code, payload):
        body = json.dumps(payload, ensure_ascii=False).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Headers", "Content-Type, Authorization")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_OPTIONS(self):
        self._send_json(200, {"ok": True})

    def do_GET(self):
        if self.path == "/health":
            self._send_json(200, {"status": "online", "agent": "П.Е.Р.С.И.К. ПРАЙМ"})
        else:
            self._send_json(404, {"error": "Not found"})

    def do_POST(self):
        if self.path != "/api/chat":
            return self._send_json(404, {"error": "Not found"})

        auth = self.headers.get("Authorization", "")
        if auth != f"Bearer {SECRET_TOKEN}":
            return self._send_json(401, {"error": "Неверный пароль доступа"})

        length = int(self.headers.get("Content-Length", 0))
        try:
            data = json.loads(self.rfile.read(length).decode("utf-8"))
            user_msg = data.get("message", "").strip()
        except Exception:
            return self._send_json(400, {"error": "Некорректный JSON"})

        if not user_msg:
            return self._send_json(400, {"error": "Пустое сообщение"})

        full_prompt = f"{SYSTEM_PROMPT}\n\nЗапрос Носителя: {user_msg}"
        try:
            res = subprocess.run(
                [OPENCODE_BIN, "run", "-m", "opencode/deepseek-v4.1-flash-free", full_prompt],
                cwd=PROJECT_DIR,
                capture_output=True,
                text=True,
                timeout=120
            )
            reply = res.stdout.strip() or res.stderr.strip() or "Нет ответа от модели."
            self._send_json(200, {"reply": reply})
        except subprocess.TimeoutExpired:
            self._send_json(504, {"error": "Таймаут выполнения на ПК (более 2 минут)"})
        except Exception as e:
            self._send_json(500, {"error": str(e)})

if __name__ == "__main__":
    server = HTTPServer(("127.0.0.1", 8095), RayaHandler)
    print("Веб-шлюз Раи запущен на http://127.0.0.1:8095")
    server.serve_forever()
