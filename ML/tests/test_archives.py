"""The archive reader on archives made here: one part, and the same content cut into parts as zip -s does. A damaged member must be noticed."""
from __future__ import annotations

import io
import random
import struct
import sys
import tempfile
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml.archives import Archive  # noqa: E402

rng = random.Random(1)
content = {f"box/{i}.bin": bytes(rng.choices(range(64), k=rng.randint(1, 9000))) for i in range(60)}
with tempfile.TemporaryDirectory() as t:
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w") as z:
        z.writestr("box/", "")
        for i, (k, v) in enumerate(content.items()):
            z.writestr(k, v, zipfile.ZIP_DEFLATED if i % 3 else zipfile.ZIP_STORED)
    whole = b.getvalue()
    one = Path(t) / "one.zip"
    one.write_bytes(whole)
    a = Archive(one)
    good = set(a.names) == set(content) and all(a.read(k) == v for k, v in content.items())
    # cut: places in the directory become (part, offset in the part)
    end = whole.rfind(b"PK\x05\x06")
    count, size, offset = struct.unpack("<HII", whole[end + 10: end + 20])
    cut = [0, 40000, 90000, 130000]
    where = lambda p: max(i for i, c in enumerate(cut) if c <= p)
    d, i = bytearray(whole[offset: offset + size]), 0
    while i < len(d):
        n, e, c = struct.unpack("<HHH", d[i + 28: i + 34])
        p = struct.unpack("<I", d[i + 42: i + 46])[0]
        d[i + 34: i + 36], d[i + 42: i + 46] = struct.pack("<H", where(p)), struct.pack("<I", p - cut[where(p)])
        i += 46 + n + e + c
    last = whole[cut[3]: offset] + bytes(d)
    record = b"PK\x05\x06" + struct.pack("<4H2IH", 3, 3, count, count, size, offset - cut[3], 0)
    for k in range(3):
        (Path(t) / f"many.z0{k + 1}").write_bytes(whole[cut[k]: cut[k + 1]])
    (Path(t) / "many.zip").write_bytes(last + record)
    m = Archive(Path(t) / "many.zip")
    good &= len(m.parts) == 4 and all(m.read(k) == v for k, v in content.items())
    name = next(k for k in m.names if m.members[k][4] == 1 and m.members[k][2] > 500)
    data = bytearray((Path(t) / "many.z02").read_bytes())
    data[m.members[name][5] + 200] ^= 1
    for x in (a, m):
        for f in x.files.values():
            f.close()
    (Path(t) / "many.z02").write_bytes(data)
    r = Archive(Path(t) / "many.zip")
    try:
        r.read(name)
        good = False
    except Exception:
        pass
    for f in r.files.values():
        f.close()
print("ok: archives in one and in several parts, damage is noticed" if good else "FAIL")
sys.exit(0 if good else 1)
