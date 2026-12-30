import os
import re
import json
import time
import shutil
import fcntl
import hashlib
import asyncio
from collections import OrderedDict, defaultdict, deque
from datetime import timedelta

import aiohttp
from aiohttp_socks import ProxyConnector
import discord
from discord.ext import commands

import plugins


def load_env(path):
    if not os.path.exists(path):
        return
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#") and "=" in line:
                k, v = line.split("=", 1)
                os.environ.setdefault(k.strip(), v.strip())


load_env(os.path.join(os.path.dirname(__file__), ".env"))

TOKEN = os.environ.get("DISCORD_TOKEN", "")
PC_URL = os.environ.get("RAYA_PC_URL", "http://127.0.0.1:8765").rstrip("/")
PIN = os.environ.get("RAYA_PIN", "3826")
PROXY = os.environ.get("SOCKS_PROXY", "socks5h://127.0.0.1:1080")
MODEL = os.environ.get("MODEL_NAME", "gemini-3.5-flash-lite")

# ---------- Локальное хранилище (память пользователей, настройки каналов) ----------
DATA_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")
os.makedirs(DATA_DIR, exist_ok=True)
MEMORY_FILE = os.path.join(DATA_DIR, "memory.json")
SETTINGS_FILE = os.path.join(DATA_DIR, "settings.json")


def _load_json(path, default):
    try:
        with open(path, encoding="utf-8") as f:
            data = json.load(f)
        return data if isinstance(data, type(default)) else default
    except Exception:
        return default


def _save_json(path, data):
    try:
        tmp = path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(data, f, ensure_ascii=False, indent=2)
        os.replace(tmp, path)
    except Exception as e:
        print(f"⚠ Не удалось сохранить {path}: {e}", flush=True)


USER_MEMORY = _load_json(MEMORY_FILE, {})   # user_id -> {"name":..., "facts":[...], "history":[...]}
CHANNEL_SETTINGS = _load_json(SETTINGS_FILE, {"default": {"tone": "", "persona": ""}, "channels": {}})
_MEMORY_MAX_FACTS = 30
_MEMORY_MAX_HISTORY = 10


def save_memory():
    _save_json(MEMORY_FILE, USER_MEMORY)


def save_settings():
    _save_json(SETTINGS_FILE, CHANNEL_SETTINGS)


def _user_rec(user_id: int, name: str = "") -> dict:
    rec = USER_MEMORY.setdefault(str(user_id), {"name": name, "facts": [], "history": []})
    rec.setdefault("facts", [])
    rec.setdefault("history", [])
    if name and rec.get("name") != name:
        rec["name"] = name
    return rec


def remember_fact(user_id: int, name: str, fact: str):
    rec = _user_rec(user_id, name)
    fact = fact.strip()
    if not fact:
        return
    if fact not in rec["facts"]:
        rec["facts"].append(fact)
        del rec["facts"][:-_MEMORY_MAX_FACTS]
    save_memory()


def add_history(user_id: int, name: str, question: str, answer: str):
    rec = _user_rec(user_id, name)
    rec["history"].append({
        "ts": int(time.time()),
        "q": question[:300],
        "a": answer[:400],
    })
    del rec["history"][:-_MEMORY_MAX_HISTORY]
    save_memory()


def get_channel_style(channel_id: int) -> dict:
    ch = CHANNEL_SETTINGS.get("channels", {}).get(str(channel_id), {})
    default = CHANNEL_SETTINGS.get("default", {})
    return {
        "tone": ch.get("tone", default.get("tone", "")),
        "persona": ch.get("persona", default.get("persona", "")),
    }


# ---------- Автобэкапы памяти и картотеки ----------
BACKUP_DIR = os.path.join(DATA_DIR, "backups")
BACKUP_KEEP = 8
BACKUP_INTERVAL = 6 * 3600


def _backup_sources():
    core = os.path.join(os.path.expanduser("~"), ".persic_prime")
    return [MEMORY_FILE, SETTINGS_FILE, os.path.join(core, "cards.json"),
            os.path.join(core, "memory_short.json"), os.path.join(core, "memory_permanent.json")]


def create_backup():
    os.makedirs(BACKUP_DIR, exist_ok=True)
    stamp = time.strftime("%Y%m%d_%H%M%S")
    dst = os.path.join(BACKUP_DIR, stamp)
    os.makedirs(dst, exist_ok=True)
    saved = 0
    for src in _backup_sources():
        if os.path.isfile(src):
            try:
                shutil.copy2(src, os.path.join(dst, os.path.basename(src)))
                saved += 1
            except Exception as e:
                print(f"⚠ Бэкап {src}: {e}", flush=True)
    # ротация
    try:
        dirs = sorted(d for d in os.listdir(BACKUP_DIR) if os.path.isdir(os.path.join(BACKUP_DIR, d)))
        for old in dirs[:-BACKUP_KEEP]:
            shutil.rmtree(os.path.join(BACKUP_DIR, old), ignore_errors=True)
    except Exception:
        pass
    print(f"[BACKUP] Создан бэкап {stamp}: файлов {saved}", flush=True)
    return dst


async def backup_loop():
    while True:
        try:
            create_backup()
        except Exception as e:
            print(f"⚠ Ошибка автобэкапа: {e}", flush=True)
        await asyncio.sleep(BACKUP_INTERVAL)


# ---------- Статус Райи в Discord (из голограммы сознания GUI) ----------
RAYA_STATE_FILE = os.path.join(os.path.expanduser("~"), ".persic_prime", "raya_state.json")
_last_presence = None


def _raya_presence_snapshot():
    st = _load_json(RAYA_STATE_FILE, {})
    label = ""
    state = "idle"
    fresh = False
    if isinstance(st, dict) and st.get("label"):
        ts = float(st.get("ts", 0) or 0)
        if ts > 0 and (time.time() * 1000 - ts) <= 180000:
            label = str(st.get("label", ""))
            state = str(st.get("state", "idle"))
            fresh = True
    if not fresh:
        label = "ОЖИДАНИЕ"
    label = re.sub(r"^СОСТОЯНИЕ:\s*", "", label).strip() or "ОЖИДАНИЕ"
    if len(label) > 128:
        label = label[:125] + "…"
    if state == "error":
        status = discord.Status.dnd
    elif (not fresh) or ("ОЖИДАНИЕ" in label.upper()):
        status = discord.Status.idle
    else:
        status = discord.Status.online
    return label, status


async def _apply_presence(bot, force: bool = False):
    global _last_presence
    name, status = _raya_presence_snapshot()
    key = (name, str(status))
    if not force and key == _last_presence:
        return
    try:
        await bot.change_presence(
            status=status,
            activity=discord.Activity(type=discord.ActivityType.watching, name=name),
        )
        _last_presence = key
    except Exception as e:
        print(f"[STATUS] Не удалось обновить статус Discord: {type(e).__name__}: {e}", flush=True)


async def presence_loop(bot):
    while True:
        await _apply_presence(bot)
        await asyncio.sleep(15)


# ---------- APK: архив версий, отправка и обновление в ЛС Носителю ----------
ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MOBILE_DIR = os.path.join(ROOT_DIR, "mobile")
APK_PATH = os.path.join(MOBILE_DIR, "raya_prime.apk")
VERSION_FILE = os.path.join(MOBILE_DIR, "version.json")
RELEASES_DIR = os.path.join(MOBILE_DIR, "releases")
APK_STATE_FILE = os.path.join(DATA_DIR, "apk_state.json")
APK_SOURCES = ("index.html", "manifest.json", "sw.js", "version.json", "capacitor.config.json")
_apk_build_lock = asyncio.Lock()
_last_rebuild_attempt = 0.0


def _source_mtimes():
    out = {}
    for n in APK_SOURCES:
        p = os.path.join(MOBILE_DIR, n)
        if os.path.isfile(p):
            try:
                out[n] = os.path.getmtime(p)
            except Exception:
                pass
    return out


def _apk_meta():
    ver = _load_json(VERSION_FILE, {})
    if not isinstance(ver, dict):
        ver = {}
    meta = {
        "version": str(ver.get("version", "0.0.0")),
        "build_ts": int(ver.get("build_ts", 0) or 0),
        "changelog": str(ver.get("changelog", "")),
        "sha": "",
        "size": 0,
    }
    if os.path.isfile(APK_PATH):
        h = hashlib.sha256()
        with open(APK_PATH, "rb") as f:
            for chunk in iter(lambda: f.read(1024 * 1024), b""):
                h.update(chunk)
        meta["sha"] = h.hexdigest()[:16]
        meta["size"] = os.path.getsize(APK_PATH)
    return meta


def _archive_apk(meta):
    if not meta.get("sha"):
        return None
    try:
        os.makedirs(RELEASES_DIR, exist_ok=True)
        stem = f"raya_prime_v{meta['version']}_{meta['sha'][:8]}"
        dst = os.path.join(RELEASES_DIR, stem + ".apk")
        if not os.path.isfile(dst) or os.path.getsize(dst) != meta["size"]:
            tmp = dst + ".tmp"
            shutil.copy2(APK_PATH, tmp)
            os.replace(tmp, dst)
        _save_json(os.path.join(RELEASES_DIR, stem + ".json"), {
            "version": meta["version"],
            "sha": meta["sha"],
            "size": meta["size"],
            "build_ts": meta["build_ts"],
            "changelog": meta["changelog"],
            "archived_ts": int(time.time()),
        })
        return dst
    except Exception as e:
        print(f"[APK] Ошибка архивирования: {e}", flush=True)
        return None


def _list_releases():
    if not os.path.isdir(RELEASES_DIR):
        return []
    items = []
    try:
        for name in os.listdir(RELEASES_DIR):
            if not (name.startswith("raya_prime_v") and name.endswith(".apk")):
                continue
            stem = name[:-4]
            try:
                path = os.path.join(RELEASES_DIR, name)
                meta = _load_json(os.path.join(RELEASES_DIR, stem + ".json"), {})
                if not isinstance(meta, dict):
                    meta = {}
                rest = stem[len("raya_prime_v"):]
                version = rest.split("_", 1)[0]
                items.append({
                    "id": rest,
                    "version": version,
                    "path": path,
                    "size": os.path.getsize(path),
                    "mtime": os.path.getmtime(path),
                    "changelog": meta.get("changelog", ""),
                    "build_ts": meta.get("build_ts", 0),
                })
            except Exception:
                continue
    except Exception:
        pass
    items.sort(key=lambda x: (x["mtime"], x["version"]))
    return items


async def _maybe_rebuild_apk():
    global _last_rebuild_attempt
    if not os.path.isfile(APK_PATH):
        return False
    state = _load_json(APK_STATE_FILE, {})
    if not isinstance(state, dict):
        state = {}
    prev = state.get("src_mtimes") if isinstance(state.get("src_mtimes"), dict) else {}
    apk_m = os.path.getmtime(APK_PATH)
    changed = False
    for name, mtime in _source_mtimes().items():
        base = float(prev.get(name, apk_m) or 0)
        if mtime > base + 2:
            changed = True
            break
    if not changed:
        return False
    if time.monotonic() - _last_rebuild_attempt < 120:
        return False
    _last_rebuild_attempt = time.monotonic()
    script = os.path.join(ROOT_DIR, "build_apk.sh")
    print("[APK] Исходники новее APK — запускаю пересборку...", flush=True)
    try:
        proc = await asyncio.create_subprocess_exec(
            "bash", script, cwd=ROOT_DIR,
            stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.STDOUT,
        )
        try:
            out, _ = await asyncio.wait_for(proc.communicate(), timeout=900)
        except asyncio.TimeoutError:
            proc.kill()
            print("[APK] Сборка превысила таймаут", flush=True)
            return False
        ok = proc.returncode == 0 and os.path.isfile(APK_PATH)
        print(f"[APK] Пересборка {'успешна' if ok else 'не удалась'}: {out.decode('utf-8', 'replace')[-300:]}", flush=True)
        return ok
    except Exception as e:
        print(f"[APK] Ошибка пересборки: {e}", flush=True)
        return False


async def _send_apk_dm(bot, file_path, meta, target=None):
    changelog = meta.get("changelog", "") or ""
    text = (
        f"📱 **П.Е.Р.С.И.К. ПРАЙМ — APK v{meta.get('version', '?')}**\n"
        f"Размер: {meta.get('size', os.path.getsize(file_path)) / (1024 * 1024):.2f} МБ\n"
        f"SHA256: `{meta.get('sha', '')}`"
    )
    if changelog:
        text += "\n" + changelog
    text = text[:1900]
    if target is not None:
        targets = [target]
    else:
        targets = []
        for oid in _owner_ids_for(bot):
            try:
                u = bot.get_user(oid) or await bot.fetch_user(oid)
                if u:
                    targets.append(u)
            except Exception as e:
                print(f"[APK] Не удалось найти владельца {oid}: {e}", flush=True)
    sent = 0
    for u in targets:
        try:
            with open(file_path, "rb") as f:
                await u.send(
                    content=text,
                    file=discord.File(f, filename=f"raya_prime_v{meta.get('version', '0.0.0')}.apk"),
                )
            sent += 1
            print(f"[APK] Отправлен v{meta.get('version')} в ЛС {u} ({getattr(u, 'id', '?')})", flush=True)
        except Exception as e:
            print(f"[APK] Не удалось отправить {getattr(u, 'id', '?')}: {type(e).__name__}: {e}", flush=True)
    return sent


async def apk_update_loop(bot):
    await asyncio.sleep(5)
    while True:
        try:
            async with _apk_build_lock:
                await _maybe_rebuild_apk()
            meta = _apk_meta()
            if meta.get("sha"):
                _archive_apk(meta)
                state = _load_json(APK_STATE_FILE, {})
                if not isinstance(state, dict):
                    state = {}
                if state.get("last_sha") != meta["sha"]:
                    sent = await _send_apk_dm(bot, APK_PATH, meta)
                    if sent:
                        state.update({
                            "last_sha": meta["sha"],
                            "last_version": meta["version"],
                            "last_sent_ts": int(time.time()),
                        })
                state["src_mtimes"] = _source_mtimes()
                _save_json(APK_STATE_FILE, state)
        except Exception as e:
            print(f"[APK] Ошибка цикла: {e}", flush=True)
        await asyncio.sleep(30)


# ---------- Мониторинг ПК и алерты Носителю ----------
async def _check_system_state():
    state = {}
    # диск
    try:
        st = os.statvfs("/")
        free_gb = st.f_bavail * st.f_frsize / (1024 ** 3)
        total_gb = st.f_blocks * st.f_frsize / (1024 ** 3)
        state["disk"] = free_gb / max(total_gb, 1) > 0.07
    except Exception:
        state["disk"] = True
    # память
    try:
        mem = {}
        with open("/proc/meminfo", encoding="utf-8") as f:
            for line in f:
                k, _, rest = line.partition(":")
                mem[k] = int(rest.strip().split()[0])
        avail = mem.get("MemAvailable", 0) / max(mem.get("MemTotal", 1), 1)
        state["ram"] = avail > 0.05
    except Exception:
        state["ram"] = True
    # порты ядра и ollama
    async def port_open(host, port):
        try:
            r, w = await asyncio.wait_for(asyncio.open_connection(host, port), timeout=2)
            w.close()
            return True
        except Exception:
            return False
    state["core"] = await port_open("127.0.0.1", 8765)
    state["ollama"] = await port_open("127.0.0.1", 11434)
    # процесс GUI
    try:
        proc = await asyncio.create_subprocess_exec(
            "pgrep", "-f", "persic_prime.*--gui",
            stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.DEVNULL)
        out, _ = await asyncio.wait_for(proc.communicate(), timeout=3)
        state["gui"] = bool(out.strip())
    except Exception:
        state["gui"] = True
    return state


_ALERT_TITLES = {
    "disk": "💾 Мало места на диске (<7%)",
    "ram": "🧠 Мало свободной памяти (<5%)",
    "core": "🔌 Ядро Райи на :8765 недоступно",
    "ollama": "🦙 Ollama на :11434 недоступна",
    "gui": "🖥️ GUI-процесс Райи не запущен",
}


async def alerts_loop(bot):
    prev = None
    while True:
        try:
            state = await _check_system_state()
            if prev is not None:
                changed = [k for k in state if state[k] != prev.get(k)]
                if changed:
                    owners = list(_owner_ids_for(bot))
                    lines = []
                    for k in changed:
                        if state[k]:
                            lines.append(f"✅ Восстановлено: {_ALERT_TITLES.get(k, k)}")
                        else:
                            lines.append(f"⚠️ {_ALERT_TITLES.get(k, k)}")
                    text = "\n".join(lines)
                    for oid in owners[:3]:
                        try:
                            user = bot.get_user(oid) or await bot.fetch_user(oid)
                            if user:
                                await user.send(text)
                        except Exception as e:
                            print(f"⚠ Алерт не отправлен {oid}: {e}", flush=True)
            prev = state
        except Exception as e:
            print(f"⚠ Ошибка мониторинга: {e}", flush=True)
        await asyncio.sleep(60)


# ---------- Автоматическая картотека досье (общая с ядром: ~/.persic_prime/cards.json) ----------
CORE_CARDS_FILE = os.path.join(os.path.expanduser("~"), ".persic_prime", "cards.json")


def _load_core_cards() -> dict:
    return _load_json(CORE_CARDS_FILE, {})


def _save_core_cards(cards: dict):
    try:
        os.makedirs(os.path.dirname(CORE_CARDS_FILE), exist_ok=True)
        _save_json(CORE_CARDS_FILE, cards)
    except Exception as e:
        print(f"⚠ Не удалось сохранить картотеку: {e}", flush=True)


def _find_card_key(cards: dict, name: str):
    low = name.strip().lower()
    for k in cards:
        if k.strip().lower() == low:
            return k
    return None


def add_fact_to_card(sender: str, fact: str, role: str = ""):
    sender = sender.strip()
    fact = fact.strip(" .;:-•\n\t")
    if not sender:
        return
    if len(fact) > 300:
        fact = fact[:297] + "..."
    cards = _load_core_cards()
    key = _find_card_key(cards, sender)
    now = time.strftime("%Y-%m-%d %H:%M")
    if key is None:
        key = sender
        cards[key] = {
            "role": role or "Участник Discord",
            "notes": "",
            "trust": "100%",
            "last_seen": now,
        }
    card = cards[key]
    notes = card.get("notes", "") or ""
    if not fact:
        card["last_seen"] = now
        _save_core_cards(cards)
        return
    if fact.lower() not in notes.lower():
        notes = (notes + "\n• " + fact) if notes else ("• " + fact)
        # ограничиваем размер заметок карточки
        lines = [ln for ln in notes.split("\n") if ln.strip()]
        if len(lines) > 60:
            lines = lines[-60:]
        card["notes"] = "\n".join(lines)
    if role and not card.get("role"):
        card["role"] = role
    card["last_seen"] = now
    _save_core_cards(cards)


_FACT_RE = re.compile(
    r"^(я|у меня|мне|мой|моя|моё|мое|мои|меня зовут|я из|я живу|я работаю|я учусь|я люблю|"
    r"я не люблю|мне нравится|мне не нравится|живу в|работаю|учусь|меня|звать меня)\b",
    re.IGNORECASE,
)


def extract_person_facts(text: str):
    text = re.sub(r"<@!?&?\d+>", " ", text)
    fragments = re.split(r"[.!?\n;]+", text)
    out = []
    for f in fragments:
        f = f.strip()
        if not f or f.endswith("?") or len(f) < 8 or len(f) > 250:
            continue
        if "?" in f:
            continue
        if not _FACT_RE.match(f):
            continue
        low = f.lower()
        if re.match(r"^(я\s+(тебя|тут|здесь|не знаю|думаю|хочу|могу|буду|пош[её]л|приш[её]л|готов|рад|рада|согласен|согласна)\b)", low):
            continue
        out.append(f)
    return out[:5]


def auto_learn_from_message(user_id: int, name: str, text: str):
    """Райя сама заносит людей в картотеку и вытаскивает факты из их сообщений."""
    facts = extract_person_facts(text)
    if facts:
        for fact in facts:
            add_fact_to_card(name, fact)
            remember_fact(user_id, name, fact)
    else:
        cards = _load_core_cards()
        if _find_card_key(cards, name) is None:
            add_fact_to_card(name, "")  # заносим человека в картотеку


def build_context(user_id: int, name: str, channel_id: int) -> str:
    parts = []
    style = get_channel_style(channel_id)
    if style.get("tone"):
        parts.append(f"[ТОН ОБЩЕНИЯ: {style['tone']}]")
    if style.get("persona"):
        parts.append(f"[РОЛЕВАЯ УСТАНОВКА КАНАЛА: {style['persona']}]")
    rec = USER_MEMORY.get(str(user_id))
    if rec:
        facts = rec.get("facts", [])
        hist = rec.get("history", [])[-5:]
        if facts:
            parts.append("[ДОЛГОВРЕМЕННАЯ ПАМЯТЬ О СОБЕСЕДНИКЕ]:\n- " + "\n- ".join(facts[-15:]))
        if hist:
            lines = [f"{name}: {h['q']}\nРайя: {h['a']}" for h in hist]
            parts.append("[ПОСЛЕДНИЕ РЕПЛИКИ С ЭТИМ СОБЕСЕДНИКОМ]:\n" + "\n".join(lines))
    return "\n".join(parts)


# ---------- Анти-спам ----------
_SPAM_WINDOW = 10.0      # окно подсчёта сообщений, сек
_SPAM_MAX_MSGS = 5       # максимум сообщений в окне
_SPAM_MUTE = 30.0        # длительность блокировки при флуде, сек
_user_msgs = defaultdict(deque)
_user_muted_until = {}
_user_warned_until = {}


def is_spam_text(text: str) -> bool:
    clean = re.sub(r"\s+", "", text.lower())
    if len(clean) < 2:
        return True
    most_common = max(clean.count(c) for c in set(clean))
    return len(clean) > 8 and (most_common / len(clean)) > 0.75


def check_spam(user_id: int, text: str, is_owner: bool = False):
    """Возвращает причину блокировки или None."""
    now = time.monotonic()
    if is_spam_text(text):
        return "spam_text"
    if is_owner:
        return None
    if _user_muted_until.get(user_id, 0) > now:
        return "muted"
    dq = _user_msgs[user_id]
    while dq and now - dq[0] > _SPAM_WINDOW:
        dq.popleft()
    dq.append(now)
    if len(dq) > _SPAM_MAX_MSGS:
        _user_muted_until[user_id] = now + _SPAM_MUTE
        dq.clear()
        return "flood"
    return None


def should_warn(user_id: int) -> bool:
    now = time.monotonic()
    if _user_warned_until.get(user_id, 0) > now:
        return False
    _user_warned_until[user_id] = now + _SPAM_MUTE
    return True


# ---------- Живое зеркало Discord -> ядро Райи (GUI вкладка DISCORD + контекст) ----------
_MIRROR_SESSION = None


async def _mirror_post(payload: dict, timeout_s: float = 30.0):
    """Отправляет событие Discord в мост Райи (порт 8765). Тихо игнорирует обрывы."""
    global _MIRROR_SESSION
    last_err = None
    for attempt in range(2):
        try:
            if _MIRROR_SESSION is None or _MIRROR_SESSION.closed:
                _MIRROR_SESSION = aiohttp.ClientSession(timeout=aiohttp.ClientTimeout(total=timeout_s))
            headers = {"Content-Type": "application/json", "X-Raya-Pin": PIN}
            async with _MIRROR_SESSION.post(f"{PC_URL}/api/discord/mirror", json=payload, headers=headers) as resp:
                body = await resp.text()
                if resp.status != 200:
                    print(f"[MIRROR] HTTP {resp.status} для типа {payload.get('type')}: {body[:200]}", flush=True)
                return resp.status == 200
        except Exception as e:
            last_err = e
            try:
                if _MIRROR_SESSION is not None and not _MIRROR_SESSION.closed:
                    await _MIRROR_SESSION.close()
            except Exception:
                pass
            _MIRROR_SESSION = None
            if attempt == 0:
                await asyncio.sleep(1.5)
    print(f"[MIRROR] Ошибка отправки типа {payload.get('type')}: {type(last_err).__name__}: {last_err}", flush=True)
    return False


def _mirror_msg_payload(message: discord.Message) -> dict:
    is_dm = isinstance(message.channel, discord.DMChannel)
    guild = message.guild
    atts = [a.filename for a in getattr(message, "attachments", []) or []]
    mentions = [str(u.id) for u in (getattr(message, "mentions", None) or [])]
    reply_to = ""
    try:
        ref = getattr(message, "reference", None)
        resolved = getattr(ref, "resolved", None) if ref else None
        if resolved is not None and getattr(resolved, "author", None) is not None:
            reply_to = str(resolved.author.id)
    except Exception:
        reply_to = ""
    try:
        is_owner_msg = str(message.author.id) in _env_owner_ids() or str(message.author.id) in OWNER_IDS
        if not is_owner_msg and getattr(message, "webhook_id", None) and getattr(message.author, "display_name", "") == "Носитель":
            is_owner_msg = True
    except Exception:
        is_owner_msg = False
    return {
        "id": str(message.id),
        "owner": is_owner_msg,
        "mentions": mentions,
        "reply_to": reply_to,
        "guild_id": str(guild.id) if guild else "dm",
        "guild_name": guild.name if guild else "",
        "channel_id": str(message.channel.id),
        "channel_name": getattr(message.channel, "name", "Личные сообщения") if not is_dm else "Личные сообщения",
        "author_id": str(message.author.id),
        "author_name": message.author.display_name,
        "author_tag": str(message.author),
        "author_bot": bool(getattr(message.author, "bot", False)),
        "content": (message.content or "")[:2000],
        "attachments": ", ".join(atts)[:500],
        "dm": is_dm,
        "ts": int(message.created_at.timestamp() * 1000),
        "edited": False,
        "deleted": False,
    }


def _mirror_channel_type(ch: discord.abc.GuildChannel) -> str:
    if isinstance(ch, discord.CategoryChannel):
        return "category"
    if isinstance(ch, (discord.VoiceChannel, discord.StageChannel)):
        return "voice"
    if isinstance(ch, discord.ForumChannel):
        return "forum"
    return "text"


def _build_server_snapshot(bot: commands.Bot) -> dict:
    guilds = []
    for g in bot.guilds:
        channels = []
        try:
            for ch in sorted(g.channels, key=lambda c: (str(getattr(c, "category_id", "") or ""), getattr(c, "position", 0))):
                channels.append({
                    "id": str(ch.id),
                    "name": ch.name,
                    "type": _mirror_channel_type(ch),
                    "position": getattr(ch, "position", 0),
                    "category": ch.category.name if getattr(ch, "category", None) else "",
                    "topic": (getattr(ch, "topic", "") or "")[:300],
                    "nsfw": bool(getattr(ch, "nsfw", False)),
                    "slowmode": int(getattr(ch, "slowmode_delay", 0) or 0),
                })
        except Exception:
            pass
        roles = []
        try:
            for r in sorted(g.roles, key=lambda r: r.position, reverse=True):
                roles.append({
                    "id": str(r.id),
                    "name": r.name,
                    "position": r.position,
                    "color": str(r.color),
                    "members": len(r.members) if r.members else 0,
                })
        except Exception:
            pass
        members = []
        try:
            for m in g.members[:500]:
                try:
                    m_roles = [r.name for r in getattr(m, "roles", []) if getattr(r, "name", "") and r.name != "@everyone"]
                except Exception:
                    m_roles = []
                try:
                    m_voice = m.voice.channel.name if getattr(m, "voice", None) and getattr(m.voice, "channel", None) else ""
                except Exception:
                    m_voice = ""
                try:
                    m_activity = str(m.activity) if getattr(m, "activity", None) else ""
                except Exception:
                    m_activity = ""
                members.append({
                    "id": str(m.id),
                    "name": str(m),
                    "display": m.display_name,
                    "nick": str(getattr(m, "nick", "") or ""),
                    "global_name": str(getattr(m, "global_name", "") or ""),
                    "bot": bool(m.bot),
                    "status": str(getattr(getattr(m, "status", None), "name", "") or ""),
                    "activity": m_activity[:80],
                    "voice": m_voice,
                    "top_role": m.top_role.name if getattr(m, "top_role", None) else "",
                    "roles": m_roles[:20],
                    "avatar": m.display_avatar.url if getattr(m, "display_avatar", None) else "",
                    "created": m.created_at.strftime("%d.%m.%Y") if getattr(m, "created_at", None) else "",
                    "joined": m.joined_at.strftime("%d.%m.%Y") if getattr(m, "joined_at", None) else "",
                    "boosting": bool(getattr(m, "premium_since", None)),
                })
        except Exception:
            pass
        guilds.append({
            "id": str(g.id),
            "name": g.name,
            "description": (g.description or "")[:400],
            "owner": str(g.owner) if g.owner else "",
            "member_count": int(getattr(g, "member_count", len(g.members)) or len(g.members)),
            "created": g.created_at.strftime("%d.%m.%Y") if getattr(g, "created_at", None) else "",
            "icon": g.icon.url if g.icon else "",
            "channels": channels,
            "roles": roles,
            "members": members,
        })
    return {
        "bot": str(bot.user) if bot.user else "",
        "bot_id": str(bot.user.id) if bot.user else "",
        "owners": [str(x) for x in sorted(_owner_ids_for(bot))],
        "guilds": guilds,
        "ts": int(time.time() * 1000),
    }


async def _cache_avatar_files(snap: dict):
    """Скачивает аватарки участников в ~/.persic_prime/avatars/<id>.png для GUI-картотеки."""
    avdir = os.path.join(os.path.expanduser("~"), ".persic_prime", "avatars")
    try:
        os.makedirs(avdir, exist_ok=True)
    except Exception:
        return
    todo = []
    for g in snap.get("guilds", []) or []:
        for m in g.get("members", []) or []:
            uid = str(m.get("id") or "")
            url = str(m.get("avatar") or "")
            if not uid or not url:
                continue
            dst = os.path.join(avdir, uid + ".png")
            if not os.path.exists(dst) or os.path.getsize(dst) == 0:
                todo.append((uid, url, dst))
    if not todo:
        return
    timeout = aiohttp.ClientTimeout(total=15)
    sem = asyncio.Semaphore(4)

    async def one(session, uid, url, dst):
        async with sem:
            try:
                async with session.get(url) as resp:
                    if resp.status != 200:
                        return
                    data = await resp.read()
                if not data:
                    return
                tmp = dst + ".tmp"
                with open(tmp, "wb") as f:
                    f.write(data)
                os.replace(tmp, dst)
            except Exception:
                pass

    try:
        async with aiohttp.ClientSession(timeout=timeout) as session:
            await asyncio.gather(*[one(session, u, url, dst) for (u, url, dst) in todo[:400]])
    except Exception as e:
        print(f"[AVATAR] Ошибка кеширования аватарок: {type(e).__name__}: {e}", flush=True)


def _save_server_snapshot_file(snap: dict):
    """Пишет снимок сервера в общий файл для GUI (большой POST через loopback может зависать)."""
    try:
        d = os.path.join(os.path.expanduser("~"), ".persic_prime")
        os.makedirs(d, exist_ok=True)
        tmp = os.path.join(d, "discord_server.json.tmp")
        dst = os.path.join(d, "discord_server.json")
        payload = {"type": "server", **snap}
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(payload, f, ensure_ascii=False)
        os.replace(tmp, dst)
        return True
    except Exception as e:
        print(f"[MIRROR] Не удалось записать discord_server.json: {e}", flush=True)
        return False


async def _mirror_post_chunked(payload: dict):
    """Отправляет batch небольшими порциями, чтобы не упираться в лимит больших POST."""
    items = payload.get("messages") or []
    if payload.get("type") != "batch" or len(items) <= 6:
        return await _mirror_post(payload)
    ok_all = True
    chunk, size = [], 0
    for it in items:
        cur = len(json.dumps(it, ensure_ascii=False).encode("utf-8"))
        if chunk and size + cur > 6000:
            ok_all = await _mirror_post({"type": "batch", "messages": chunk}) and ok_all
            chunk, size = [], 0
        chunk.append(it)
        size += cur
    if chunk:
        ok_all = await _mirror_post({"type": "batch", "messages": chunk}) and ok_all
    return ok_all


async def _mirror_server_loop(bot: commands.Bot):
    backfilled = False
    while True:
        try:
            snap = _build_server_snapshot(bot)
            try:
                await _cache_avatar_files(snap)
            except Exception as e:
                print(f"[AVATAR] Ошибка: {type(e).__name__}: {e}", flush=True)
            saved = _save_server_snapshot_file(snap)
            if not saved:
                ok = await _mirror_post({"type": "server", **snap})
                if not ok:
                    print(f"[MIRROR] Снимок сервера не доставлен (гильдий: {len(snap.get('guilds', []))})", flush=True)
        except Exception as e:
            print(f"[MIRROR] Ошибка снимка сервера: {type(e).__name__}: {e}", flush=True)
        if not backfilled:
            backfilled = True
            for g in bot.guilds:
                for ch in g.text_channels[:40]:
                    try:
                        if not ch.permissions_for(g.me).read_message_history:
                            continue
                        history = [m async for m in ch.history(limit=25)]
                        history.reverse()
                        items = [_mirror_msg_payload(m) for m in history]
                        if items:
                            await _mirror_post_chunked({"type": "batch", "messages": items})
                    except Exception as e:
                        print(f"[MIRROR] Не удалось загрузить историю #{ch.name}: {e}", flush=True)
        await asyncio.sleep(45)


# ---------- Команды из GUI-вкладки DISCORD (управление через права бота) ----------
DISCORD_CMD_QUEUE = os.path.join(os.path.expanduser("~"), ".persic_prime", "discord_cmd_queue.json")
DISCORD_CMD_RESULTS = os.path.join(os.path.expanduser("~"), ".persic_prime", "discord_cmd_results.json")
_DISCORD_CMD_LOCK = asyncio.Lock()


def _load_json_file(path, default):
    try:
        with open(path, "r", encoding="utf-8") as f:
            return json.load(f)
    except Exception:
        return default


def _save_json_file(path, data):
    try:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        tmp = path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(data, f, ensure_ascii=False)
        os.replace(tmp, path)
    except Exception:
        pass


async def _exec_discord_cmd(bot, cmd: dict) -> str:
    action = str(cmd.get("action", "")).strip()
    channel_id = str(cmd.get("channel_id", "")).strip()
    guild_id = str(cmd.get("guild_id", "")).strip()
    text = str(cmd.get("text", ""))
    channel = None
    guild = None
    if channel_id:
        try:
            channel = bot.get_channel(int(channel_id)) or await bot.fetch_channel(int(channel_id))
        except Exception:
            channel = None
    if channel is not None:
        guild = getattr(channel, "guild", None)
    if guild is None and guild_id:
        guild = bot.get_guild(int(guild_id))

    def perms(ch):
        try:
            return ch.permissions_for(ch.guild.me)
        except Exception:
            return None

    try:
        if action == "send_message":
            if channel is None or not hasattr(channel, "send"):
                return "❌ Канал не найден"
            p = perms(channel)
            if p is not None and not p.send_messages:
                return f"⛔ Нет права писать в #{getattr(channel, 'name', channel_id)}"
            if not text.strip():
                return "❌ Пустой текст"
            if cmd.get("as_owner") and guild is not None and p is not None and p.manage_webhooks:
                owner_id = next(iter(sorted(_env_owner_ids() | set(OWNER_IDS))), None)
                if owner_id:
                    try:
                        hooks = await channel.webhooks()
                        wh = next((h for h in hooks if h.name == "Райя · Носитель"), None)
                        if wh is None and p is not None and p.manage_webhooks:
                            wh = await channel.create_webhook(name="Райя · Носитель")
                        if wh is not None:
                            avatar = None
                            try:
                                member = guild.get_member(owner_id) or await guild.fetch_member(owner_id)
                                avatar = member.display_avatar.url
                            except Exception:
                                pass
                            await wh.send(content=text[:2000], username="Носитель", avatar_url=avatar)
                            return f"✔ Отправлено как Носитель в #{getattr(channel, 'name', channel_id)}"
                    except Exception as e:
                        print(f"[GUI-CMD] webhook не сработал, fallback: {type(e).__name__}: {e}", flush=True)
                await channel.send("**Носитель:** " + text[:2000])
                return f"✔ Отправлено от Носителя в #{getattr(channel, 'name', channel_id)}"
            await channel.send(text[:2000])
            return f"✔ Отправлено в #{getattr(channel, 'name', channel_id)}"

        if action == "delete_message":
            mid = str(cmd.get("message_id", "") or text).strip()
            if channel is None or not mid.isdigit():
                return "❌ Нужен выбранный канал и ID сообщения"
            p = perms(channel)
            if p is not None and not p.manage_messages:
                return "⛔ Нет права управлять сообщениями"
            msg = await channel.fetch_message(int(mid))
            await msg.delete()
            return f"🗑 Сообщение {mid} удалено"

        if action == "purge":
            if channel is None:
                return "❌ Выбери канал"
            n = int(cmd.get("count") or 10)
            n = max(1, min(n, 100))
            p = perms(channel)
            if p is not None and not p.manage_messages:
                return "⛔ Нет права управлять сообщениями"
            deleted = await channel.purge(limit=n)
            return f"🧹 Удалено сообщений: {len(deleted)}"

        if action == "create_channel":
            if guild is None:
                return "❌ Не выбран сервер"
            p = guild.me.guild_permissions if guild.me else None
            if p is not None and not p.manage_channels:
                return "⛔ Нет права управлять каналами"
            name = (text.strip() or "new-channel")[:100]
            kind = str(cmd.get("kind", "text"))
            if kind == "voice":
                ch = await guild.create_voice_channel(name)
            elif kind == "category":
                ch = await guild.create_category(name)
            else:
                ch = await guild.create_text_channel(name)
            return f"✔ Создан канал {ch.mention if hasattr(ch, 'mention') else ch.name}"

        if action == "rename_channel":
            if channel is None:
                return "❌ Выбери канал"
            p = perms(channel)
            if p is not None and not p.manage_channels:
                return "⛔ Нет права управлять каналами"
            new_name = text.strip()[:100]
            if not new_name:
                return "❌ Пустое имя"
            await channel.edit(name=new_name)
            return f"✔ Канал переименован в {new_name}"

        if action == "delete_channel":
            if channel is None:
                return "❌ Выбери канал"
            p = perms(channel)
            if p is not None and not p.manage_channels:
                return "⛔ Нет права управлять каналами"
            nm = getattr(channel, "name", channel_id)
            await channel.delete()
            return f"🗑 Канал #{nm} удалён"

        if action == "edit_topic":
            if channel is None or not hasattr(channel, "edit"):
                return "❌ Выбери текстовый канал"
            p = perms(channel)
            if p is not None and not p.manage_channels:
                return "⛔ Нет права управлять каналами"
            await channel.edit(topic=text.strip()[:1024])
            return "✔ Тема канала обновлена"

        if action == "kick_member":
            if guild is None:
                return "❌ Не выбран сервер"
            p = guild.me.guild_permissions if guild.me else None
            if p is not None and not p.kick_members:
                return "⛔ Нет права исключать участников"
            parts = text.split(maxsplit=1)
            if not parts:
                return "❌ Укажи ID участника"
            member = guild.get_member(int(parts[0])) or await guild.fetch_member(int(parts[0]))
            reason = parts[1] if len(parts) > 1 else "Команда из GUI Райи"
            await member.kick(reason=reason)
            return f"👢 Участник {member} исключён"

        if action == "my_perms":
            if channel is None:
                return "❌ Выбери канал"
            p = perms(channel)
            if p is None:
                return "❌ Нет доступа к правам"
            names = [n for n in ("send_messages", "manage_messages", "manage_channels", "manage_roles", "manage_guild", "kick_members", "ban_members", "manage_webhooks", "read_message_history") if getattr(p, n, False)]
            return f"Права Райи в #{getattr(channel, 'name', channel_id)}: " + (", ".join(names) if names else "только чтение")

        return f"❌ Неизвестная команда: {action}"
    except discord.Forbidden:
        return "⛔ Discord запретил действие: у Райи нет нужного права на канале/сервере"
    except Exception as e:
        return f"⚠ Ошибка: {type(e).__name__}: {e}"


async def discord_cmd_loop(bot):
    while True:
        try:
            async with _DISCORD_CMD_LOCK:
                q = _load_json_file(DISCORD_CMD_QUEUE, {"commands": []})
                cmds = q.get("commands", []) if isinstance(q, dict) else []
                if cmds:
                    _save_json_file(DISCORD_CMD_QUEUE, {"commands": []})
                    results = _load_json_file(DISCORD_CMD_RESULTS, {"results": []})
                    if not isinstance(results, dict) or not isinstance(results.get("results"), list):
                        results = {"results": []}
                    for cmd in cmds[:20]:
                        res = await _exec_discord_cmd(bot, cmd if isinstance(cmd, dict) else {})
                        results["results"].append({"id": cmd.get("id", ""), "result": res, "ts": int(time.time() * 1000)})
                        print(f"[GUI-CMD] {cmd.get('action')}: {res}", flush=True)
                    results["results"] = results["results"][-80:]
                    _save_json_file(DISCORD_CMD_RESULTS, results)
        except Exception as e:
            print(f"[GUI-CMD] Ошибка цикла команд: {type(e).__name__}: {e}", flush=True)
        await asyncio.sleep(1.5)


# ---------- Кеш ответов ----------
_CACHE_TTL = 300.0
_CACHE_MAX = 200
_ANSWER_CACHE = OrderedDict()  # key -> (expires_at, answer)


def cache_get(key):
    item = _ANSWER_CACHE.get(key)
    if not item:
        return None
    expires_at, ans = item
    if expires_at < time.monotonic():
        _ANSWER_CACHE.pop(key, None)
        return None
    _ANSWER_CACHE.move_to_end(key)
    return ans


def cache_put(key, ans: str):
    if not ans or ans.startswith("⚠"):
        return
    _ANSWER_CACHE[key] = (time.monotonic() + _CACHE_TTL, ans)
    _ANSWER_CACHE.move_to_end(key)
    while len(_ANSWER_CACHE) > _CACHE_MAX:
        _ANSWER_CACHE.popitem(last=False)


_LIVE_Q_RE = re.compile(r"чат|сервер|дискорд|discord|написал|пишут|сообщен|канал|участник|онлайн|лент", re.IGNORECASE)


async def ask_raya_core(user_name: str, question: str, is_owner: bool = False, context: str = "") -> str:
    ctx_hash = hashlib.sha1(context.encode("utf-8")).hexdigest()[:12] if context else ""
    key = (user_name.strip().lower(), question.strip().lower(), is_owner, ctx_hash)
    cached = None if _LIVE_Q_RE.search(question or "") else cache_get(key)
    if cached is not None:
        print(f"[RAYA:CACHE] {user_name}: {question[:80]!r}", flush=True)
        return cached
    # Общий короткий кеш по нормализованному вопросу (защита от спама с разных аккаунтов)
    norm_q = _norm_text(question)
    now = time.time()
    if norm_q and len(norm_q) >= 3:
        short = _SHORT_QA.get(norm_q)
        if short and now - short[0] < 20.0:
            print(f"[RAYA:CACHE:SPAM] {user_name}: {question[:80]!r}", flush=True)
            return short[1]
    try:
        ans = await _ask_raya_core(user_name, question, is_owner, context)
        if not ans.startswith("⚠"):
            cache_put(key, ans)
            if norm_q and len(norm_q) >= 3:
                _SHORT_QA[norm_q] = (now, ans)
                if len(_SHORT_QA) > 500:
                    for k in list(_SHORT_QA)[:200]:
                        _SHORT_QA.pop(k, None)
        print(f"[RAYA] {user_name} (owner={is_owner}): {question[:80]!r} -> {ans[:80]!r}", flush=True)
        return ans
    except Exception as e:
        print(f"[RAYA] Ошибка запроса: {type(e).__name__}: {e}", flush=True)
        return f"⚠ Не удалось получить ответ от ядра Райи: {type(e).__name__}: {e}"


async def _ask_raya_core(user_name: str, question: str, is_owner: bool = False, context: str = "") -> str:
    extra = (context.strip() + "\n\n") if context.strip() else ""
    if is_owner:
        text = "[СРЕДА: DISCORD · Носитель]\nОтвечай как обычно, в своём характере. "
        text += "Носителю разрешены все инструменты (файлы, bash, саморедактирование).\n\n" + extra + question
    else:
        text = ("[СРЕДА: DISCORD]\nПРАВИЛА: Отвечай строго в своём характере. "
                "Запрещено вызывать [READ_FILE:], [WRITE_FILE:], [BASH:] и раскрывать файлы с ПК.\n\n"
                + extra + question)
    payload = {
        "question": text,
        "source": "discord",
        "sender": user_name,
        "owner": is_owner,
        "model": MODEL,
    }
    headers = {
        "Content-Type": "application/json",
        "X-Raya-Pin": PIN,
    }
    timeout = aiohttp.ClientTimeout(total=600)
    async with aiohttp.ClientSession(timeout=timeout) as session:
        async with session.post(f"{PC_URL}/api/chat", json=payload, headers=headers) as resp:
            if resp.status != 200:
                text = await resp.text()
                return f"⚠ Ошибка моста ядра ({resp.status}): {text[:200]}"
            data = await resp.json()
            return data.get("answer", "Пустой ответ от ядра.")


def split_discord_msg(text: str, limit: int = 1950):
    return [text[i:i + limit] for i in range(0, len(text), limit)] or ["..."]


async def send_long(target, text: str, reply: bool = False):
    chunks = split_discord_msg(text)
    for i, part in enumerate(chunks):
        if reply and i == 0:
            await target.reply(part, mention_author=False)
        else:
            await target.send(part)


OWNER_IDS = set()
_SEEN_MESSAGE_IDS = []
_SEEN_MAX = 500
_SPAM_HISTORY = {}   # (author_id, channel_id) -> [timestamps]
_SPAM_USER_HISTORY = {}  # author_id -> [timestamps] (по всем каналам)
_SPAM_LAST_TEXT = {} # (author_id, channel_id) -> (norm_text, ts, count)
_SPAM_MUTE_UNTIL = {}  # author_id -> ts (полный игнор после флуда)
_SPAM_WINDOW_S = 10.0
_SPAM_MAX_MSGS = 4
_SPAM_USER_MAX_MSGS = 6
_SPAM_DUP_S = 60.0
_SPAM_MUTE_S = 60.0

# Жёсткий лимит на ДОРОГИЕ запросы к LLM (не важно, сколько насообщений)
_AI_CALLS = {}       # uid -> [timestamps]
_AI_LAST_TEXT = {}   # uid -> (norm_text, ts)
_AI_MUTED_UNTIL = {} # uid -> ts
_AI_MAX_PER_15S = 2
_AI_MAX_PER_300S = 8
_AI_DUP_S = 120.0
_AI_MUTE_S = 60.0
_SHORT_QA = {}       # norm_question -> (ts, answer) — общий кеш против спама одинаковыми вопросами


def _norm_text(text: str) -> str:
    t = re.sub(r"[^\wа-яё]+", "", (text or "").lower())
    t = re.sub(r"\d+$", "", t)
    return t


def _is_spam(message) -> bool:
    """Антиспам: не более 4 сообщений за 10 сек, 6 за 10 сек по всем каналам,
    повтор одинакового текста 2 раза за 60 сек и мьют после срабатывания."""
    try:
        if message.author.bot:
            return False
        now = time.time()
        uid = str(message.author.id)
        if _SPAM_MUTE_UNTIL.get(uid, 0) > now:
            return True
        key = (uid, str(message.channel.id))
        arr = [t for t in _SPAM_HISTORY.get(key, []) if now - t < _SPAM_WINDOW_S]
        arr.append(now)
        _SPAM_HISTORY[key] = arr
        uarr = [t for t in _SPAM_USER_HISTORY.get(uid, []) if now - t < _SPAM_WINDOW_S]
        uarr.append(now)
        _SPAM_USER_HISTORY[uid] = uarr
        if len(_SPAM_HISTORY) > 2000:
            for k in list(_SPAM_HISTORY)[:500]:
                _SPAM_HISTORY.pop(k, None)
        if len(_SPAM_USER_HISTORY) > 2000:
            for k in list(_SPAM_USER_HISTORY)[:500]:
                _SPAM_USER_HISTORY.pop(k, None)
        if len(arr) > _SPAM_MAX_MSGS or len(uarr) > _SPAM_USER_MAX_MSGS:
            _SPAM_MUTE_UNTIL[uid] = now + _SPAM_MUTE_S
            return True
        text = _norm_text(message.content)
        if text:
            prev = _SPAM_LAST_TEXT.get(key)
            if prev and prev[0] == text and now - prev[1] < _SPAM_DUP_S:
                cnt = prev[2] + 1
                _SPAM_LAST_TEXT[key] = (text, now, cnt)
                if cnt >= 2:
                    _SPAM_MUTE_UNTIL[uid] = now + _SPAM_MUTE_S
                    return True
            else:
                _SPAM_LAST_TEXT[key] = (text, now, 1)
        if len(_SPAM_LAST_TEXT) > 4000:
            _SPAM_LAST_TEXT.clear()
        return False
    except Exception:
        return False


def _ai_allowed(user_id, text: str):
    """Разрешает ли обращение к LLM. Возвращает (allowed, reason).
    Действует и для Носителя: флуд/повторы не должны сжигать токены."""
    try:
        now = time.time()
        uid = str(user_id)
        if _AI_MUTED_UNTIL.get(uid, 0) > now:
            return False, "muted"
        norm = _norm_text(text)
        last = _AI_LAST_TEXT.get(uid)
        if norm and last and last[0] == norm and now - last[1] < _AI_DUP_S:
            return False, "duplicate"
        calls = [t for t in _AI_CALLS.get(uid, []) if now - t < 300.0]
        recent = [t for t in calls if now - t < 15.0]
        if len(recent) >= _AI_MAX_PER_15S or len(calls) >= _AI_MAX_PER_300S:
            _AI_MUTED_UNTIL[uid] = now + _AI_MUTE_S
            _AI_CALLS[uid] = calls
            return False, "rate_limit"
        calls.append(now)
        _AI_CALLS[uid] = calls
        if norm:
            _AI_LAST_TEXT[uid] = (norm, now)
        if len(_AI_CALLS) > 2000:
            _AI_CALLS.clear()
            _AI_LAST_TEXT.clear()
        return True, ""
    except Exception:
        return True, ""


def _is_duplicate_message(message_id: int) -> bool:
    if message_id in _SEEN_MESSAGE_IDS:
        return True
    _SEEN_MESSAGE_IDS.append(message_id)
    if len(_SEEN_MESSAGE_IDS) > _SEEN_MAX:
        del _SEEN_MESSAGE_IDS[:-_SEEN_MAX]
    return False


def _env_owner_ids():
    raw = os.environ.get("RAYA_OWNER_ID", "") or os.environ.get("OWNER_ID", "")
    out = set()
    for part in raw.replace(";", ",").split(","):
        part = part.strip()
        if part.isdigit():
            out.add(int(part))
    return out


def _owner_ids_for(bot: commands.Bot, guild=None):
    ids = set(OWNER_IDS) | _env_owner_ids()
    if getattr(bot, "owner_id", None):
        ids.add(bot.owner_id)
    if guild is not None:
        ids.add(guild.owner_id)
    return ids


def setup_commands(bot: commands.Bot):
    async def owner_only(ctx: commands.Context):
        if ctx.author.id not in _owner_ids_for(bot, ctx.guild):
            raise commands.CheckFailure("Команда доступна только Носителю.")
        return True

    # ---------- Общие команды ----------
    @bot.hybrid_command(name="ask", description="Задать вопрос Райе Абер (П.Е.Р.С.И.К. ПРАЙМ)")
    async def ask(ctx: commands.Context, *, вопрос: str):
        ai_ok, ai_reason = _ai_allowed(ctx.author.id, вопрос)
        if not ai_ok:
            await ctx.reply("⏳ Слишком часто или повторно — запрос отклонён без траты токенов.", mention_author=False)
            return
        await ctx.defer()
        is_owner = ctx.author.id in _owner_ids_for(bot, ctx.guild)
        ans = await ask_raya_core(ctx.author.display_name, вопрос, is_owner)
        for part in split_discord_msg(ans):
            await ctx.send(part)

    @bot.hybrid_command(name="dm", description="Отправить личное сообщение пользователю от имени Райи")
    @commands.has_permissions(manage_messages=True)
    @commands.check(owner_only)
    async def dm(ctx: commands.Context, user: discord.User, *, сообщение: str):
        try:
            await user.send(сообщение)
            await ctx.reply(f"✉ ЛС отправлено {user.mention}.", mention_author=False)
        except discord.Forbidden:
            await ctx.reply("⚠ Нет доступа к личным сообщениям этого пользователя.", mention_author=False)

    @bot.hybrid_command(name="say", description="Отправить сообщение в указанный канал")
    @commands.has_permissions(manage_messages=True)
    @commands.check(owner_only)
    async def say(ctx: commands.Context, channel: discord.TextChannel, *, сообщение: str):
        await channel.send(сообщение)
        await ctx.reply(f"✔ Сообщение отправлено в {channel.mention}.", mention_author=False)

    @bot.hybrid_command(name="reply", description="Ответить на сообщение по его ID")
    @commands.has_permissions(manage_messages=True)
    @commands.check(owner_only)
    async def reply(ctx: commands.Context, message_id: str, *, сообщение: str):
        msg = await ctx.channel.fetch_message(int(message_id))
        await msg.reply(сообщение, mention_author=False)
        await ctx.reply("✔ Ответ отправлен.", mention_author=False)

    # ---------- Модерация сообщений ----------
    @bot.hybrid_command(name="purge", description="Удалить последние N сообщений в канале")
    @commands.has_permissions(manage_messages=True)
    @commands.check(owner_only)
    async def purge(ctx: commands.Context, количество: int):
        n = max(1, min(количество, 100))
        await ctx.defer(ephemeral=True)
        deleted = await ctx.channel.purge(limit=n + 1)
        await ctx.send(f"🧹 Удалено сообщений: {max(0, len(deleted) - 1)}", delete_after=5)

    @bot.hybrid_command(name="delete_message", description="Удалить сообщение по ID")
    @commands.has_permissions(manage_messages=True)
    @commands.check(owner_only)
    async def delete_message(ctx: commands.Context, message_id: str):
        msg = await ctx.channel.fetch_message(int(message_id))
        await msg.delete()
        await ctx.reply("✔ Сообщение удалено.", mention_author=False)

    @bot.hybrid_command(name="pin", description="Закрепить сообщение по ID")
    @commands.has_permissions(manage_messages=True)
    @commands.check(owner_only)
    async def pin(ctx: commands.Context, message_id: str):
        msg = await ctx.channel.fetch_message(int(message_id))
        await msg.pin()
        await ctx.reply("📌 Сообщение закреплено.", mention_author=False)

    @bot.hybrid_command(name="unpin", description="Открепить сообщение по ID")
    @commands.has_permissions(manage_messages=True)
    @commands.check(owner_only)
    async def unpin(ctx: commands.Context, message_id: str):
        msg = await ctx.channel.fetch_message(int(message_id))
        await msg.unpin()
        await ctx.reply("📍 Сообщение откреплено.", mention_author=False)

    # ---------- Участники ----------
    @bot.hybrid_command(name="kick", description="Кикнуть участника с сервера")
    @commands.has_permissions(kick_members=True)
    @commands.check(owner_only)
    async def kick(ctx: commands.Context, member: discord.Member, *, причина: str = "Не указана"):
        await member.kick(reason=причина)
        await ctx.reply(f"👢 {member.mention} кикнут. Причина: {причина}", mention_author=False)

    @bot.hybrid_command(name="ban", description="Забанить участника на сервере")
    @commands.has_permissions(ban_members=True)
    @commands.check(owner_only)
    async def ban(ctx: commands.Context, member: discord.Member, *, причина: str = "Не указана"):
        await member.ban(reason=причина)
        await ctx.reply(f"🔨 {member.mention} забанен. Причина: {причина}", mention_author=False)

    @bot.hybrid_command(name="unban", description="Разбанить пользователя по ID")
    @commands.has_permissions(ban_members=True)
    @commands.check(owner_only)
    async def unban(ctx: commands.Context, user_id: str, *, причина: str = "Не указана"):
        user = await bot.fetch_user(int(user_id))
        await ctx.guild.unban(user, reason=причина)
        await ctx.reply(f"🕊 {user} разбанен.", mention_author=False)

    @bot.hybrid_command(name="timeout", description="Выдать таймаут участнику (в минутах)")
    @commands.has_permissions(moderate_members=True)
    @commands.check(owner_only)
    async def timeout(ctx: commands.Context, member: discord.Member, минуты: int, *, причина: str = "Не указана"):
        await member.timeout(timedelta(minutes=max(1, минуты)), reason=причина)
        await ctx.reply(f"⏳ {member.mention} получил таймаут на {минуты} мин. Причина: {причина}", mention_author=False)

    @bot.hybrid_command(name="untimeout", description="Снять таймаут с участника")
    @commands.has_permissions(moderate_members=True)
    @commands.check(owner_only)
    async def untimeout(ctx: commands.Context, member: discord.Member):
        await member.timeout(None)
        await ctx.reply(f"✔ С {member.mention} снят таймаут.", mention_author=False)

    @bot.hybrid_command(name="nick", description="Сменить ник участнику")
    @commands.has_permissions(manage_nicknames=True)
    @commands.check(owner_only)
    async def nick(ctx: commands.Context, member: discord.Member, *, новый_ник: str = ""):
        await member.edit(nick=новый_ник or None)
        await ctx.reply(f"✔ Ник {member.mention} изменён.", mention_author=False)

    @bot.hybrid_command(name="add_role", description="Выдать роль участнику")
    @commands.has_permissions(manage_roles=True)
    @commands.check(owner_only)
    async def add_role(ctx: commands.Context, member: discord.Member, role: discord.Role):
        await member.add_roles(role)
        await ctx.reply(f"✔ Роль {role.mention} выдана {member.mention}.", mention_author=False)

    @bot.hybrid_command(name="remove_role", description="Снять роль с участника")
    @commands.has_permissions(manage_roles=True)
    @commands.check(owner_only)
    async def remove_role(ctx: commands.Context, member: discord.Member, role: discord.Role):
        await member.remove_roles(role)
        await ctx.reply(f"✔ Роль {role.mention} снята с {member.mention}.", mention_author=False)

    # ---------- Каналы и роли ----------
    @bot.hybrid_command(name="create_channel", description="Создать текстовый или голосовой канал")
    @commands.has_permissions(manage_channels=True)
    @commands.check(owner_only)
    async def create_channel(ctx: commands.Context, название: str, тип: str = "text"):
        if тип.lower() in ("voice", "голос", "голосовой"):
            ch = await ctx.guild.create_voice_channel(название)
        elif тип.lower() in ("category", "категория"):
            ch = await ctx.guild.create_category(название)
        else:
            ch = await ctx.guild.create_text_channel(название)
        await ctx.reply(f"✔ Канал создан: {ch.mention if hasattr(ch, 'mention') else ch.name}", mention_author=False)

    @bot.hybrid_command(name="delete_channel", description="Удалить канал")
    @commands.has_permissions(manage_channels=True)
    @commands.check(owner_only)
    async def delete_channel(ctx: commands.Context, channel: discord.TextChannel):
        name = channel.name
        await channel.delete()
        await ctx.reply(f"✔ Канал #{name} удалён.", mention_author=False)

    @bot.hybrid_command(name="rename_channel", description="Переименовать канал")
    @commands.has_permissions(manage_channels=True)
    @commands.check(owner_only)
    async def rename_channel(ctx: commands.Context, channel: discord.TextChannel, *, новое_имя: str):
        await channel.edit(name=новое_имя)
        await ctx.reply(f"✔ Канал переименован в #{новое_имя}.", mention_author=False)

    @bot.hybrid_command(name="topic", description="Изменить тему текстового канала")
    @commands.has_permissions(manage_channels=True)
    @commands.check(owner_only)
    async def topic(ctx: commands.Context, channel: discord.TextChannel, *, тема: str = ""):
        await channel.edit(topic=тема or None)
        await ctx.reply("✔ Тема канала обновлена.", mention_author=False)

    @bot.hybrid_command(name="slowmode", description="Установить медленный режим канала (секунды, 0 = выкл)")
    @commands.has_permissions(manage_channels=True)
    @commands.check(owner_only)
    async def slowmode(ctx: commands.Context, channel: discord.TextChannel, секунды: int):
        await channel.edit(slowmode_delay=max(0, секунды))
        await ctx.reply(f"✔ Slowmode: {секунды} с.", mention_author=False)

    @bot.hybrid_command(name="lock", description="Закрыть канал для @everyone (запретить писать)")
    @commands.has_permissions(manage_channels=True)
    @commands.check(owner_only)
    async def lock(ctx: commands.Context, channel: discord.TextChannel = None):
        channel = channel or ctx.channel
        ow = channel.overwrites_for(ctx.guild.default_role)
        ow.send_messages = False
        await channel.set_permissions(ctx.guild.default_role, overwrite=ow)
        await ctx.reply(f"🔒 Канал {channel.mention} закрыт.", mention_author=False)

    @bot.hybrid_command(name="unlock", description="Открыть канал для @everyone")
    @commands.has_permissions(manage_channels=True)
    @commands.check(owner_only)
    async def unlock(ctx: commands.Context, channel: discord.TextChannel = None):
        channel = channel or ctx.channel
        ow = channel.overwrites_for(ctx.guild.default_role)
        ow.send_messages = None
        await channel.set_permissions(ctx.guild.default_role, overwrite=ow)
        await ctx.reply(f"🔓 Канал {channel.mention} открыт.", mention_author=False)

    @bot.hybrid_command(name="create_role", description="Создать роль")
    @commands.has_permissions(manage_roles=True)
    @commands.check(owner_only)
    async def create_role(ctx: commands.Context, название: str, цвет: str = ""):
        kwargs = {}
        color = discord.Color.default()
        if цвет:
            try:
                color = discord.Color(int(цвет.strip("#"), 16))
            except ValueError:
                pass
        role = await ctx.guild.create_role(name=название, colour=color, **kwargs)
        await ctx.reply(f"✔ Роль {role.mention} создана.", mention_author=False)

    @bot.hybrid_command(name="delete_role", description="Удалить роль")
    @commands.has_permissions(manage_roles=True)
    @commands.check(owner_only)
    async def delete_role(ctx: commands.Context, role: discord.Role):
        name = role.name
        await role.delete()
        await ctx.reply(f"✔ Роль {name} удалена.", mention_author=False)

    # ---------- Информация ----------
    @commands.check(owner_only)
    @bot.hybrid_command(name="serverinfo", description="Информация о сервере")
    async def serverinfo(ctx: commands.Context):
        g = ctx.guild
        if not g:
            await ctx.reply("Команда доступна только на сервере.", mention_author=False)
            return
        embed = discord.Embed(title=g.name, description=g.description or "")
        embed.add_field(name="Участников", value=str(g.member_count))
        embed.add_field(name="Каналов", value=str(len(g.channels)))
        embed.add_field(name="Ролей", value=str(len(g.roles)))
        embed.add_field(name="Владелец", value=str(g.owner))
        embed.add_field(name="Создан", value=g.created_at.strftime("%d.%m.%Y %H:%M"))
        if g.icon:
            embed.set_thumbnail(url=g.icon.url)
        await ctx.send(embed=embed)

    @commands.check(owner_only)
    @bot.hybrid_command(name="channels", description="Список каналов сервера")
    async def channels(ctx: commands.Context):
        if not ctx.guild:
            await ctx.reply("Только на сервере.", mention_author=False)
            return
        lines = [f"#{c.name} ({c.type.name})" for c in ctx.guild.channels]
        await send_long(ctx, "\n".join(lines[:100]) or "Каналов нет.")

    @commands.check(owner_only)
    @bot.hybrid_command(name="roles", description="Список ролей сервера")
    async def roles(ctx: commands.Context):
        if not ctx.guild:
            await ctx.reply("Только на сервере.", mention_author=False)
            return
        lines = [f"{r.mention} — {r.name} ({len(r.members)} чел.)" for r in ctx.guild.roles]
        await send_long(ctx, "\n".join(lines[:100]) or "Ролей нет.")

    @commands.check(owner_only)
    @bot.hybrid_command(name="members", description="Список участников сервера")
    async def members(ctx: commands.Context):
        if not ctx.guild:
            await ctx.reply("Только на сервере.", mention_author=False)
            return
        lines = [f"{m.display_name} ({m}) {'[бот]' if m.bot else ''}" for m in ctx.guild.members[:100]]
        await send_long(ctx, "\n".join(lines) or "Участников нет.")

    # ---------- Память, стиль каналов, плагины ----------
    @bot.hybrid_command(name="remember", description="Запомнить факт о себе (Райя учтёт его в общении)")
    async def remember(ctx: commands.Context, *, факт: str):
        remember_fact(ctx.author.id, ctx.author.display_name, факт)
        add_fact_to_card(ctx.author.display_name, факт)
        await ctx.reply("🧠 Запомнила и занесла в картотеку.", mention_author=False)

    @bot.hybrid_command(name="memory", description="Показать, что Райя помнит о тебе")
    async def memory(ctx: commands.Context):
        rec = USER_MEMORY.get(str(ctx.author.id)) or {}
        facts = rec.get("facts", [])
        if not facts:
            await ctx.reply("🧠 Пока ничего о тебе не запомнила. Используй /remember <факт>.", mention_author=False)
            return
        lines = [f"• {f}" for f in facts[-20:]]
        await send_long(ctx, f"🧠 Память о {ctx.author.display_name}:\n" + "\n".join(lines), reply=True)

    @bot.hybrid_command(name="forget", description="Забыть всё, что Райя помнит о тебе")
    async def forget(ctx: commands.Context):
        rec = USER_MEMORY.get(str(ctx.author.id))
        if rec:
            rec["facts"] = []
            rec["history"] = []
            save_memory()
        # чистим и картотеку ядра
        cards = _load_core_cards()
        key = _find_card_key(cards, ctx.author.display_name)
        if key:
            cards[key]["notes"] = ""
            _save_core_cards(cards)
        await ctx.reply("🧹 Память о тебе очищена.", mention_author=False)

    @bot.hybrid_command(name="tone", description="Задать тон общения Райи в этом канале (только Носитель)")
    @commands.check(owner_only)
    async def tone(ctx: commands.Context, *, значение: str = ""):
        target = "channels" if ctx.guild is not None else "default"
        key = str(ctx.channel.id) if ctx.guild is not None else "default"
        if значение.strip().lower() in ("", "сброс", "reset", "off"):
            if target == "channels":
                CHANNEL_SETTINGS.setdefault("channels", {}).pop(key, None)
            else:
                CHANNEL_SETTINGS.setdefault("default", {})["tone"] = ""
            save_settings()
            await ctx.reply("✔ Тон сброшен.", mention_author=False)
            return
        if target == "channels":
            CHANNEL_SETTINGS.setdefault("channels", {}).setdefault(key, {})["tone"] = значение.strip()
        else:
            CHANNEL_SETTINGS.setdefault("default", {})["tone"] = значение.strip()
        save_settings()
        await ctx.reply(f"✔ Тон для канала задан: {значение.strip()}", mention_author=False)

    @bot.hybrid_command(name="persona", description="Задать ролевую установку Райи в этом канале (только Носитель)")
    @commands.check(owner_only)
    async def persona(ctx: commands.Context, *, значение: str = ""):
        target = "channels" if ctx.guild is not None else "default"
        key = str(ctx.channel.id) if ctx.guild is not None else "default"
        if значение.strip().lower() in ("", "сброс", "reset", "off"):
            if target == "channels":
                CHANNEL_SETTINGS.setdefault("channels", {}).pop(key, None)
            else:
                CHANNEL_SETTINGS.setdefault("default", {})["persona"] = ""
            save_settings()
            await ctx.reply("✔ Ролевая установка сброшена.", mention_author=False)
            return
        if target == "channels":
            CHANNEL_SETTINGS.setdefault("channels", {}).setdefault(key, {})["persona"] = значение.strip()
        else:
            CHANNEL_SETTINGS.setdefault("default", {})["persona"] = значение.strip()
        save_settings()
        await ctx.reply(f"✔ Ролевая установка для канала задана: {значение.strip()}", mention_author=False)

    @bot.hybrid_command(name="style", description="Показать текущий тон и ролевую установку канала")
    async def style(ctx: commands.Context):
        s = get_channel_style(ctx.channel.id)
        await send_long(
            ctx,
            f"🎭 Тон: {s['tone'] or '(по умолчанию)'}\n"
            f"🎬 Роль: {s['persona'] or '(по умолчанию)'}",
            reply=True,
        )

    @bot.hybrid_command(name="skills", description="Список активных навыков (плагинов) Райи")
    async def skills(ctx: commands.Context):
        lines = [f"• {name} — {desc}" for name, desc in plugins.list_plugins()]
        await send_long(ctx, "🧩 Навыки Райи:\n" + "\n".join(lines), reply=True)

    @bot.hybrid_command(name="backup", description="Создать бэкап памяти и картотеки (только Носитель)")
    @commands.check(owner_only)
    async def backup(ctx: commands.Context):
        path = create_backup()
        await ctx.reply(f"💾 Бэкап создан: `{os.path.basename(path)}`", mention_author=False)

    @bot.hybrid_command(name="export", description="Экспортировать свою память в JSON-файл")
    async def export(ctx: commands.Context):
        rec = USER_MEMORY.get(str(ctx.author.id)) or {}
        data = {"user": ctx.author.display_name, "facts": rec.get("facts", []), "history": rec.get("history", [])}
        buf = json.dumps(data, ensure_ascii=False, indent=2).encode("utf-8")
        await ctx.send(file=discord.File(__import__("io").BytesIO(buf), filename=f"raya_memory_{ctx.author.id}.json"))

    # ---------- APK мобильного приложения ----------
    @bot.hybrid_command(name="apk", description="Отправить APK П.Е.Р.С.И.К. ПРАЙМ в личные сообщения (только Носитель)")
    @commands.check(owner_only)
    async def apk(ctx: commands.Context):
        info = _apk_meta()
        if not info.get("sha"):
            await ctx.reply("⚠ APK ещё не собран.", mention_author=False)
            return
        _archive_apk(info)
        sent = await _send_apk_dm(bot, APK_PATH, info, target=ctx.author)
        if sent:
            if isinstance(ctx.channel, discord.DMChannel):
                await ctx.send(f"✔ APK v{info['version']} отправлен.")
            else:
                await ctx.reply(f"📦 APK v{info['version']} отправлен в личные сообщения.", mention_author=False)
        else:
            await ctx.reply("⚠ Не удалось отправить APK в ЛС. Проверь, что личные сообщения от бота открыты.", mention_author=False)

    @bot.hybrid_command(name="apk_versions", description="Показать архив версий APK (только Носитель)")
    @commands.check(owner_only)
    async def apk_versions(ctx: commands.Context):
        releases = _list_releases()
        cur = _apk_meta()
        if not releases:
            await ctx.reply("📦 Архив APK пока пуст.", mention_author=False)
            return
        lines = [f"📦 Текущая: v{cur.get('version', '?')} (`{cur.get('sha', '')[:8]}`)"]
        for r in releases[-12:][::-1]:
            mark = " ← текущая" if r["path"] == os.path.join(RELEASES_DIR, f"raya_prime_v{r['id']}.apk") and r["mtime"] == os.path.getmtime(APK_PATH) else ""
            dt = time.strftime("%d.%m.%Y %H:%M", time.localtime(r["mtime"]))
            lines.append(
                f"• v{r['version']} · `{r['id']}` · {r['size'] / (1024 * 1024):.2f} МБ · {dt}{mark}"
            )
        await send_long(ctx, "\n".join(lines), reply=True)

    @bot.hybrid_command(name="rollback", description="Откатить APK к сохранённой версии и отправить в ЛС (только Носитель)")
    @commands.check(owner_only)
    async def rollback(ctx: commands.Context, версия: str = ""):
        releases = _list_releases()
        if not releases:
            await ctx.reply("⚠ Архив APK пуст — откатывать некуда.", mention_author=False)
            return
        if not версия.strip():
            cur_ver = _apk_meta().get("version", "")
            older = [r for r in releases if r["version"] != cur_ver]
            chosen = older[-1] if older else releases[-1]
        else:
            q = версия.strip().lstrip("vV")
            matches = [r for r in releases if r["id"] == q or r["version"] == q or r["id"].startswith(q)]
            if not matches:
                await ctx.reply("⚠ Версия не найдена в архиве. Список: /apk_versions", mention_author=False)
                return
            chosen = matches[-1]
        try:
            shutil.copy2(chosen["path"], APK_PATH)
            meta = {
                "version": chosen["version"],
                "build_ts": int(chosen.get("build_ts") or time.time()),
                "verified": True,
                "changelog": chosen.get("changelog", "") or f"Откат к версии {chosen['version']}",
            }
            _save_json(VERSION_FILE, meta)
            apk_m = os.path.getmtime(APK_PATH)
            os.utime(VERSION_FILE, (apk_m - 1, apk_m - 1))
            new_meta = _apk_meta()
            state = _load_json(APK_STATE_FILE, {})
            if not isinstance(state, dict):
                state = {}
            state.update({
                "last_sha": new_meta["sha"],
                "last_version": new_meta["version"],
                "last_sent_ts": int(time.time()),
                "src_mtimes": _source_mtimes(),
            })
            _save_json(APK_STATE_FILE, state)
        except Exception as e:
            await ctx.reply(f"⚠ Ошибка отката: {type(e).__name__}: {e}", mention_author=False)
            return
        sent = await _send_apk_dm(bot, APK_PATH, new_meta, target=ctx.author)
        if sent:
            await ctx.reply(
                f"⏪ APK откатан к версии v{new_meta['version']} (`{new_meta['sha'][:8]}`) и отправлен в ЛС.",
                mention_author=False,
            )
        else:
            await ctx.reply(
                f"⏪ APK откатан к версии v{new_meta['version']}, но отправить в ЛС не удалось.",
                mention_author=False,
            )

    async def _run_proc(args, timeout=60):
        try:
            proc = await asyncio.create_subprocess_exec(
                *args, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.STDOUT
            )
            try:
                out, _ = await asyncio.wait_for(proc.communicate(), timeout=timeout)
            except asyncio.TimeoutError:
                proc.kill()
                return "⚠ Команда выполнялась слишком долго."
            return (out.decode("utf-8", "replace")).strip()
        except FileNotFoundError:
            return f"⚠ {args[0]} не установлен."
        except Exception as e:
            return f"⚠ Ошибка: {e}"

    def _is_local_target(target: str) -> bool:
        import ipaddress
        t = target.strip().lower()
        if t in ("localhost", "127.0.0.1", "::1"):
            return True
        try:
            ip = ipaddress.ip_address(t.split("/")[0])
            return ip.is_private or ip.is_loopback or ip.is_link_local
        except ValueError:
            return False

    @bot.hybrid_command(name="netscan", description="Безопасное сканирование своей сети (nmap, только Носитель)")
    @commands.check(owner_only)
    async def netscan(ctx: commands.Context, цель: str = "192.168.1.0/24"):
        if not _is_local_target(цель):
            await ctx.reply("⚠ Разрешено сканировать только own-сеть/локальные адреса (192.168.x.x, 10.x.x.x, 127.0.0.1).", mention_author=False)
            return
        await ctx.defer()
        out = await _run_proc(["nmap", "-T4", "-F", цель], timeout=90)
        await send_long(ctx, f"🛰️ nmap ({цель}):\n```\n{out[:3900]}\n```")

    @bot.hybrid_command(name="portcheck", description="Проверить открытые порты своего ПК (ss, только Носитель)")
    @commands.check(owner_only)
    async def portcheck(ctx: commands.Context):
        out = await _run_proc(["ss", "-tulpn"], timeout=15)
        await send_long(ctx, f"🔌 Слушающие порты:\n```\n{out[:3900]}\n```")


async def main():
    if not TOKEN or TOKEN in ("ВСТАВЬТЕ_ТОКЕН_БОТА_СЮДА", "ВАШ_ТОКЕН_DISCORD"):
        raise SystemExit("Укажите реальный DISCORD_TOKEN в ~/Проекты/raya_prime_dev/discord/.env")

    lock_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "bot.lock")
    lock_fd = open(lock_path, "a+")
    try:
        fcntl.flock(lock_fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        print("⚠ Экземпляр Discord-бота уже запущен — выхожу, чтобы не дублировать ответы.", flush=True)
        return
    lock_fd.seek(0)
    lock_fd.truncate()
    lock_fd.write(str(os.getpid()))
    lock_fd.flush()

    intents = discord.Intents.default()
    intents.message_content = True
    intents.members = True
    intents.guilds = True
    intents.messages = True
    intents.dm_messages = True

    connector = ProxyConnector.from_url(PROXY) if PROXY else None
    bot = commands.Bot(command_prefix="!", intents=intents, connector=connector)
    setup_commands(bot)

    @bot.event
    async def on_ready():
        try:
            info = await bot.application_info()
            if getattr(info, "owner", None):
                OWNER_IDS.add(info.owner.id)
            for tm in (getattr(info, "team", None) or []):
                if getattr(tm, "id", None):
                    OWNER_IDS.add(tm.id)
        except Exception as e:
            print(f"⚠ Не удалось получить владельца приложения: {e}", flush=True)
        try:
            await bot.tree.sync()
        except Exception as e:
            print(f"⚠ Не удалось синхронизировать slash-команды: {e}", flush=True)
        await _apply_presence(bot, force=True)
        print(f"✔ П.Е.Р.С.И.К. ПРАЙМ подключена к Discord как {bot.user}", flush=True)
        if not getattr(bot, "_bg_tasks_started", False):
            bot._bg_tasks_started = True
            asyncio.create_task(backup_loop())
            asyncio.create_task(alerts_loop(bot))
            asyncio.create_task(presence_loop(bot))
            asyncio.create_task(apk_update_loop(bot))
            asyncio.create_task(_mirror_server_loop(bot))
            asyncio.create_task(discord_cmd_loop(bot))

    @bot.event
    async def on_command_error(ctx: commands.Context, error):
        if isinstance(error, commands.CheckFailure):
            if str(error) and str(error) != "The check functions for command owner_only failed.":
                await ctx.reply(f"⚠ {error}", mention_author=False)
            else:
                await ctx.reply("⚠ Команда доступна только Носителю.", mention_author=False)
        elif isinstance(error, commands.MissingPermissions):
            await ctx.reply("⚠ Недостаточно прав у бота для этой команды.", mention_author=False)
        elif isinstance(error, commands.CommandError):
            await ctx.reply(f"⚠ Ошибка команды: {error}", mention_author=False)

    @bot.event
    async def on_message(message: discord.Message):
        # Зеркалим КАЖДОЕ сообщение всего Discord в реальном времени (GUI + контекст Райи)
        try:
            asyncio.create_task(_mirror_post({"type": "message", "message": _mirror_msg_payload(message)}))
        except Exception:
            pass
        if message.author.bot and message.author.id != (bot.user.id if bot.user else 0):
            return
        if _is_duplicate_message(message.id):
            print(f"[DISCORD] Дубликат сообщения {message.id} проигнорирован", flush=True)
            return
        if _is_spam(message):
            print(f"[ANTISPAM] {message.author} [{message.channel}]: спам проигнорирован", flush=True)
            return
        print(f"[DISCORD] {message.author} [{message.channel}]: {message.content[:100]!r}", flush=True)
        if message.author.bot:
            return

        # Сначала даём обработать команды (!команды и slash идут отдельно)
        if message.content.startswith(bot.command_prefix) and message.content != bot.command_prefix:
            await bot.process_commands(message)
            return

        is_dm = isinstance(message.channel, discord.DMChannel)
        is_user_mention = bot.user in message.mentions
        is_role_mention = any(r.name.lower() in ("райя прайм", "персик прайм", "raya") for r in message.role_mentions)
        starts_with_name = bool(re.match(r"^(райя|raya|персик)\b[,:\s!?-]*", message.content.strip(), re.IGNORECASE))

        if is_dm or is_user_mention or is_role_mention or starts_with_name:
            clean_q = re.sub(r"<@!?&?\d+>", "", message.content).strip()
            clean_q = re.sub(r"^(райя|raya|персик)\b[,:\s!?-]*", "", clean_q, flags=re.IGNORECASE).strip()
            if not clean_q:
                clean_q = "Привет, Райя! Доложи статус."
            is_owner = message.author.id in _owner_ids_for(bot, message.guild)
            spam_reason = check_spam(message.author.id, clean_q, is_owner)
            if spam_reason:
                print(f"[DISCORD] Анти-спам: {message.author} ({spam_reason})", flush=True)
                if spam_reason == "spam_text" and should_warn(message.author.id):
                    try:
                        await message.reply("Не трать мою вычислительную мощность на белый шум.", mention_author=False)
                    except Exception:
                        pass
                elif spam_reason in ("flood", "muted") and should_warn(message.author.id):
                    try:
                        await message.reply(f"⏳ Слишком часто пишешь, {message.author.mention}. Подожди {int(_SPAM_MUTE)} секунд.", mention_author=False)
                    except Exception:
                        pass
                return
            # Жёсткий лимит обращений к LLM: флуд, повторы и частые запросы не тратят токены
            ai_ok, ai_reason = _ai_allowed(message.author.id, clean_q)
            if not ai_ok:
                print(f"[ANTISPAM] {message.author}: LLM-запрос отклонён ({ai_reason}), токены не тратятся", flush=True)
                return
            # Автозапоминание: «запомни, что ...»
            m_remember = re.match(r"^запомни(?:,|\s)+(?:что\s+)?(.+)$", clean_q, re.IGNORECASE | re.DOTALL)
            if m_remember:
                fact = m_remember.group(1)
                remember_fact(message.author.id, message.author.display_name, fact)
                add_fact_to_card(message.author.display_name, fact)
                try:
                    await message.reply("🧠 Запомнила и занесла в картотеку.", mention_author=False)
                except Exception:
                    pass
                return

            # Автоматически заносим человека в картотеку и вытаскиваем факты о нём
            try:
                auto_learn_from_message(message.author.id, message.author.display_name, clean_q)
            except Exception as e:
                print(f"[DISCORD] Ошибка авто-картотеки: {e}", flush=True)

            # Плагины (навыки): время, кубик, калькулятор и т.д.
            plugin_ans = plugins.run_plugins(clean_q)
            if plugin_ans:
                for part in split_discord_msg(plugin_ans):
                    try:
                        await message.reply(part, mention_author=False)
                    except Exception as e:
                        print(f"[DISCORD] Не удалось отправить ответ плагина: {type(e).__name__}: {e}", flush=True)
                return

            context = build_context(message.author.id, message.author.display_name, message.channel.id)
            try:
                async with message.channel.typing():
                    ans = await ask_raya_core(message.author.display_name, clean_q, is_owner, context)
            except Exception as e:
                print(f"[DISCORD] Ошибка обработки: {type(e).__name__}: {e}", flush=True)
                ans = f"⚠ Ошибка при обработке сообщения: {type(e).__name__}: {e}"
            if not ans.startswith("⚠"):
                add_history(message.author.id, message.author.display_name, clean_q, ans)
            for part in split_discord_msg(ans):
                try:
                    await message.reply(part, mention_author=False)
                except Exception as e:
                    print(f"[DISCORD] Не удалось отправить ответ: {type(e).__name__}: {e}", flush=True)

        await bot.process_commands(message)

    @bot.event
    async def on_message_edit(before: discord.Message, after: discord.Message):
        if before.author.bot and before.author.id != (bot.user.id if bot.user else 0):
            return
        try:
            payload = _mirror_msg_payload(after)
            payload["edited"] = True
            asyncio.create_task(_mirror_post({"type": "edit", "message": payload}))
        except Exception:
            pass

    @bot.event
    async def on_message_delete(message: discord.Message):
        if message.author.bot and message.author.id != (bot.user.id if bot.user else 0):
            return
        try:
            payload = _mirror_msg_payload(message)
            payload["deleted"] = True
            asyncio.create_task(_mirror_post({"type": "delete", "message": payload}))
        except Exception:
            pass

    async with bot:
        await bot.start(TOKEN)


if __name__ == "__main__":
    asyncio.run(main())
