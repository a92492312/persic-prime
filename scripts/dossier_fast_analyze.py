#!/usr/bin/env python3
"""Быстрый анализ последних 100 сообщений каждого чата Discord -> картотека досье.

Читает ~/.persic_prime/discord_live.json и discord_server.json, обновляет cards.json.
Без внешних моделей: статистика, темы, ссылки, манера письма, приметы участника.
"""
import collections
import datetime as dt
import json
import os
import re
import shutil
import time

BASE = os.path.expanduser("~/.persic_prime")
LIVE = os.path.join(BASE, "discord_live.json")
SERVER = os.path.join(BASE, "discord_server.json")
CARDS = os.path.join(BASE, "cards.json")
PER_CHANNEL = 100

STOP = set("""
и в во не что он на я с со как а то все она так его но да ты к у же вы за бы по
только ее мне было вот от меня еще нет о из ему теперь когда даже ну вдруг ли
если уже или ни быть был него до вас нибудь опять уж вам ведь там потом себя
ничего ей может они тут где есть надо ней для мы тебя их чем была сам чтоб без
будто чего раз тоже себе под будет ж тогда кто этот того потому этого какой
совсем ним здесь его is the and to of in you that it for on with this be are
""".split())

TOPIC_RULES = [
    ("игры/Наруто", r"наруто|наruto|minecraft|майнкрафт|майн|игр[аыу]|играть|стим|steam|кс|cs2|дота|roblox|роблокс"),
    ("мемы/гифки", r"мем|гифк|gif|klipy|tenor|смешн|ахах|хаха|ор[уy]|лол|кринж"),
    ("музыка", r"музык|песн|трек|spotify|саунд|бит|фонк|рэп"),
    ("техника/код", r"комп|пк|пкш|видюх|видеокарт|проц|код|программ|сервер|linux|линукс|python|баг|софт"),
    ("учёба/работа", r"уч[её]б|школ|универ|урок|дз|домашк|работ|зарплат|смен"),
    ("спорт/здоровье", r"спорт|качал|зал|бег|футбол|трениров|сон|спать|боле"),
    ("отношения/общение", r"привет|как дела|люблю|друг|друз|скучно|давай|го |пойд[её]м|общ"),
]
PROFANITY = r"бля|хуй|пизд|еба|еб[ао]|сук[аи]|нахуй|заеб|блять|мраз|долбо|пидр|гандон|шлюх|говн|жоп|муд[ао]|дур[ао]|иди нах|пош[её]л"
SMELL = r"(?:^|\s)(?:я|мы|мне|меня|у меня)\s+[^.!?\n]{3,40}"

def ts_ms(m):
    try:
        return int(m.get("ts") or 0)
    except Exception:
        return 0

def ts_text(ms):
    try:
        return dt.datetime.fromtimestamp(ms / 1000).strftime("%Y-%m-%d %H:%M")
    except Exception:
        return ""

def clean_text(s):
    s = re.sub(r"https?://\S+", " [ссылка] ", s or "")
    return re.sub(r"\s+", " ", s).strip()

def load_json(path, default):
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except Exception:
        return default

def main():
    live = load_json(LIVE, {})
    server = load_json(SERVER, {})
    cards = load_json(CARDS, {})
    if not isinstance(cards, dict):
        cards = {}
    msgs = [m for m in live.get("messages", []) if isinstance(m, dict)]

    members = {}
    guilds_by_id = {}
    for g in server.get("guilds", []):
        guilds_by_id[str(g.get("id"))] = g
        for mem in g.get("members", []):
            members[str(mem.get("id"))] = (g, mem)
            # имя -> участник (для старых сообщений без id)
            for key in (mem.get("display"), mem.get("nick"), mem.get("name"), mem.get("global_name")):
                if key:
                    members.setdefault("name:" + str(key).lower().split("#")[0], (g, mem))

    # Последние 100 сообщений в каждом канале (чат = channel_id)
    by_channel = collections.defaultdict(list)
    for m in msgs:
        by_channel[str(m.get("channel_id") or m.get("channel_name") or "?")].append(m)
    sampled = []
    stats_channels = {}
    for cid, items in by_channel.items():
        items.sort(key=ts_ms)
        last = items[-PER_CHANNEL:]
        sampled.extend(last)
        stats_channels[cid] = (len(items), len(last), items[-1].get("channel_name") or cid)

    by_author = collections.defaultdict(list)
    for m in sampled:
        if m.get("author_bot") is True or str(m.get("author_bot")).lower() == "true":
            continue
        aid = str(m.get("author_id") or "").strip()
        aname = (m.get("author_name") or "").strip()
        if not aname and not aid:
            continue
        if aid.lower() == "test" or aname.lower() == "test":
            continue
        key = aid or ("name:" + aname.lower())
        by_author[key].append(m)

    # Существующие карточки: ID -> ключ
    id_re = re.compile(r"ID\s+(\d{5,})")
    card_by_id = {}
    card_by_name = {}
    for cname, cdata in list(cards.items()):
        card_by_name[cname.strip().lower()] = cname
        mm = id_re.search(str(cdata.get("notes", "")))
        if mm:
            card_by_id[mm.group(1)] = cname

    now = time.time()
    updated = []
    for author_key, msgs_a in by_author.items():
        msgs_a.sort(key=ts_ms)
        aid = str(msgs_a[-1].get("author_id") or "").strip()
        aname = (msgs_a[-1].get("author_name") or "").strip()
        info = members.get(aid) or members.get("name:" + aname.lower().split("#")[0])
        guild, mem = info if info else ({}, {})
        display = (mem.get("display") or mem.get("nick") or mem.get("global_name") or aname or "Неизвестный").strip()
        tag = mem.get("name") or msgs_a[-1].get("author_tag") or aname

        # Находим существующую карточку по ID или имени
        card_key = card_by_id.get(aid) or card_by_name.get(display.lower()) or card_by_name.get(aname.lower())
        if card_key is None:
            card_key = display
            # избегаем совпадения имён разных людей
            if card_key in cards and id_re.search(str(cards[card_key].get("notes", ""))) and aid not in str(cards[card_key].get("notes", "")):
                card_key = f"{display} ({aid[-4:]})"

        # Статистика по сообщениям
        texts = []
        links, domains, attachments, all_words, emojis = [], [], [], [], []
        caps_chars = alpha_chars = exclam = questions = profane = mentions = 0
        night = 0
        channel_counts = collections.Counter()
        for m in msgs_a:
            raw = str(m.get("content") or "")
            if not raw.strip():
                continue
            texts.append(raw)
            t = clean_text(raw)
            channel_counts[str(m.get("channel_name") or m.get("channel_id") or "чат")] += 1
            for u in re.findall(r"https?://\S+", raw):
                links.append(u)
                dom = re.sub(r"^https?://(www\.)?", "", u).split("/")[0]
                domains.append(dom)
            attachments += [a for a in str(m.get("attachments") or "").split(",") if a]
            alpha = re.findall(r"[A-Za-zА-Яа-яЁё]", t)
            alpha_chars += len(alpha)
            caps_chars += sum(1 for ch in alpha if ch.isupper())
            exclam += t.count("!")
            questions += t.count("?")
            mentions += len(m.get("mentions") or []) if isinstance(m.get("mentions"), list) else str(m.get("mentions") or "").count("@")
            if re.search(PROFANITY, t, re.I):
                profane += 1
            try:
                hour = dt.datetime.fromtimestamp(int(m.get("ts") or 0) / 1000).hour
                if 0 <= hour < 6:
                    night += 1
            except Exception:
                pass
            for w in re.findall(r"[A-Za-zА-Яа-яЁё0-9]{3,}", t.lower()):
                if w not in STOP and not w.isdigit():
                    all_words.append(w)
            emojis += re.findall(r"[\U0001F300-\U0001FAFF\u2600-\u27BF]", raw)

        nonempty = len(texts)
        total_msgs = len(msgs_a)
        total_chars = sum(len(t) for t in texts)
        avg_len = total_chars / max(1, nonempty)
        top_words = [w for w, _ in collections.Counter(all_words).most_common(8)]
        top_domains = [d for d, _ in collections.Counter(domains).most_common(4)]
        top_emojis = [e for e, _ in collections.Counter(emojis).most_common(5)]
        top_channels = [c for c, _ in channel_counts.most_common(3)]
        joined_text = " ".join(texts)
        topics = []
        for topic, rx in TOPIC_RULES:
            hits = len(re.findall(rx, joined_text, re.I))
            if hits >= 2:
                topics.append((topic, hits))
        topics.sort(key=lambda x: -x[1])

        traits = []
        if nonempty == 0:
            traits.append("текстовых сообщений нет (только вложения/гифки)")
        else:
            if avg_len < 25:
                traits.append("пишет коротко и лаконично")
            elif avg_len > 140:
                traits.append("пишет длинными развёрнутыми сообщениями")
            else:
                traits.append("средняя длина сообщений ~%d символов" % round(avg_len))
        if nonempty > 0 and links:
            traits.append("часто кидает ссылки/гифки (%d)" % len(links) + (": " + ", ".join(top_domains) if top_domains else ""))
        if attachments:
            traits.append("отправляет вложения (%d)" % len(attachments))
        if caps_chars / max(1, alpha_chars) > 0.35 and alpha_chars > 30:
            traits.append("любит КАПС")
        if questions >= max(2, total_msgs * 0.15):
            traits.append("часто задаёт вопросы")
        if exclam >= max(2, total_msgs * 0.2):
            traits.append("эмоциональная речь с восклицаниями")
        if profane >= 2:
            traits.append("в речи использует мат/грубые выражения (%d сообщ.)" % profane)
        if emojis and len(emojis) >= max(2, nonempty * 0.2):
            traits.append("активно ставит эмодзи " + " ".join(top_emojis))
        if night >= max(2, total_msgs * 0.2):
            traits.append("часто сидит ночью (00:00–06:00)")
        if topics:
            traits.append("темы: " + ", ".join(t for t, _ in topics[:3]))
        if top_words:
            traits.append("частые слова: " + ", ".join(top_words))
        if top_channels:
            traits.append("активен в каналах: " + ", ".join("#" + c for c in top_channels))

        # Приметы участника (из профиля Discord)
        roles = ", ".join(mem.get("roles") or []) or "нет"
        signs = []
        signs.append("человек" if not mem.get("bot") else "бот")
        if mem.get("status"):
            signs.append("статус: " + str(mem.get("status")))
        signs.append("роли: " + roles)
        if mem.get("top_role"):
            signs.append("главная роль: " + str(mem.get("top_role")))
        if mem.get("created"):
            signs.append("аккаунт создан: " + str(mem.get("created")))
        if mem.get("joined"):
            signs.append("вступил: " + str(mem.get("joined")))
        if mem.get("voice"):
            signs.append("голосовой канал: " + str(mem.get("voice")))
        if mem.get("activity"):
            act = re.sub(r"\s+", " ", str(mem.get("activity")))[:120]
            signs.append("активность: " + act)
        if display and aname and display.lower() != aname.lower():
            signs.append("отображается как: " + aname)

        guild_name = guild.get("name") or msgs_a[-1].get("guild_name") or "Discord"
        guild_roles = ", ".join(mem.get("roles") or []) if mem else ""
        role_card = "Discord · " + str(guild_name)
        if guild_roles:
            role_card += " · " + guild_roles.split(",")[0].strip()

        last_seen = ts_text(ts_ms(msgs_a[-1]))
        old = cards.get(card_key, {}) if isinstance(cards.get(card_key), dict) else {}
        old_notes = str(old.get("notes") or "")
        kept_lines = []
        for line in old_notes.splitlines():
            ls = line.strip()
            if not ls:
                continue
            if ls.startswith("•") or ls.startswith("Discord:") or ls.startswith("ОСОБЫЕ ПРИМЕТЫ:"):
                continue
            if ls.startswith("Наблюдения:") or ls.startswith("Быстрый анализ:"):
                continue
            kept_lines.append(ls)

        header = f"• Discord: {display} (@{str(tag).split('#')[0]}) · ID {aid} · {guild_name}"
        lines = [header, "ОСОБЫЕ ПРИМЕТЫ: " + "; ".join(signs)]
        lines += kept_lines
        lines.append("Быстрый анализ: " + "; ".join(traits) + ".")
        notes = "\n".join(lines)

        cards[card_key] = {
            "last_seen": last_seen or old.get("last_seen", ""),
            "notes": notes,
            "role": old.get("role") or role_card,
            "trust": old.get("trust") or ("100%" if mem.get("id") and str(guild.get("owner")) == str(mem.get("id")) else "наблюдение"),
        }
        updated.append(card_key)

    backup_dir = os.path.join(os.path.dirname(CARDS), "backups", dt.datetime.now().strftime("%Y%m%d_%H%M%S"))
    os.makedirs(backup_dir, exist_ok=True)
    if os.path.exists(CARDS):
        shutil.copy2(CARDS, os.path.join(backup_dir, "cards.json"))
    tmp = CARDS + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(cards, f, ensure_ascii=False, indent=2)
    os.replace(tmp, CARDS)

    print(f"Каналов: {len(stats_channels)}, проанализировано сообщений: {len(sampled)} (по {PER_CHANNEL} на чат)")
    print(f"Людей в выборке: {len(updated)}, всего карточек: {len(cards)}")
    for name in sorted(updated):
        c = cards[name]
        obs = [l for l in c["notes"].splitlines() if l.startswith("Быстрый анализ:")][-1]
        print(f"- {name}: {obs[len('Быстрый анализ: '):][:150]}")

if __name__ == "__main__":
    main()
