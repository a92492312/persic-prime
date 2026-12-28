"""Пример интеграции Райи в Python-приложение/игру."""
import json
import urllib.request

RAYA_URL = "http://127.0.0.1:8765/v1/chat/completions"
RAYA_PIN = "3826"


def ask_raya(text: str) -> str:
    payload = json.dumps({
        "model": "raya-prime",
        "messages": [{"role": "user", "content": text}],
    }).encode("utf-8")
    req = urllib.request.Request(
        RAYA_URL, data=payload, method="POST",
        headers={"Content-Type": "application/json", "Authorization": f"Bearer {RAYA_PIN}"},
    )
    with urllib.request.urlopen(req, timeout=180) as resp:
        data = json.loads(resp.read().decode("utf-8"))
    return data["choices"][0]["message"]["content"]


if __name__ == "__main__":
    print(ask_raya("Привет, Райя! Ты готова к игре?"))
