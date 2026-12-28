import base64
import hashlib
import hmac
import json
import os
import re
import secrets
import socket
import threading
import time
import urllib.error
import urllib.request
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs, quote

ROOT = os.path.dirname(os.path.abspath(__file__))
MOBILE_DIR = os.path.join(ROOT, "mobile")
WWW_DIR = os.path.join(MOBILE_DIR, "www")
DATA_DIR = os.path.join(ROOT, "discord", "data")
CORE_DIR = os.path.join(os.path.expanduser("~"), ".persic_prime")

BRIDGE_URL = "http://127.0.0.1:8765/api/chat"
BRIDGE_BASE = "http://127.0.0.1:8765"
PIN = os.environ.get("RAYA_PIN", "3826")
ACCOUNTS_FILE = os.path.join(CORE_DIR, "mobile_accounts.json")
BLOCKED = re.compile(r"\[(READ_FILE|WRITE_FILE|BASH):[^\]]*\]", re.I)
EMAIL_RE = re.compile(r"^[^\s@]+@[^\s@]+\.[^\s@]+$")
AVATAR_GRADIENTS = [
    ("#22D3EE", "#0EA5E9"),
    ("#FFB454", "#F97316"),
    ("#A78BFA", "#7C3AED"),
    ("#34D399", "#059669"),
    ("#FB7185", "#E11D48"),
    ("#60A5FA", "#2563EB"),
]
ACCOUNT_LOCK = threading.RLock()
DOSSIER_LOCK = threading.RLock()
DISCORD_API = "https://discord.com/api/v10"
DISCORD_ENV_FILE = os.path.join(ROOT, "discord", ".env")
TERMINAL_CONF = os.path.join(os.path.expanduser("~"), ".config", "PersicPrime", "Terminal.conf")
CARDS_FILE = os.path.join(CORE_DIR, "cards.json")
MEMORY_PERMANENT_FILE = os.path.join(CORE_DIR, "memory_permanent.json")


def ask_raya(text: str) -> str:
    payload = json.dumps({"question": text, "source": "web", "sender": "Носитель"}).encode("utf-8")
    req = urllib.request.Request(
        BRIDGE_URL, data=payload,
        headers={"Content-Type": "application/json", "X-Raya-Pin": PIN}, method="POST"
    )
    try:
        with urllib.request.urlopen(req, timeout=120) as resp:
            raw = resp.read().decode("utf-8", errors="replace")
            try:
                data = json.loads(raw)
                out = data.get("answer") or data.get("reply") or data.get("response") or data.get("text") or raw
            except Exception:
                out = raw
            return BLOCKED.sub("[ЗАБЛОКИРОВАНО ПОЛИТИКОЙ БЕЗОПАСНОСТИ]", str(out))
    except urllib.error.URLError as e:
        return f"Ядро Раи не запущено на порту 8765 ({e.reason})."
    except Exception as e:
        return f"Ошибка моста: {e}"


def _port_open(port: int) -> bool:
    try:
        with socket.create_connection(("127.0.0.1", port), timeout=1):
            return True
    except Exception:
        return False


def _load(path, default):
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except Exception:
        return default


def _save_atomic(path, obj):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(obj, f, ensure_ascii=False, indent=1)
    os.chmod(tmp, 0o600)
    os.replace(tmp, path)


def get_status():
    st = os.statvfs("/")
    free_gb = st.f_bavail * st.f_frsize / (1024 ** 3)
    total_gb = st.f_blocks * st.f_frsize / (1024 ** 3)
    mem = {}
    try:
        for line in open("/proc/meminfo", encoding="utf-8"):
            k, _, rest = line.partition(":")
            mem[k] = int(rest.strip().split()[0])
    except Exception:
        pass
    cards = _load(os.path.join(CORE_DIR, "cards.json"), {})
    memfile = _load(os.path.join(DATA_DIR, "memory.json"), {})
    settings = _load(os.path.join(DATA_DIR, "settings.json"), {})
    short = _load(os.path.join(CORE_DIR, "memory_short.json"), [])
    return {
        "time": time.strftime("%d.%m.%Y %H:%M:%S"),
        "core": _port_open(8765),
        "ollama": _port_open(11434),
        "disk_free_gb": round(free_gb, 2),
        "disk_total_gb": round(total_gb, 2),
        "disk_percent": round(free_gb / max(total_gb, 1) * 100, 1),
        "ram_used_percent": round((1 - mem.get("MemAvailable", 0) / max(mem.get("MemTotal", 1), 1)) * 100, 1),
        "cards": [{"name": k, **v} for k, v in cards.items()],
        "users": {k: {"name": v.get("name", ""), "facts": v.get("facts", []), "history_count": len(v.get("history", []))}
                  for k, v in memfile.items()},
        "settings": settings,
        "short_term_entries": len(short) if isinstance(short, list) else 0,
    }


# ---------- Аккаунты (общий сервер через туннель сайта) ----------

def load_accounts():
    with ACCOUNT_LOCK:
        data = _load(ACCOUNTS_FILE, {"accounts": [], "sessions": {}})
        if not isinstance(data, dict):
            data = {"accounts": [], "sessions": {}}
        data.setdefault("accounts", [])
        data.setdefault("sessions", {})
        return data


def save_accounts(data):
    with ACCOUNT_LOCK:
        _save_atomic(ACCOUNTS_FILE, data)


def hash_password(password: str, salt_b64: str) -> str:
    try:
        salt = base64.b64decode(salt_b64)
        dk = hashlib.pbkdf2_hmac("sha256", password.encode("utf-8"), salt, 120000, dklen=32)
        return "pbkdf2$" + base64.b64encode(dk).decode("ascii")
    except Exception:
        return ""


def avatar_for(email: str) -> str:
    h = 0
    for ch in email:
        h = (h * 31 + ord(ch)) & 0xFFFFFFFF
    a, b = AVATAR_GRADIENTS[h % len(AVATAR_GRADIENTS)]
    return f"linear-gradient(135deg,{a},{b})"


def public_account(acc: dict) -> dict:
    return {
        "id": acc["id"],
        "name": acc.get("name", ""),
        "email": acc.get("email", ""),
        "avatar": acc.get("avatar") or avatar_for(acc.get("email", "")),
        "createdAt": acc.get("createdAt", 0),
        "lastLogin": acc.get("lastLogin", 0),
    }


def new_session(db: dict, account_id: str, remember: bool) -> str:
    token = secrets.token_urlsafe(32)
    ttl = (30 if remember else 1) * 24 * 3600 * 1000
    db["sessions"][token] = {"accountId": account_id, "exp": int(time.time() * 1000) + ttl}
    return token


def session_account(db: dict, token: str):
    s = db["sessions"].get(token)
    if not s:
        return None
    if int(time.time() * 1000) > int(s.get("exp", 0)):
        db["sessions"].pop(token, None)
        save_accounts(db)
        return None
    for acc in db["accounts"]:
        if acc.get("id") == s.get("accountId"):
            return acc
    return None


def find_acc(db: dict, email: str):
    for acc in db["accounts"]:
        if acc.get("email") == email:
            return acc
    return None


# ---------- Досье при добавлении аккаунта (проверка Discord + картотека) ----------

def _discord_token():
    token = os.environ.get("DISCORD_TOKEN", "").strip()
    if token:
        return token
    for path, key in ((DISCORD_ENV_FILE, "DISCORD_TOKEN"), (TERMINAL_CONF, "discord_token")):
        try:
            with open(path, encoding="utf-8") as f:
                for line in f:
                    line = line.strip()
                    if not line or line.startswith("#") or "=" not in line:
                        continue
                    k, v = line.split("=", 1)
                    if k.strip() == key and v.strip():
                        return v.strip()
        except Exception:
            pass
    return ""


def _discord_get(path, token):
    req = urllib.request.Request(
        DISCORD_API + path,
        headers={"Authorization": "Bot " + token, "User-Agent": "DiscordBot (persic-prime, 1.0)"},
    )
    with urllib.request.urlopen(req, timeout=8) as resp:
        return json.loads(resp.read().decode("utf-8", errors="replace"))


def _discord_lookup(name: str, email: str):
    token = _discord_token()
    if not token:
        return {"ok": False, "error": "токен Discord не настроен", "matches": []}
    queries = []
    local = email.split("@", 1)[0] if "@" in email else ""
    for q in (name.strip(), local.strip()):
        if q and q.lower() not in [x.lower() for x in queries]:
            queries.append(q)
    try:
        guilds = _discord_get("/users/@me/guilds", token) or []
    except Exception as e:
        return {"ok": False, "error": f"Discord API недоступен: {e}", "matches": []}
    matches = []
    seen = set()
    for q in queries:
        ql = q.lower()
        for g in guilds:
            try:
                members = _discord_get(
                    f"/guilds/{g.get('id')}/members/search?query={quote(q)}&limit=10", token
                ) or []
            except Exception:
                continue
            for m in members:
                u = m.get("user") or {}
                uid = str(u.get("id") or "")
                if not uid:
                    continue
                names = {
                    str(u.get("username") or "").lower(),
                    str(u.get("global_name") or "").lower(),
                    str(m.get("nick") or "").lower(),
                }
                names.discard("")
                if ql not in names:
                    continue
                key = (str(g.get("id")), uid)
                if key in seen:
                    continue
                seen.add(key)
                matches.append({
                    "guild_id": str(g.get("id")),
                    "guild_name": g.get("name") or "",
                    "id": uid,
                    "username": u.get("username") or "",
                    "global_name": u.get("global_name") or "",
                    "nick": m.get("nick") or "",
                    "display_name": m.get("nick") or u.get("global_name") or u.get("username") or "",
                    "joined_at": str(m.get("joined_at") or "")[:10],
                })
        if matches:
            break
    return {"ok": True, "matches": matches}


def compose_account_dossier(acc: dict, discord_info=None):
    """Проверяет Discord по имени/e-mail аккаунта и составляет досье в картотеке и долговременной памяти."""
    name = str(acc.get("name") or "").strip() or "Без имени"
    email = str(acc.get("email") or "").strip().lower()
    if discord_info is None:
        discord_info = _discord_lookup(name, email)
    matches = discord_info.get("matches") or []
    now = time.strftime("%Y-%m-%d %H:%M")
    today = time.strftime("%Y-%m-%d")
    lines = [f"Аккаунт «{name}» ({email}) добавлен в приложение П.Е.Р.С.И.К. ПРАЙМ {today}."]
    if matches:
        uniq = {}
        for m in matches:
            uniq.setdefault(m["id"], {"user": m, "guilds": []})["guilds"].append(m["guild_name"])
        for uid, info in uniq.items():
            m = info["user"]
            guilds = ", ".join(f"«{g}»" for g in info["guilds"] if g)
            line = f"Discord: {m['username']} (ID {m['id']}"
            if m.get("display_name") and m["display_name"] != m["username"]:
                line += f", отображается как «{m['display_name']}»"
            line += ")"
            if guilds:
                line += f" — серверы: {guilds}"
            if m.get("joined_at"):
                line += f", на сервере с {m['joined_at']}"
            lines.append(line + ".")
    elif discord_info.get("ok"):
        lines.append(f"Discord-профиль по имени «{name}» и e-mail не найден (проверены серверы бота).")
    else:
        lines.append(f"Проверка Discord не выполнена: {discord_info.get('error', 'неизвестная ошибка')}.")

    with DOSSIER_LOCK:
        cards = _load(CARDS_FILE, {})
        if not isinstance(cards, dict):
            cards = {}
        candidates = {name.lower(), email.lower()}
        if email and "@" in email:
            candidates.add(email.split("@", 1)[0].lower())
        for m in matches:
            for f in ("username", "global_name", "nick", "display_name"):
                if m.get(f):
                    candidates.add(str(m[f]).lower())
        key = None
        for k in cards:
            if str(k).strip().lower() in candidates:
                key = k
                break
        if key is None:
            for k, c in cards.items():
                notes = str(c.get("notes") or "").lower()
                if email and email in notes:
                    key = k
                    break
                for m in matches:
                    if m["id"] and f"id {m['id']}".lower() in notes:
                        key = k
                        break
                if key:
                    break
        if key is None:
            key = name
            cards[key] = {
                "role": "Участник Discord" if matches else "Пользователь приложения",
                "notes": "",
                "trust": "100%" if matches else "50%",
                "last_seen": now,
            }
        card = cards[key]
        notes = str(card.get("notes") or "")
        for line in lines:
            if line.lower() not in notes.lower():
                notes = (notes + "\n• " + line) if notes else ("• " + line)
        card["notes"] = "\n".join([ln for ln in notes.split("\n") if ln.strip()][-60:])
        if matches and (not card.get("role") or card.get("role") in ("Участник", "Пользователь приложения")):
            guild_names = []
            for m in matches:
                if m.get("guild_name") and m["guild_name"] not in guild_names:
                    guild_names.append(m["guild_name"])
            card["role"] = "Участник Discord" + (f" ({', '.join(guild_names)})" if guild_names else "")
        card["last_seen"] = now
        cards[key] = card
        try:
            _save_atomic(CARDS_FILE, cards)
        except Exception as e:
            print(f"[DOSSIER] Не удалось сохранить картотеку: {e}", flush=True)

        # Долговременная память: одна компактная запись о новом аккаунте
        try:
            perm = _load(MEMORY_PERMANENT_FILE, [])
            if not isinstance(perm, list):
                perm = []
            fact = f"[{today}] В приложении зарегистрирован аккаунт «{name}» ({email}). " + " ".join(lines[1:])
            tag = f"аккаунт «{name}» ({email})"
            if not any(tag in str(e.get("text", "")).lower() for e in perm if isinstance(e, dict)):
                perm.append({"timestamp": datetime.now().strftime("%Y-%m-%dT%H:%M:%S"), "text": fact[:390]})
                _save_atomic(MEMORY_PERMANENT_FILE, perm)
                try:
                    with open(MEMORY_PERMANENT_FILE + ".bak", "w", encoding="utf-8") as bf:
                        json.dump(perm, bf, ensure_ascii=False, indent=4)
                except Exception:
                    pass
        except Exception as e:
            print(f"[DOSSIER] Не удалось обновить долговременную память: {e}", flush=True)

    result = {"key": key, "ok": bool(discord_info.get("ok")), "found": bool(matches),
              "discord": matches, "notes": lines}
    print(f"[DOSSIER] {name}: Discord найден={bool(matches)}, карточка «{key}»", flush=True)
    return result


def account_api(method, path, body, headers):
    db = load_accounts()
    auth = headers.get("Authorization", "")
    token = auth[7:].strip() if auth.lower().startswith("bearer ") else ""

    if method == "GET" and path == "/api/account/health":
        return 200, {"ok": True, "service": "raya-accounts", "accounts": len(db["accounts"])}

    if method == "POST" and path == "/api/account/register":
        name = str(body.get("name", "")).strip()
        email = str(body.get("email", "")).strip().lower()
        password = str(body.get("password", ""))
        if len(name) < 2:
            return 400, {"error": "Введите имя (минимум 2 символа)."}
        if not EMAIL_RE.match(email):
            return 400, {"error": "Некорректный e-mail."}
        if len(password) < 8:
            return 400, {"error": "Пароль должен быть не короче 8 символов."}
        if find_acc(db, email):
            return 409, {"error": "Аккаунт с таким e-mail уже существует. Войдите."}
        now = int(time.time() * 1000)
        salt = base64.b64encode(os.urandom(16)).decode("ascii")
        acc = {
            "id": "acc_" + secrets.token_hex(8),
            "name": name,
            "email": email,
            "salt": salt,
            "passHash": hash_password(password, salt),
            "avatar": avatar_for(email),
            "createdAt": now,
            "lastLogin": now,
            "data": {},
        }
        db["accounts"].append(acc)
        remember = bool(body.get("remember", True))
        token = new_session(db, acc["id"], remember)
        save_accounts(db)
        dossier = None
        try:
            dossier = compose_account_dossier(acc)
        except Exception as e:
            print(f"[DOSSIER] Ошибка составления досье для {name}: {e}", flush=True)
        resp = {"token": token, "account": public_account(acc), "data": acc["data"]}
        if dossier is not None:
            resp["dossier"] = dossier
        return 200, resp

    if method == "POST" and path == "/api/account/login":
        email = str(body.get("email", "")).strip().lower()
        password = str(body.get("password", ""))
        acc = find_acc(db, email)
        if not acc:
            return 404, {"error": "Аккаунт не найден."}
        calc = hash_password(password, acc.get("salt", ""))
        if not calc or not hmac.compare_digest(calc, acc.get("passHash", "")):
            return 401, {"error": "Неверный e-mail или пароль."}
        acc["lastLogin"] = int(time.time() * 1000)
        token = new_session(db, acc["id"], bool(body.get("remember", False)))
        save_accounts(db)
        return 200, {"token": token, "account": public_account(acc), "data": acc.get("data", {})}

    acc = session_account(db, token)
    if not acc:
        return 401, {"error": "Сеанс недействителен. Войдите снова."}

    if method == "GET" and path == "/api/account/me":
        return 200, {"account": public_account(acc), "data": acc.get("data", {})}

    if method == "POST" and path == "/api/account/data":
        data = body.get("data")
        if not isinstance(data, dict) or len(json.dumps(data)) > 2_000_000:
            return 400, {"error": "Некорректный объём данных."}
        acc["data"] = data
        save_accounts(db)
        return 200, {"ok": True}

    if method == "POST" and path == "/api/account/profile":
        name = str(body.get("name", "")).strip()
        if len(name) < 2:
            return 400, {"error": "Имя слишком короткое."}
        acc["name"] = name
        save_accounts(db)
        return 200, {"account": public_account(acc)}

    if method == "POST" and path == "/api/account/change-password":
        cur = str(body.get("current", ""))
        new = str(body.get("new", ""))
        if len(new) < 8:
            return 400, {"error": "Новый пароль — минимум 8 символов."}
        calc = hash_password(cur, acc.get("salt", ""))
        if not calc or not hmac.compare_digest(calc, acc.get("passHash", "")):
            return 401, {"error": "Текущий пароль неверный."}
        salt = base64.b64encode(os.urandom(16)).decode("ascii")
        acc["salt"] = salt
        acc["passHash"] = hash_password(new, salt)
        save_accounts(db)
        return 200, {"ok": True}

    if method == "POST" and path == "/api/account/logout":
        db["sessions"].pop(token, None)
        save_accounts(db)
        return 200, {"ok": True}

    if method == "DELETE" and path == "/api/account":
        db["accounts"] = [a for a in db["accounts"] if a.get("id") != acc["id"]]
        db["sessions"] = {k: v for k, v in db["sessions"].items() if v.get("accountId") != acc["id"]}
        save_accounts(db)
        return 200, {"ok": True}

    return 404, {"error": "Метод не найден"}


def proxy_to_core(method, path_with_query, body, headers, client_ip=""):
    url = BRIDGE_BASE + path_with_query
    fwd = {}
    if client_ip:
        fwd["X-Raya-Client-IP"] = client_ip
    ct = headers.get("Content-Type")
    if ct:
        fwd["Content-Type"] = ct
    if path_with_query.startswith("/api/version"):
        pass
    else:
        fwd["X-Raya-Pin"] = headers.get("X-Raya-Pin") or PIN
        if headers.get("Authorization"):
            fwd["Authorization"] = headers["Authorization"]
    req = urllib.request.Request(url, data=body if method in ("POST", "PUT", "PATCH") else None,
                                 headers=fwd, method=method)
    try:
        with urllib.request.urlopen(req, timeout=180) as resp:
            return resp.status, resp.headers.get("Content-Type", "application/json; charset=utf-8"), resp.read()
    except urllib.error.HTTPError as e:
        return e.code, e.headers.get("Content-Type", "application/json; charset=utf-8"), e.read()
    except Exception as e:
        return 502, "application/json; charset=utf-8", json.dumps(
            {"error": f"Ядро ПК недоступно: {e}"}, ensure_ascii=False).encode("utf-8")


PANEL_HTML = """<!DOCTYPE html>
<html lang="ru"><head><meta charset="utf-8"><title>Райя — Панель управления</title>
<meta name="viewport" content="width=device-width, initial-scale=1">
<style>
body{background:#0b1020;color:#d6e4ff;font-family:system-ui,sans-serif;margin:0;padding:16px}
h1{color:#00e5cc;font-size:22px} .card{background:#141c33;border:1px solid #24325a;border-radius:12px;padding:14px;margin:12px 0}
.ok{color:#35e07a}.bad{color:#ff5c6c} pre{white-space:pre-wrap;word-break:break-word;margin:4px 0}
button{background:#00a3ff;border:0;color:#fff;border-radius:8px;padding:8px 14px;font-size:14px;cursor:pointer}
small{color:#7d91bd} .pill{display:inline-block;padding:2px 8px;border-radius:999px;background:#1d2948;margin-right:6px}
</style></head><body>
<h1>🟣 Райя — панель управления</h1>
<div class="card"><button onclick="load()">🔄 Обновить</button> <small id="ts"></small>
<div id="sys" style="margin-top:10px"></div></div>
<div class="card"><h3>🗂️ Картотека</h3><div id="cards">…</div></div>
<div class="card"><h3>🧠 Память пользователей</h3><div id="users">…</div></div>
<div class="card"><h3>🎭 Настройки стиля</h3><pre id="settings">…</pre></div>
<script>
const PIN = new URLSearchParams(location.search).get('pin') || '';
async function load(){
  try{
    const r = await fetch('/api/status?pin='+encodeURIComponent(PIN));
    const d = await r.json();
    if(d.error){document.getElementById('sys').textContent=d.error;return;}
    document.getElementById('ts').textContent=d.time;
    const st=(v)=>v?'<span class="ok">● работает</span>':'<span class="bad">● недоступно</span>';
    document.getElementById('sys').innerHTML=
      '<span class="pill">Ядро :8765 '+st(d.core)+'</span>'+
      '<span class="pill">Ollama :11434 '+st(d.ollama)+'</span>'+
      '<span class="pill">Диск свободно '+d.disk_free_gb+' / '+d.disk_total_gb+' ГБ ('+d.disk_percent+'%)</span>'+
      '<span class="pill">RAM занято '+d.ram_used_percent+'%</span>';
    const uk=Object.keys(d.users);
    document.getElementById('cards').innerHTML = d.cards.length? d.cards.map(c=>
      '<div style="margin:8px 0"><b>'+esc(c.name)+'</b> <small>'+esc(c.role||'')+' · '+esc(c.last_seen||'')+'</small><pre>'+esc(c.notes||'(нет заметок)')+'</pre></div>').join('') : 'Картотека пуста';
    document.getElementById('users').innerHTML = uk.length? uk.map(k=>{
      const u=d.users[k]; return '<div style="margin:8px 0"><b>'+esc(u.name||k)+'</b> <small>фактов: '+u.facts.length+', реплик: '+u.history_count+'</small><pre>'+esc(u.facts.join('\\n• ')||'(нет фактов)')+'</pre></div>').join('') : 'Память пуста';
    document.getElementById('settings').textContent=JSON.stringify(d.settings,null,2);
  }catch(e){document.getElementById('sys').textContent='Ошибка: '+e;}
}
function esc(s){return String(s).replace(/[&<>]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;'}[c]));}
load();
</script></body></html>"""


STATIC_FILES = {
    "/": (os.path.join(WWW_DIR, "index.html"), "text/html; charset=utf-8"),
    "/index.html": (os.path.join(WWW_DIR, "index.html"), "text/html; charset=utf-8"),
    "/manifest.json": (os.path.join(WWW_DIR, "manifest.json"), "application/manifest+json; charset=utf-8"),
    "/sw.js": (os.path.join(WWW_DIR, "sw.js"), "application/javascript; charset=utf-8"),
    "/version.json": (os.path.join(MOBILE_DIR, "version.json"), "application/json; charset=utf-8"),
    "/app1.css": (os.path.join(WWW_DIR, "app1.css"), "text/css; charset=utf-8"),
    "/app2.css": (os.path.join(WWW_DIR, "app2.css"), "text/css; charset=utf-8"),
    "/app1.js": (os.path.join(WWW_DIR, "app1.js"), "application/javascript; charset=utf-8"),
    "/app2.js": (os.path.join(WWW_DIR, "app2.js"), "application/javascript; charset=utf-8"),
    "/app3.js": (os.path.join(WWW_DIR, "app3.js"), "application/javascript; charset=utf-8"),
    "/app4.js": (os.path.join(WWW_DIR, "app4.js"), "application/javascript; charset=utf-8"),
    "/raya_prime.apk": (os.path.join(MOBILE_DIR, "raya_prime.apk"), "application/vnd.android.package-archive"),
}


class Handler(BaseHTTPRequestHandler):
    server_version = "RayaWeb/2.0"
    protocol_version = "HTTP/1.1"

    def _cors(self):
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Headers", "Content-Type, Authorization, X-Raya-Pin, X-Auth")
        self.send_header("Access-Control-Allow-Methods", "GET, POST, DELETE, OPTIONS")
        self.send_header("Access-Control-Allow-Private-Network", "true")
        self.send_header("Access-Control-Max-Age", "600")

    def _send(self, code, ctype, body):
        if isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self._cors()
        self.end_headers()
        try:
            # Крупные ответы отдаём мелкими порциями: на этом ПК большие sendall по loopback теряются
            if len(body) <= 8192:
                self.wfile.write(body)
            else:
                for i in range(0, len(body), 2048):
                    self.wfile.write(body[i:i + 2048])
                    time.sleep(0.02)
        except Exception:
            pass

    def _json(self, code, obj):
        self._send(code, "application/json; charset=utf-8", json.dumps(obj, ensure_ascii=False).encode("utf-8"))

    def _body(self):
        length = int(self.headers.get("Content-Length", 0))
        raw = self.rfile.read(length) if length > 0 else b"{}"
        try:
            return json.loads(raw.decode("utf-8"))
        except Exception:
            return {}

    def do_OPTIONS(self):
        self.send_response(204)
        self._cors()
        self.end_headers()

    def do_GET(self):
        u = urlparse(self.path)
        path = u.path
        qs = parse_qs(u.query)
        pin = (qs.get("pin") or [""])[0]

        if path in STATIC_FILES:
            fpath, mime = STATIC_FILES[path]
            if os.path.isfile(fpath):
                with open(fpath, "rb") as f:
                    self._send(200, mime, f.read())
                return
            return self._send(404, "text/plain; charset=utf-8", "Файл не найден".encode("utf-8"))

        if path.startswith("/api/account/"):
            code, obj = account_api("GET", path, {}, self.headers)
            return self._json(code, obj)

        if path in ("/panel", "/admin"):
            return self._send(200, "text/html; charset=utf-8", PANEL_HTML.encode("utf-8"))
        if path == "/api/status":
            if pin != PIN:
                return self._json(401, {"error": "Неверный PIN"})
            return self._json(200, get_status())
        if path in ("/api/sync", "/api/version", "/v1/models"):
            code, ctype, body = proxy_to_core("GET", self.path, None, self.headers, self.client_address[0])
            return self._send(code, ctype, body)
        return self._send(200, "text/plain; charset=utf-8", b"OK")

    def do_POST(self):
        u = urlparse(self.path)
        path = u.path

        if path.startswith("/api/account/"):
            body = self._body()
            code, obj = account_api("POST", path, body, self.headers)
            return self._json(code, obj)

        if path in ("/api/chat", "/v1/chat/completions"):
            raw = self.rfile.read(int(self.headers.get("Content-Length", 0)))
            code, ctype, resp = proxy_to_core("POST", self.path, raw, self.headers, self.client_address[0])
            return self._send(code, ctype, resp)

        if self.path == "/chat":
            data = self._body()
            q = data.get("text", "")
            print(f"[WEB -> RAYA] {q}", flush=True)
            reply = ask_raya(q)
            print(f"[RAYA -> WEB] {reply[:80]}", flush=True)
            return self._send(200, "text/plain; charset=utf-8", reply.encode("utf-8"))

        return self.send_error(404)

    def do_DELETE(self):
        u = urlparse(self.path)
        if u.path == "/api/account" or u.path.startswith("/api/account/"):
            code, obj = account_api("DELETE", u.path, {}, self.headers)
            return self._json(code, obj)
        return self.send_error(404)

    def log_message(self, fmt, *args):
        try:
            if args and "/api/account" in str(args[0]):
                return
        except Exception:
            pass
        super().log_message(fmt, *args)


if __name__ == "__main__":
    os.makedirs(CORE_DIR, exist_ok=True)
    host = os.environ.get("RAYA_WEB_HOST", "0.0.0.0")
    port = int(os.environ.get("RAYA_WEB_PORT", "8090"))
    ThreadingHTTPServer.allow_reuse_address = True
    ThreadingHTTPServer((host, port), Handler).serve_forever()
