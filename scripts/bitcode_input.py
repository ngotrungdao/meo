"""Use captured module bytes and target-specific C symbol spelling."""
from pathlib import Path
import re

from archive_input import ARCHIVE, THIN, walk

BITCODE = (b"BC\xc0\xde", b"\xde\xc0\x17\x0b")


def read_modules(name, data, darwin=True, hashes=None):
    source = Path(name)
    if data.startswith(BITCODE):
        return [(source.name, data, None)]
    if not data.startswith((THIN, ARCHIVE)):
        raise ValueError("expected LLVM bitcode or an indexed archive")
    if data.startswith(THIN) and source.lstat().st_nlink != 1:
        raise ValueError("thin bitcode archive must have one link")
    leaves, captures, order = walk(source, data)
    if hashes is not None:
        hashes.extend(dict(name=p.relative_to(source.parent).as_posix(), sha256=captures[p])
                      for p in order)
    result = []
    for label, obj, claims in leaves:
        symbols = []
        for claim in claims:
            if darwin and not claim.startswith(b"_"):
                raise ValueError(f"{label}: invalid Darwin archive index symbol")
            symbol = claim[int(darwin):]
            if not re.fullmatch(rb"[A-Za-z_][A-Za-z0-9_]*", symbol):
                raise ValueError(f"{label}: invalid archive index symbol")
            symbols.append(symbol.decode("ascii"))
        if not symbols:
            raise ValueError(f"{label}: no archive index entry for bitcode member")
        result.append((label, obj, sorted(symbols)))
    if not any(obj.startswith(BITCODE) for _, obj, _ in result):
        raise ValueError("no LLVM bitcode in archive")
    return result
