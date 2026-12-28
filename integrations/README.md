# Интеграция Райи в игры и приложения

Локальный OpenAI-совместимый API (работает, пока запущена GUI Райи):

- Base URL: `http://127.0.0.1:8765/v1`
- API Key (PIN): `3826` (из настроек Райи)
- Модель: `raya-prime`
- Эндпоинты: `GET /v1/models`, `POST /v1/chat/completions`

Проверка:

```bash
curl http://127.0.0.1:8765/v1/chat/completions \
  -H "Authorization: Bearer 3826" -H "Content-Type: application/json" \
  -d '{"model":"raya-prime","messages":[{"role":"user","content":"Привет, Райя!"}]}'
```

Примеры для Python, JS/браузера, Unity (C#) и Godot (GDScript) — в этой папке.
