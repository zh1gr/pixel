#!/usr/bin/env python3
"""Guard the RC wire/catalog/partition contract against accidental edits.
A deliberately reviewed compatibility migration must update these fixtures."""
from pathlib import Path
import hashlib, re
root=Path(__file__).resolve().parents[1]/"pixel"
expected={'protocol.h': '3f95df01269862baa2bc99f8bec67277752551f2ac7b0ada2ca667ca40a8bb21', 'catalog.h': '5346eaf0c5b5ee46ed7ac6b13674a177c9675358712e28ba37e9d40d7220498b', 'partitions.csv': '96507a884b0c9b869b5b5b20a5648964056d020c01887da63b824225fb7e9cd0'}
for name,digest in expected.items():
    actual=hashlib.sha256((root/name).read_bytes().replace(b"\r\n",b"\n")).hexdigest()
    assert actual==digest, f"{name}: frozen contract changed; review compatibility"
config=(root/"config.h").read_text()
match=re.search(r"collectiveKey\[16\]\s*=\s*\{([^}]+)\}",config)
assert match and bytes(int(v.strip(),0) for v in match[1].split(","))==bytes.fromhex("4ca90048fc44dec900fa486e909e747b")
print("PASS: protocol v4, text IDs, group key and flash partitions unchanged")
