"""Small indexed GNU thin archives for the driver and offline review tests."""
import struct


def thin_archive(entries, *, pad=b"\n", symbols=None):
    """One symbol per external (relative path, object bytes) pair."""
    def header(name, size):
        return f"{name:<16}{0:<12}{0:<6}{0:<6}{644:<8}{size:<10}`\n".encode()

    if symbols is None:
        symbols = [f"_symbol{i}".encode() for i in range(len(entries))]
    if len(symbols) != len(entries):
        raise ValueError("expected one symbol per member")
    names = bytearray()
    members = bytearray()
    for path, obj in entries:
        members.extend(header(f"/{len(names)}", len(obj)))
        names.extend(path.encode("utf8") + b"/\n")
    if len(names) % 2:
        names.extend(pad)
    strings = b"".join(name + b"\0" for name in symbols)
    if len(strings) % 2:
        strings += pad
    count = len(entries)
    first = 8 + 2 * 60 + 4 * (count + 1) + len(strings) + len(names)
    index = struct.pack(">I", count)
    index += b"".join(struct.pack(">I", first + 60 * i) for i in range(count))
    index += strings
    return (b"!<thin>\n" + header("/", len(index)) + index +
            header("//", len(names)) + names + members)
