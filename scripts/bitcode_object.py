"""Strict x86-64 relocatable object checks for the scalar author profile."""
import hashlib
import re
import struct

from archive_input import entries


def require(ok, what):
    if not ok:
        raise ValueError("unsupported or malformed " + what)


def view(data, pos, length):
    require(pos >= 0 and pos + length <= len(data), "object extent")
    return data[pos:pos + length]


def string(data, pos):
    end = data.find(b"\0", pos)
    require(0 <= pos <= end, "symbol name")
    return data[pos:end]


def cname(raw):
    require(re.fullmatch(rb"[A-Za-z_][A-Za-z0-9_]*", raw), "C symbol")
    return raw.decode("ascii")


def elf(data):
    require(len(data) >= 64 and data[:9] == b"\x7fELF\2\1\1\0\0" and
            struct.unpack_from("<HHI", data, 16) == (1, 62, 1), "ELF target")
    start, = struct.unpack_from("<Q", data, 40)
    stride, count, names = struct.unpack_from("<HHH", data, 58)
    require(0 < names < count and stride == 64 and start + count * 64 <= len(data), "ELF table")
    sections = [struct.unpack_from("<IIQQQQIIQQ", data, start + 64 * i) for i in range(count)]
    table = next((s for s in sections if s[1] == 2), None)
    require(table and table[6] < count and table[9] == 24 and table[5] % 24 == 0, "ELF symbols")
    strings = view(data, *sections[table[6]][4:6])
    labels = view(data, *sections[names][4:6])
    syms = view(data, *table[4:6])
    definitions, imports = [], []
    for s in sections:
        label = string(labels, s[0])
        require((s[1] in (0, 1, 2, 3, 4, 0x6fff4c03) or (s[1] == 0x70000001 and label == b".eh_frame")) and
                (s[1] != 2 or s == table) and not s[2] & (1 | 0x200 | 0x400) and
                (not s[2] & 2 or label in (b".text", b".eh_frame") or label.startswith(b".rodata")),
                "ELF section " + repr(label))
        payload = view(data, *s[4:6])
        if s[1] == 4:
            require(s[9] == 24 and not len(payload) % 24 and s[6] < count and sections[s[6]] == table
                    and 0 < s[7] < count, "ELF relocation table")
            for pos, info, _ in struct.iter_unpack("<QQq", payload):
                require(info >> 32 < len(syms) // 24 and info & 0xffffffff in (2, 4)
                        and pos + 4 <= sections[s[7]][5], "ELF relocation")
    for name, kind, other, section, pos, n in struct.iter_unpack("<IBBHQQ", syms):
        raw = string(strings, name)
        if not kind >> 4:
            continue
        require(kind >> 4 == 1 and other == 0, "ELF binding")
        if section:
            require(section < count and kind == 18 and sections[section][2] & 4 and
                    n and pos + n <= sections[section][5], "ELF function")
            definitions.append(cname(raw))
        else:
            require(kind in (16, 18) and not pos, "ELF import")
            imports.append(cname(raw))
    return sorted(definitions), sorted(imports)


def coff(data):
    require(len(data) >= 20, "COFF header")
    machine, count, _, table, n, extra, flags = struct.unpack_from("<HHIIIHH", data)
    require(machine == 0x8664 and count and not extra and not flags and
            20 + 40 * count <= table and table + 18 * n + 4 <= len(data), "COFF target")
    strings = table + 18 * n
    length, = struct.unpack_from("<I", data, strings)
    labels = view(data, strings, length)
    sections, relocations, primary = [], set(), set()
    for i in range(count):
        raw, _, _, size, offset, rel, _, num, _, attrs = struct.unpack_from(
            "<8sIIIIIIHHI", data, 20 + i * 40)
        label = raw.rstrip(b"\0")
        if label.startswith(b"/") and label[1:].isdigit():
            label = string(labels, int(label[1:]))
        require((label == b".debug$S" and not num and attrs & 0x02000000 and not attrs & 0x20000000) or
                label in (b".text", b".xdata", b".pdata", b".llvm_addrsig", b".rdata") or
                (label in (b".data", b".bss") and not size), "COFF section " + repr(label))
        require(not attrs & 0x1000 and offset + size <= table and rel + num * 10 <= table,
                "COFF section extent or COMDAT")
        for pos, symbol, kind in struct.iter_unpack("<IIH", view(data, rel, num * 10)):
            require(pos + 4 <= size and symbol < n and kind in (3, 4), "COFF relocation")
            relocations.add(symbol)
        sections.append((attrs, size))
    definitions, imports = [], []
    i = 0
    while i < n:
        primary.add(i)
        raw, value, section, kind, storage, aux = struct.unpack_from("<8sIhHBB", data, table + i * 18)
        i += aux + 1
        require(i <= n and storage in (2, 3, 103), "COFF symbol storage")
        if storage != 2:
            continue
        name = string(labels, int.from_bytes(raw[4:], "little")) if not any(raw[:4]) else raw.rstrip(b"\0")
        if section:
            require(0 < section <= count and kind == 32 and sections[section - 1][0] & 0x20
                    and value < sections[section - 1][1], "COFF function")
            definitions.append(cname(name))
        else:
            require(not value and not aux, "COFF import")
            imports.append(cname(name))
    require(relocations <= primary, "COFF auxiliary relocation")
    return sorted(definitions), sorted(imports)


def pack(objects, exports, inspect):
    def member(label, data):
        return (f"{label:<16}{0:<12}{0:<6}{0:<6}{644:<8}{len(data):<10}\x60\n".encode()
                + data + (b"\n" if len(data) & 1 else b""))

    records, members, index = [], [], {}
    for i, (name, obj) in enumerate(objects):
        definitions, imports = inspect(obj)
        require(definitions and set(imports) <= set(exports), "object imports or definitions")
        for symbol in definitions:
            require(symbol not in index, "duplicate native definition")
            index[symbol] = i
        label = f"meo{i}.o"
        records.append(dict(name=name, member=label, definitions=definitions, imports=imports,
                            sha256=hashlib.sha256(obj).hexdigest()))
        members.append(member(label + "/", obj))
    require(set(exports) == set(index), "native exports")
    strings = b"".join(s.encode() + b"\0" for s in index)
    cursor = 68 + 4 * (len(index) + 1) + len(strings) + len(strings) % 2
    offsets = []
    for item in members:
        offsets.append(cursor)
        cursor += len(item)
    require(cursor <= 0xffffffff, "native index extent")
    table = struct.pack(">I", len(index)) + b"".join(struct.pack(">I", offsets[i]) for i in index.values())
    result = b"!<arch>\n" + member("/", table + strings) + b"".join(members)
    verified = entries(result)
    require(len(verified) == len(records), "archive count")
    for entry, record in zip(verified, records):
        require(record["member"] == entry[1] and [s.encode() for s in record["definitions"]] == entry[4]
                and hashlib.sha256(entry[2]).hexdigest() == record["sha256"], "archive readback")
    return result, records
