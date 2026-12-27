"""Offline verification of Clang's small, function-only arm64 macOS object profile.

The archive is a self-contained BSD archive. Consumers run the normal Meo
driver's independent archive, provider and final-image checks.
"""
import hashlib
import re
import struct


UINT32_MAX = (1 << 32) - 1
SEGMENT, BUILD_VERSION, SYMTAB, DYSYMTAB = 0x19, 0x32, 2, 0xB
FUNCTION = re.compile(rb"_[A-Za-z_][A-Za-z0-9_]*")
MAGIC = b"!<arch>\n"


def _require(condition, reason):
    if not condition:
        raise ValueError(reason)


def _sections(data):
    """Check the complete file layout before following any symbol or relocation."""
    _require(32 <= len(data) <= UINT32_MAX, "invalid Mach-O file size")
    magic, cpu, subtype, kind, count, length, flags, reserved = struct.unpack_from("<8I", data)
    _require((magic, cpu, subtype, kind) == (0xFEEDFACF, 0x0100000C, 0, 1),
             "expected a single arm64 Mach-O object")
    end = 32 + length
    _require(count == 4 and end <= len(data) and flags == 0x2000 and not reserved,
             "unsupported Mach-O header or load commands")
    commands = {}
    pos = 32
    for _ in range(count):
        _require(pos + 8 <= end, "truncated load command")
        cmd, size = struct.unpack_from("<II", data, pos)
        _require(cmd not in commands and size >= 8 and size % 8 == 0 and pos + size <= end,
                 f"invalid load command at byte {pos}")
        commands[cmd] = (pos, size)
        pos += size
    _require(pos == end and commands.keys() == {SEGMENT, BUILD_VERSION, SYMTAB, DYSYMTAB},
             "unexpected Mach-O load commands")
    pos, size = commands[BUILD_VERSION]
    _require(size == 24, "invalid build version")
    platform, minimum, sdk, tools = struct.unpack_from("<4I", data, pos + 8)
    _require(platform == 1 and minimum == 0xB0000 and (not sdk or sdk >= minimum) and not tools,
             "expected macOS 11.0 deployment target")
    pos, size = commands[SEGMENT]
    _require(size in (152, 232), "unsupported segment layout")
    name, vm, vsize, start, span, _, _, count, flags = struct.unpack_from("<16s4Q4I", data, pos + 8)
    _require(not any(name) and not vm and not flags and start == end and vsize == span and
             start + span <= len(data) and size == 72 + count * 80, "invalid segment range")
    sections = []
    payload_end = 0
    cursor = (start + span + 7) & ~7
    for index in range(count):
        section = struct.unpack_from("<16s16sQQ8I", data, pos + 72 + index * 80)
        name, segment, address, length, offset, align, rel, nrel, attrs, *reserved = section
        expected = ((b"__text", b"__TEXT", 0x80000400) if index == 0 else
                    (b"__compact_unwind", b"__LD", 0x02000000))
        _require((name.rstrip(b"\0"), segment.rstrip(b"\0"), attrs) == expected and not any(reserved),
                 f"unsupported section {name!r}")
        _require(2 <= align <= 31 and address >= payload_end and address % (1 << align) == 0 and
                 offset == start + address and length and length % 4 == 0 and address + length <= span,
                 "invalid section range")
        _require((rel == cursor if nrel else not rel) and cursor + nrel * 8 <= len(data),
                 "invalid relocation table range")
        cursor += nrel * 8
        payload_end = address + length
        sections.append((address, length, offset, rel, nrel))
    _require(sections[0][0] == 0 and payload_end == span, "invalid object layout")
    pos, size = commands[SYMTAB]
    _require(size == 24, "invalid symbol table")
    symbols, count, strings, length = struct.unpack_from("<4I", data, pos + 8)
    _require(symbols == cursor and count and strings == symbols + count * 16 and
             length and strings + length == len(data) and not data[strings] and not data[-1],
             "invalid symbol or string range")
    pos, size = commands[DYSYMTAB]
    _require(size == 80, "invalid dynamic symbol table")
    start, local, first, defined, undef, imported, *other = struct.unpack_from("<18I", data, pos + 8)
    _require(start == 0 and first == local and defined and undef == first + defined and
             count == undef + imported and not any(other), "unsupported dynamic symbols")
    return sections, symbols, strings, count, first, undef


def _inspect(data):
    sections, symbols, strings, count, first, undef = _sections(data)
    names = []
    seen = set()
    for i in range(count):
        offset, kind, section, desc, value = struct.unpack_from("<IBBHQ", data, symbols + i * 16)
        pos = strings + offset
        _require(pos < len(data) and data[pos] and not desc, f"invalid or weak symbol {i}")
        if i < undef:
            _require(kind == (0x0E if i < first else 0x0F) and 1 <= section <= len(sections),
                     f"invalid section symbol {i}")
            address, length = sections[section - 1][:2]
            _require(address <= value < address + length and value % 4 == 0, f"invalid symbol {i} offset")
            if i < first:
                continue
            _require(section == 1, "only C function definitions are supported")
        else:
            _require(kind == 1 and not section and not value, f"unsupported import {i}")
        # The string-table range and final terminator have already been checked.
        name = data[pos:data.index(b"\0", pos)]
        _require(FUNCTION.fullmatch(name), f"unsupported external name {name!r}")
        name = name[1:].decode("ascii")
        _require(name not in seen, f"duplicate symbol {name}")
        seen.add(name)
        names.append(name)

    _, text_size, offset, rel, nrel = sections[0]
    calls = set()
    sites = set()
    for i in range(nrel):
        address, bits = struct.unpack_from("<II", data, rel + i * 8)
        target = bits & 0xFFFFFF
        # ARM64_RELOC_BRANCH26, external, PC-relative, 4-byte B/BL, no addend.
        _require(bits >> 24 == 0x2D and first <= target < count and address % 4 == 0 and
                 address + 4 <= text_size and address not in sites and
                 struct.unpack_from("<I", data, offset + address)[0] in (0x14000000, 0x94000000),
                 f"unsupported call relocation at byte {rel + i * 8}")
        sites.add(address)
        calls.add(target)
    _require(all(i in calls for i in range(undef, count)), "import without direct call")

    if len(sections) == 2:
        _, length, offset, rel, nrel = sections[1]
        _require(length == nrel * 32, "invalid compact unwind record count")
        sites.clear()
        for i in range(nrel):
            address, bits = struct.unpack_from("<II", data, rel + i * 8)
            # Only local, 8-byte ARM64_RELOC_UNSIGNED references to __text.
            _require(bits == 0x06000001 and address % 32 == 0 and address < length and address not in sites,
                     "unsupported unwind relocation")
            sites.add(address)
            start, size, encoding, personality, lsda = struct.unpack_from("<QIIQQ", data, offset + address)
            _require(start % 4 == 0 and size and start + size <= text_size and
                     not (encoding & 0x70000000 or personality or lsda), "unsupported unwind record")
    return names[:undef - first], names[undef - first:]


def _providers(objects, exports):
    records = []
    owners = {}
    for i, (name, data) in enumerate(objects):
        try:
            definitions, imports = _inspect(data)
        except ValueError as exc:
            raise ValueError(f"{name}: {exc}") from exc
        for symbol in definitions:
            if symbol in owners:
                raise ValueError(f"{name}: duplicate definition {symbol} from {owners[symbol]}")
            owners[symbol] = name
        records.append(dict(name=name, member=f"meo_m_{i:08x}.o", definitions=definitions,
                            imports=imports, sha256=hashlib.sha256(data).hexdigest()))
    for record in records:
        for symbol in record["imports"]:
            if symbol not in owners:
                raise ValueError(f"{record['name']}: unexpected import {symbol}")
    _require(exports and len(set(exports)) == len(exports), "expected unique C exports")
    for symbol in exports:
        if symbol not in owners:
            raise ValueError(f"missing definition {symbol} in supplied objects")
    return records


def _header(name, offset, payload):
    # Darwin's extended names include alignment padding before object data.
    encoded = name.encode("ascii")
    size = 16 if name == "__.SYMDEF" else len(encoded) + (-(offset + 60 + len(encoded)) % 8)
    _require(offset + 60 + size + payload <= UINT32_MAX, "archive exceeds BSD index range")
    fields = f"#1/{size:<13}{0:<12}{0:<6}{0:<6}{0:<8}{size + payload:<10}`\n"
    return fields.encode("ascii") + encoded.ljust(size, b"\0")


def _pack(objects, records):
    strings = bytearray()
    entries = []
    for i, record in enumerate(records):
        for name in record["definitions"]:
            entries.append((len(strings), i))
            strings.extend(b"_" + name.encode("ascii") + b"\0")
    strings.extend(bytes(-len(strings) % 4))
    index_size = 8 + 8 * len(entries) + len(strings)
    header = _header("__.SYMDEF", len(MAGIC), index_size)
    cursor = len(MAGIC) + len(header) + index_size
    offsets = []
    members = []
    for record, (_, data) in zip(records, objects):
        prefix = _header(record["member"], cursor, len(data))
        offsets.append(cursor)
        members.extend((prefix, data))
        cursor += len(prefix) + len(data)
    table = bytearray(struct.pack("<I", len(entries) * 8))
    for string, member in entries:
        table.extend(struct.pack("<II", string, offsets[member]))
    table.extend(struct.pack("<I", len(strings)))
    table.extend(strings)
    return b"".join([MAGIC, header, table, *members])


def _verify(archive, objects, records, exports):
    """Read back the actual bytes and match every index entry to a verified definition."""
    start = len(MAGIC) + 60 + 16
    _require(archive.startswith(MAGIC) and start + 8 <= len(archive), "invalid BSD archive")
    size, = struct.unpack_from("<I", archive, start)
    _require(size % 8 == 0 and start + size + 8 <= len(archive), "invalid BSD index")
    length, = struct.unpack_from("<I", archive, start + size + 4)
    end = start + size + 8 + length
    _require(end <= len(archive) and archive[len(MAGIC):start] == _header("__.SYMDEF", len(MAGIC), end - start),
             "invalid BSD index size")
    cursor = end
    captured = []
    index = start + 4
    string = start + size + 8
    for record, (label, source) in zip(records, objects):
        prefix = _header(record["member"], cursor, len(source))
        _require(archive.startswith(prefix, cursor), f"{label}: invalid archive header")
        for symbol in record["definitions"]:
            spelling = b"_" + symbol.encode("ascii") + b"\0"
            _require(index < start + size + 4 and struct.unpack_from("<II", archive, index) ==
                     (string - start - size - 8, cursor) and string + len(spelling) <= end and
                     archive.startswith(spelling, string), f"{label}: wrong BSD index for {symbol}")
            index += 8
            string += len(spelling)
        cursor += len(prefix)
        captured.append((label, archive[cursor:cursor + len(source)]))
        cursor += len(source)
    _require(index == start + size + 4 and end - string < 4 and not any(archive[string:end]) and
             cursor == len(archive), "unexpected archive data")
    _require(_providers(captured, exports) == records, "archive changed definitions, references or object bytes")


def prepare_archive(objects, exports):
    """Validate (source label, object bytes) pairs and return indexed bytes and provenance."""
    records = _providers(objects, exports)
    archive = _pack(objects, records)
    _verify(archive, objects, records, exports)
    return archive, records
