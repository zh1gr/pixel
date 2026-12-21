# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 zh1gr — PIXEL; https://github.com/zh1gr/pix
# GPLv3 §7(b) attribution: see pixel/README.md and LICENSE.
"""Host-only check of stable phrase IDs and complete localization tables."""
from pathlib import Path
import re
import json
import hashlib

source = (Path(__file__).resolve().parents[1] / "pixel" / "catalog.h").read_text(encoding="utf-8")
counts = {"standalone": 50, "owner": 30, "questions": 50, "answers": 150,
          "greetings": 20, "farewells": 20, "jokes": 30, "reminders": 20}
# Golden semantics/order from v0.6.4.7. Do not regenerate casually.
# English wording changes require explicit review of each existing ID.
golden = {'questions': '6f91a5d0ebd8fc480e70d1aa59ae9883c10554643a04611b96ca3ea5179dff7e', 'answers': '4086e9cba22b21be1d26667f243a58b749a18682f6b3cdcbd391ddee57a48f04'}
for ns in ("Locale_ru", "Locale_es", "Locale_kk", "Catalog"):
    section = source.split("namespace " + ns + " {", 1)[1].split("\n}", 1)[0]
    arrays = {
        name: [json.loads(x) for x in re.findall(r'"(?:[^"\\]|\\.)*"', vals)]
        for name, vals in re.findall(r'constexpr const char\* (\w+)\[\]=\{(.*?)\};', section, re.S)
    }
    assert {k: len(v) for k, v in arrays.items()} == counts, ns
    assert all(all(s.strip() for s in v) for v in arrays.values()), ns
    if ns == "Catalog":
        for key, expected in golden.items():
            digest = hashlib.sha256(json.dumps(arrays[key], ensure_ascii=False,
                                    separators=(",", ":")).encode()).hexdigest()
            assert digest == expected, "Review stable wire ID semantics: " + key
print("PASS: 4 x 370 phrases; original 200 English on-wire question/answer IDs")
