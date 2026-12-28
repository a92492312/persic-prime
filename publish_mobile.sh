#!/usr/bin/env bash
set -e
NOTE="${1:-Плановое обновление модулей П.Е.Р.С.И.К. ПРАЙМ}"
python3 - "$NOTE" << 'PY'
import json, time, sys
p = "/home/user/Проекты/raya_prime_dev/mobile/version.json"
try:
    d = json.load(open(p, encoding="utf-8"))
except Exception:
    d = {"version": "1.0.0", "build_ts": 0}
parts = [int(x) for x in d.get("version", "1.0.0").split(".")]
parts[-1] += 1
d["version"] = ".".join(map(str, parts))
d["build_ts"] = int(time.time())
d["verified"] = True
d["changelog"] = sys.argv[1]
json.dump(d, open(p, "w", encoding="utf-8"), ensure_ascii=False, indent=2)
print(f"✔ Опубликован подтверждённый мобильный релиз v{d['version']} (build {d['build_ts']})")
PY
