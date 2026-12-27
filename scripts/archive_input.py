"""Bounded, ordered capture shared by offline review and bitcode preparation."""
import hashlib
import os
from pathlib import Path
import re
import stat

THIN = b"!<thin>\n"
ARCHIVE = b"!<arch>\n"
LIMIT = 64 * 1024 * 1024
MAX_MEMBERS = 4096


def header(data, pos):
    if pos + 60 > len(data) or data[pos + 58:pos + 60] != b"\x60\n":
        raise ValueError(f"invalid archive member header at byte {pos}")
    n = bytes(data[pos + 48:pos + 58]).strip(b" ")
    if not n.isdigit() or not int(n):
        raise ValueError(f"invalid archive member size at byte {pos}")
    return bytes(data[pos:pos + 16]).rstrip(b" "), int(n)


def block(data, pos):
    name, size = header(data, pos)
    start, end = pos + 60, pos + 60 + size
    if name.startswith(b"#1/"):
        if not name[3:].isdigit() or not 0 < int(name[3:]) < size:
            raise ValueError(f"invalid BSD member name at byte {pos}")
        start += int(name[3:])
        name = bytes(data[pos + 60:start]).rstrip(b"\0")
    if end > len(data) or (end & 1 and data[end:end + 1] not in (b"\n", b"\0")):
        raise ValueError(f"{name!r}: truncated archive member at byte {pos}")
    return name, memoryview(data)[start:end], end + (end & 1)


def index(label, data):
    bsd = label.startswith(b"__.SYMDEF")
    if not (label in (b"/", b"/SYM64/") or re.fullmatch(rb"__\.SYMDEF(?:_64)?(?: SORTED)?", label)):
        raise ValueError("missing or unsupported archive index")
    width = 8 if b"64" in label else 4

    def number(pos):
        if pos + width > len(data):
            raise ValueError("truncated archive index")
        return int.from_bytes(data[pos:pos + width], "little" if bsd else "big")

    n = number(0)
    if bsd and n % (width * 2):
        raise ValueError("invalid BSD archive index size")
    count = n // (2 * width) if bsd else n
    if not 0 < count <= 8192:
        raise ValueError("invalid archive index count")
    cursor = width + (n + width if bsd else count * width)
    limit = cursor + number(width + n) if bsd else len(data)
    if limit > len(data) or cursor > limit:
        raise ValueError("invalid archive index size")
    strings = {}
    for _ in range(count):
        end = data.find(b"\0", cursor, limit)
        if end <= cursor or end - cursor > 4096:
            raise ValueError("invalid archive index symbol")
        strings[cursor] = data[cursor:end]
        cursor = end + 1
    if bsd:
        if len(data) - cursor >= 8 or any(data[cursor:]):
            raise ValueError("invalid BSD archive index padding")
    elif cursor != limit and not (cursor & 1 and data[cursor:] in (b"\n", b"\0")):
        raise ValueError("invalid archive index padding")
    names = list(strings)
    if len(set(strings.values())) != count:
        raise ValueError("duplicate archive index definition")
    by_header = {}
    previous = b""
    for i in range(count):
        entry = width + i * width * (2 if bsd else 1)
        symbol = strings.pop(names[0] + number(entry) if bsd else names[i], None)
        if not symbol or (label.endswith(b" SORTED") and previous >= symbol):
            raise ValueError("invalid BSD archive index symbol reference or order")
        previous = symbol
        by_header.setdefault(number(entry + width * bsd), []).append(symbol)
    return by_header


def entries(data):
    thin = data[:8] == THIN
    if not thin and data[:8] != ARCHIVE:
        raise ValueError("invalid archive")
    label, table, pos = block(data, 8)
    claims = index(label, bytes(table))
    paths = {}
    if data[pos:pos + 2] == b"//":
        _, table, pos = block(data, pos)
        names = bytes(table)
        offset = 0
        while offset < len(names):
            if offset & 1 and names[offset:] in (b"\0", b"\n"):
                break
            stop = names.find(b"/\n", offset)
            if stop <= offset or stop - offset >= 4096 or len(paths) >= MAX_MEMBERS:
                raise ValueError("invalid thin archive name table")
            path = names[offset:stop].decode("utf8")
            if (re.search(r"[\\:\x00-\x1f\x7f]", path) or
                    any(part in ("", ".", "..") for part in path.split("/"))):
                raise ValueError(f"invalid thin member path {path!r}")
            paths[offset] = path
            offset = stop + 2
    result, used, refs = [], set(), set()
    while pos < len(data):
        if len(result) >= MAX_MEMBERS:
            raise ValueError("archive member limit")
        at, select = pos, None
        if thin:
            label, size = header(data, pos)
            match = re.fullmatch(rb"/(\d+)(?::(\d+))?", label)
            if not match or int(match[1]) not in paths or not 20 <= size <= LIMIT:
                raise ValueError("invalid thin member reference or size")
            name = paths[int(match[1])]
            if match[2]:
                select = int(match[2])
                if select < 8:
                    raise ValueError("invalid nested archive offset")
            used.add(int(match[1]))
            payload = size
            pos += 60
        else:
            label, payload, pos = block(data, pos)
            name = (paths.get(int(label[1:])) if re.fullmatch(rb"/\d+", label)
                    else label.removesuffix(b"/").decode("utf8"))
            if not name or name in (".", "..") or re.search(r"[\\:/\x00-\x1f\x7f]", name):
                raise ValueError(f"invalid archive member name {name!r} at byte {at}")
        if (name, select) in refs:
            raise ValueError("duplicate archive member")
        refs.add((name, select))
        result.append((at, name, payload, select, sorted(claims.pop(at, []))))
    if claims or (thin and len(used) != len(paths)):
        raise ValueError("invalid archive index offset or unused thin member path")
    return result


def thin_members(data):
    if data[:8] != THIN:
        raise ValueError("invalid thin archive")
    return [(name, size) for _, name, size, _, _ in entries(data)]


def child(parent, name, remaining, identities):
    path = parent
    for part in name.split("/"):
        path /= part
        info = path.lstat()
        if (stat.S_ISLNK(info.st_mode) or
                (os.name == "nt" and info.st_file_attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT)):
            raise ValueError(f"linked thin input {path}")
    if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1 or not info.st_ino:
        raise ValueError(f"expected regular thin member with one link {path}")
    key = (info.st_dev, info.st_ino)
    if key in identities:
        raise ValueError(f"duplicate thin member {name}")
    identities.add(key)
    if not 0 < info.st_size <= remaining:
        raise ValueError("thin capture budget exceeded")
    with path.open("rb") as stream:
        before = os.fstat(stream.fileno())
        if not os.path.samestat(info, before) or before.st_nlink != 1 or before.st_size != info.st_size:
            raise ValueError(f"thin member replaced {path}")
        data = stream.read(info.st_size)
        after = os.fstat(stream.fileno())
        if (len(data) != info.st_size or after.st_size != info.st_size or
                after.st_mtime_ns != before.st_mtime_ns or after.st_ctime_ns != before.st_ctime_ns):
            raise ValueError(f"thin member changed {path}")
    return path, data


def walk(source, data, identities=None):
    """Resolve only thin path fields. Embedded member labels never reach open()."""
    source = Path(source)
    identities = set() if identities is None else identities
    cache, hashes, order, leaves = {}, {}, [], []
    remaining = LIMIT - len(data)
    stack = [(source, "", data, None, None, None, 0)]
    count = symbols = 0
    if data[:8] == THIN:
        top = source.stat()
        identities.add((top.st_dev, top.st_ino))
    while stack:
        path, prefix, body, select, expected, outer, depth = stack.pop()
        if remaining < 0 or depth >= 16:
            raise ValueError("nested archive capture limit")
        try:
            members = entries(body)
        except ValueError as exc:
            tag = "nested archive" if depth else "thin bitcode archive" if body[:8] == THIN else "archive"
            raise ValueError(f"{prefix}: invalid {tag}: {exc}") from exc
        count += len(members)
        symbols += sum(len(e[4]) for e in members)
        if count > MAX_MEMBERS or symbols > 8192:
            raise ValueError("archive traversal budget exceeded")
        if select is not None:
            members = [e for e in members if e[0] == select]
            if len(members) != 1 or len(members[0][2]) != expected:
                raise ValueError(f"{prefix}: nested archive offset or size mismatch")
        if outer is not None and sorted(s for e in members for s in e[4]) != outer:
            raise ValueError(f"{prefix}: nested archive index mismatch")
        pending = []
        for offset, name, obj, selected, claims in members:
            label = prefix + name
            if len(label.encode("utf8")) >= 4096:
                raise ValueError(f"archive path limit at offset {offset}")
            current = path
            if body[:8] == THIN:
                current = path.parent / name
                size = obj
                if current in cache:
                    obj = cache[current]
                    if selected is None or obj[:8] != ARCHIVE:
                        raise ValueError(f"duplicate thin member {current}")
                else:
                    try:
                        current, obj = child(path.parent, name, remaining, identities)
                    except (ValueError, OSError) as exc:
                        raise ValueError(f"{label}: {exc}") from exc
                    cache[current] = obj
                    hashes[current] = hashlib.sha256(obj).hexdigest()
                    remaining -= len(obj)
                order.append(current)
                if selected is None and len(obj) != size:
                    raise ValueError(f"{name}: thin member size changed")
                if selected is not None:
                    if obj[:8] != ARCHIVE:
                        raise ValueError(f"{name}: invalid nested archive")
                    label += f":{selected}"
            else:
                size = len(obj)
                if obj[:8] == THIN:
                    raise ValueError(f"{name}: embedded thin archive lacks a directory")
            if obj[:8] in (ARCHIVE, THIN):
                pending.append((current, label + "/", obj, selected, size, claims, depth + 1))
            else:
                pending.append((None, label, obj, None, None, claims, 0))
        # Keep the final order depth first even when leaves and containers alternate.
        for entry in reversed(pending):
            stack.append(entry)
        while stack and stack[-1][0] is None:
            _, label, obj, _, _, claims, _ = stack.pop()
            leaves.append((label, bytes(obj), claims))
    return leaves, hashes, order
