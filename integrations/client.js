// Пример для браузера / Node.js / Electron-приложения
const RAYA_URL = "http://127.0.0.1:8765/v1/chat/completions";
const RAYA_PIN = "3826";

export async function askRaya(text) {
  const res = await fetch(RAYA_URL, {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      "Authorization": `Bearer ${RAYA_PIN}`,
    },
    body: JSON.stringify({
      model: "raya-prime",
      messages: [{ role: "user", content: text }],
    }),
  });
  const data = await res.json();
  return data.choices?.[0]?.message?.content ?? "Нет ответа";
}
