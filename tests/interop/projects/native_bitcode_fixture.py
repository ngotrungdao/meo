"""Small GNU indexed archives of Apple-target C bitcode for author tests."""
import struct


def indexed_bitcode(entries):
    """Pack (filename, bytes, unprefixed C definitions) triples."""
    def member(name, body):
        if len(name) > 16:
            raise ValueError(name)
        return (f"{name:<16}{0:<12}{0:<6}{0:<6}{644:<8}{len(body):<10}`\n".encode() +
                body + (b"\n" if len(body) % 2 else b""))

    names = [b"_" + symbol.encode() + b"\0" for _, _, symbols in entries for symbol in symbols]
    size = 4 + len(names) * 4 + sum(map(len, names))
    offset = 8 + 60 + size + size % 2
    offsets, objects = [], []
    for name, data, symbols in entries:
        offsets.extend([offset] * len(symbols))
        objects.append(member(name + "/", data))
        offset += len(objects[-1])
    index = struct.pack(f">{len(names) + 1}I", len(names), *offsets) + b"".join(names)
    return b"!<arch>\n" + member("/", index) + b"".join(objects)
