"""Reads the downloaded collections straight from their archives: nothing is unpacked, which saves some 15 GB and leaves the archives, with their
published checksums, as the only copy. Archives in several parts (.z01, .z02, ..., .zip) are read as well, which Python's zipfile refuses."""
from __future__ import annotations

import struct
import zlib
from pathlib import Path


class Archive:
    """names: the members that are files; read(name): their bytes, checked against the CRC-32 of the archive."""

    def __init__(self, path):
        path = Path(path)
        self.parts = [*sorted(path.parent.glob(path.stem + ".z[0-9][0-9]")), path]
        self.files: dict = {}
        with open(path, "rb") as f:                             # the directory lies at the end of the last part
            f.seek(-min(path.stat().st_size, 1 << 16), 2)
            tail = f.read()
            at = tail.rfind(b"PK\x05\x06")
            if at < 0:
                raise ValueError(f"{path.name}: no end of the archive found")
            part, first, _, count, size, offset = struct.unpack("<4H2I", tail[at + 4: at + 20])
            if part != len(self.parts) - 1 or first != part or 0xFFFFFFFF in (size, offset) or count == 0xFFFF:
                raise ValueError(f"{path.name}: part {part} of {len(self.parts)}, directory in part {first}: not supported")
            f.seek(offset)
            d = f.read(size)
        i, seen, self.members = 0, 0, {}
        while d[i: i + 4] == b"PK\x01\x02":
            method, _, _, crc, packed, whole, n, extra, comment, where = struct.unpack("<HHHIIIHHHH", d[i + 10: i + 36])
            name = d[i + 46: i + 46 + n].decode("utf-8", "replace")
            if not name.endswith("/"):
                self.members[name] = (method, crc, packed, whole, where, struct.unpack("<I", d[i + 42: i + 46])[0])
            i, seen = i + 46 + n + extra + comment, seen + 1
        if seen != count:
            raise ValueError(f"{path.name}: damaged directory")
        self.names = list(self.members)

    def _at(self, part, offset, size):
        out = b""
        while size > 0:                                           # a member may go on in the next part
            f = self.files.get(part) or self.files.setdefault(part, open(self.parts[part], "rb"))
            f.seek(offset)
            piece = f.read(size)
            out += piece
            size -= len(piece)
            if size > 0:
                part, offset = part + 1, 0
        return out

    def read(self, name):
        method, crc, packed, whole, part, offset = self.members[name]
        head = self._at(part, offset, 30)
        if head[:4] != b"PK\x03\x04":
            raise ValueError(f"{name}: not where the directory says")
        n, extra = struct.unpack("<HH", head[26:30])
        data = self._at(part, offset, 30 + n + extra + packed)[30 + n + extra:]
        if method == 8:
            data = zlib.decompressobj(-15).decompress(data)
        elif method != 0:
            raise ValueError(f"{name}: compression {method} is not supported")
        if len(data) != whole or zlib.crc32(data) != crc:
            raise ValueError(f"{name}: damaged")
        return data
