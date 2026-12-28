"""Система плагинов (навыков) Райи для Discord.

Каждый навык — функция, зарегистрированная декоратором @plugin.
Она получает текст сообщения и возвращает ответ-строку или None,
если навык не применим к этому сообщению.
"""
import ast
import os
import operator
import random
import re
from datetime import datetime

PLUGINS = []


def plugin(name: str, description: str = ""):
    def deco(fn):
        PLUGINS.append({"name": name, "description": description, "fn": fn})
        return fn
    return deco


def list_plugins():
    return [(p["name"], p["description"]) for p in PLUGINS]


def run_plugins(text: str):
    low = text.strip().lower()
    for p in PLUGINS:
        try:
            res = p["fn"](text, low)
        except Exception:
            res = None
        if res:
            return res
    return None


_SAFE_BINOPS = {
    ast.Add: operator.add, ast.Sub: operator.sub,
    ast.Mult: operator.mul, ast.Div: operator.truediv,
    ast.FloorDiv: operator.floordiv, ast.Mod: operator.mod,
    ast.Pow: operator.pow,
}
_SAFE_UNARY = {ast.UAdd: operator.pos, ast.USub: operator.neg}


def _safe_eval(expr: str):
    def _ev(node):
        if isinstance(node, ast.Expression):
            return _ev(node.body)
        if isinstance(node, ast.Constant) and isinstance(node.value, (int, float)):
            return node.value
        if isinstance(node, ast.BinOp) and type(node.op) in _SAFE_BINOPS:
            a, b = _ev(node.left), _ev(node.right)
            if isinstance(node.op, ast.Pow) and abs(b) > 100:
                raise ValueError("слишком большая степень")
            return _SAFE_BINOPS[type(node.op)](a, b)
        if isinstance(node, ast.UnaryOp) and type(node.op) in _SAFE_UNARY:
            return _SAFE_UNARY[type(node.op)](_ev(node.operand))
        raise ValueError("недопустимое выражение")
    tree = ast.parse(expr, mode="eval")
    return _ev(tree)


@plugin("time", "Текущее время и дата")
def p_time(text, low):
    if re.search(r"\b(который час|сколько времени|время|дата|какое сегодня число|какой сегодня день)\b", low):
        now = datetime.now()
        return f"Сейчас {now.strftime('%H:%M')}, дата — {now.strftime('%d.%m.%Y')} ({now.strftime('%A')})."
    return None


@plugin("dice", "Бросок кубика: d20, 2d6, кубик")
def p_dice(text, low):
    m = re.search(r"\b(\d{0,2})d(\d{1,3})\b", low)
    if m:
        count = max(1, min(int(m.group(1) or 1), 20))
        sides = max(2, min(int(m.group(2)), 1000))
        rolls = [random.randint(1, sides) for _ in range(count)]
        return f"🎲 {count}d{sides}: {rolls} (сумма {sum(rolls)})"
    if re.search(r"\b(кубик|брось кубик|бросить кубик)\b", low):
        return f"🎲 Выпало {random.randint(1, 6)}."
    return None


@plugin("coin", "Подбросить монетку")
def p_coin(text, low):
    if re.search(r"\b(монетк|орёл или решка|орел или решка)\w*", low):
        return f"🪙 {random.choice(['Орёл', 'Решка'])}!"
    return None


@plugin("random", "Случайное число: рандом 1 100")
def p_random(text, low):
    m = re.search(r"\b(?:рандом|random|случайное число)\D*(-?\d+)\D+(-?\d+)", low)
    if m:
        a, b = sorted((int(m.group(1)), int(m.group(2))))
        return f"🎯 Случайное число: {random.randint(a, b)}"
    return None


@plugin("calc", "Калькулятор: посчитай 2+2*2 или =2+2")
def p_calc(text, low):
    m = re.match(r"^\s*(?:посчитай|вычисли|калькулятор|=)\s*(.+)$", text, re.IGNORECASE)
    if not m:
        return None
    expr = m.group(1).strip().replace(",", ".").replace("^", "**")
    if not re.fullmatch(r"[0-9+\-*/().\s%]+", expr):
        return None
    try:
        val = _safe_eval(expr)
    except Exception:
        return "⚠ Не смогла вычислить это выражение."
    if isinstance(val, float) and val.is_integer():
        val = int(val)
    return f"🧮 {expr} = {val}"


@plugin("ping", "Проверка отклика")
def p_ping(text, low):
    if low.strip() in ("пинг", "ping", "!ping"):
        return "🏓 Понг! Я на связи."
    return None


def _run_cmd(args, timeout=15):
    import subprocess
    try:
        r = subprocess.run(args, capture_output=True, text=True, timeout=timeout)
        out = (r.stdout or r.stderr or "").strip()
        return out[:3500] if out else "(пусто)"
    except FileNotFoundError:
        return f"⚠ {args[0]} не установлен."
    except subprocess.TimeoutExpired:
        return "⚠ Команда выполнялась слишком долго."
    except Exception as e:
        return f"⚠ Ошибка: {e}"


@plugin("ports", "Открытые порты и слушающие сервисы на этом ПК (ss)")
def p_ports(text, low):
    if re.search(r"\b(открытые порты|слушающие порты|какие порты|ss -tulpn|порты пк)\b", low):
        return "🔌 Слушающие порты:\n```\n" + _run_cmd(["ss", "-tulpn"])[:3000] + "\n```"
    return None


@plugin("hash", "Проверить хеш файла: sha256 путь")
def p_hash(text, low):
    m = re.match(r"^\s*(?:sha256|хеш)\s+(\S+)\s*$", text, re.IGNORECASE)
    if not m:
        return None
    path = os.path.expanduser(m.group(1))
    if not os.path.isfile(path):
        return "⚠ Файл не найден."
    import hashlib
    h = hashlib.sha256()
    try:
        with open(path, "rb") as f:
            for chunk in iter(lambda: f.read(65536), b""):
                h.update(chunk)
        return f"🔐 SHA-256 `{m.group(1)}`:\n`{h.hexdigest()}`"
    except Exception as e:
        return f"⚠ Не удалось прочитать файл: {e}"


@plugin("fileinfo", "Анализ файла (file/strings/binwalk): анализ путь")
def p_fileinfo(text, low):
    m = re.match(r"^\s*(?:анализ|file|strings)\s+(\S+)\s*$", text, re.IGNORECASE)
    if not m:
        return None
    path = os.path.expanduser(m.group(1))
    if not os.path.isfile(path):
        return "⚠ Файл не найден."
    res = _run_cmd(["file", path])
    return f"🔎 {m.group(1)}:\n`{res}`"
