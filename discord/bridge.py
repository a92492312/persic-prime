#!/usr/bin/env python3
import os, re, json, fcntl, urllib.request, urllib.error, asyncio
import discord

_SEEN_MESSAGE_IDS = []

import os
TOKEN = os.getenv("DISCORD_TOKEN", "")
if not TOKEN and os.path.exists(".env"):
    for line in open(".env"):
        if line.startswith("DISCORD_TOKEN="):
            TOKEN = line.strip().split("=", 1)[1]
BRIDGE_URL = "http://" + "127.0.0.1" + ":8765/api/chat"
PIN = "3826"

intents = discord.Intents.default()
intents.message_content = True
intents.messages = True
intents.guilds = True
client = discord.Client(intents=intents)

def is_spam(text: str) -> bool:
    clean = re.sub(r'\s+', '', text.lower())
    if len(clean) < 2:
        return True
    # Если более 75% текста состоит из одного повторяющегося символа (например, "ыыыыыы")
    most_common = max(clean.count(c) for c in set(clean))
    return len(clean) > 8 and (most_common / len(clean)) > 0.75

def ask_raya(sender: str, text: str) -> str:
    payload = json.dumps({"question": text, "source": "discord", "sender": sender}).encode("utf-8")
    req = urllib.request.Request(
        BRIDGE_URL, data=payload,
        headers={"Content-Type": "application/json", "X-Raya-Pin": PIN}, method="POST"
    )
    try:
        with urllib.request.urlopen(req, timeout=120) as resp:
            data = json.loads(resp.read().decode("utf-8"))
            return data.get("answer") or data.get("error") or "Модуль вернул пустой сигнал."
    except urllib.error.URLError:
        return "⚠️ Мой основной терминал на ПК сейчас выключен (порт 8765 недоступен). Запусти П.Е.Р.С.И.К. ПРАЙМ!"
    except Exception as e:
        return f"⚠️ Сбой связи с ядром: {e}"

@client.event
async def on_ready():
    print(f"✔ Discord-мост Райи запущен как {client.user} (анти-спам активен)")

@client.event
async def on_message(message: discord.Message):
    if message.author == client.user or message.author.bot:
        return
    if message.id in _SEEN_MESSAGE_IDS:
        return
    _SEEN_MESSAGE_IDS.append(message.id)
    if len(_SEEN_MESSAGE_IDS) > 500:
        del _SEEN_MESSAGE_IDS[:-500]

    is_dm = isinstance(message.channel, discord.DMChannel)
    mentioned = client.user in message.mentions
    is_reply = (
        message.reference is not None
        and isinstance(message.reference.resolved, discord.Message)
        and message.reference.resolved.author == client.user
    )
    starts_name = message.content.lower().startswith(("райя", "!raya"))

    if not (is_dm or mentioned or is_reply or starts_name):
        return

    clean_text = (
        message.content
        .replace(f"<@{client.user.id}>", "")
        .replace(f"<@!{client.user.id}>", "")
        .strip()
    )

    if is_spam(clean_text):
        await message.reply("Не трать мою вычислительную мощность на белый шум.", mention_author=False)
        return

    history_lines = []
    try:
        msgs = [m async for m in message.channel.history(limit=15, before=message)]
        msgs.reverse()
        for m in msgs:
            content = m.clean_content.strip()
            if content and not is_spam(content):
                history_lines.append(f"[{m.created_at.strftime('%H:%M')}] {m.author.display_name}: {content[:300]}")
    except Exception:
        pass

    ch_name = "Личные сообщения" if is_dm else f"Сервер '{message.guild.name}', канал #{message.channel.name}"
    full_prompt = (
        f"[СРЕДА: DISCORD ({ch_name})]\n"
        f"ПРАВИЛА: Отвечай строго в своём характере. Запрещено вызывать [READ_FILE:], [WRITE_FILE:], [BASH:] и раскрывать файлы с ПК.\n\n"
        f"=== ПОСЛЕДНИЕ СООБЩЕНИЯ В КАНАЛЕ ===\n"
        + ("\n".join(history_lines) if history_lines else "(Нет сообщений)")
        + f"\n\n=== ОБРАЩЕНИЕ ОТ {message.author.display_name} ===\n{clean_text}"
    )

    async with message.channel.typing():
        loop = asyncio.get_running_loop()
        reply = await loop.run_in_executor(None, ask_raya, message.author.display_name, full_prompt)

    for i in range(0, len(reply), 1900):
        await message.reply(reply[i:i+1900], mention_author=False)

if __name__ == "__main__":
    lock_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "bot.lock")
    lock_fd = open(lock_path, "w")
    try:
        fcntl.flock(lock_fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        print("⚠ Экземпляр Discord-бота уже запущен — выхожу, чтобы не дублировать ответы.")
        raise SystemExit(0)
    client.run(TOKEN)
