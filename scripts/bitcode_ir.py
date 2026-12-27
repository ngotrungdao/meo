"""Offline checks for the ordinary, unoptimized Clang C bitcode profile.

Clang can replace both target fields when it reads IR. Inspect the original
module records first. Clang remains the decoder for types and function bodies.
"""
import re
import struct


class _Bits:
    """A cursor limited to the declared extent of a single LLVM block."""

    def __init__(self, data, start, end):
        self.data, self.pos, self.end = data, start, end

    def error(self, reason):
        raise ValueError(f"invalid LLVM bitcode at bit {self.pos}: {reason}")

    def take(self, width):
        if width < 0 or self.pos + width > self.end:
            self.error("truncated record")
        byte, shift = divmod(self.pos, 8)
        self.pos += width
        word = int.from_bytes(self.data[byte:(self.pos + 7) // 8], "little")
        return (word >> shift) & ((1 << width) - 1)

    def vbr(self, width):
        value = 0
        for shift in range(0, 64, width - 1):
            value |= self.take(width - 1) << shift
            if not self.take(1) and value.bit_length() <= 64:
                return value
        self.error("oversized variable-width integer")

    def align(self):
        if self.take(-self.pos % 32):
            self.error("invalid alignment padding")

    def block(self):
        kind, width = self.vbr(8), self.vbr(4)
        self.align()
        length = self.take(32) * 32
        if not 2 <= width <= 32 or not length or length > self.end - self.pos:
            self.error("truncated or invalid block")
        start = self.pos
        self.pos += length
        return kind, width, _Bits(self.data, start, self.pos)

    def abbreviation(self):
        count = self.vbr(5)
        if not 1 <= count <= 32:
            self.error("unsupported abbreviation size")
        fields = []
        for i in range(count):
            if self.take(1):
                fields.append((0, self.vbr(8)))
                continue
            kind = self.take(3)
            if kind in (1, 2):  # Fixed or VBR
                width = self.vbr(5)
                if not kind <= width <= 32:
                    self.error("invalid field width")
            elif kind == 4 or (kind == 3 and i == count - 2):  # Char6 or trailing Array
                width = 0
            else:
                self.error("unsupported module abbreviation")
            fields.append((kind, width))
        return fields

    def field(self, kind, width):
        if kind == 0:
            return width
        if kind == 1:
            return self.take(width)
        if kind == 2:
            return self.vbr(width)
        if kind == 4:
            return b"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._"[self.take(6)]
        self.error("invalid array element")

    def records(self, width):
        # Only the identification and module headers are decoded here.
        # Limit lengths before constructing operand lists from input counts.
        abbrevs = []
        while self.pos < self.end:
            code = self.take(width)
            if code == 0:  # END_BLOCK
                self.align()
                if self.pos != self.end:
                    self.error("data after end of block")
                return
            if code == 1:  # ENTER_SUBBLOCK
                kind, _, _ = self.block()
                if kind in (20, 24):  # GLOBALVAL_SUMMARY and FULL_LTO_GLOBALVAL_SUMMARY
                    self.error("unsupported LTO summary")
            elif code == 2:  # DEFINE_ABBREV
                if len(abbrevs) >= min(64, (1 << width) - 4):
                    self.error("too many abbreviations")
                abbrevs.append(self.abbreviation())
            elif code == 3:  # UNABBREV_RECORD
                key, count = self.vbr(6), self.vbr(6)
                if count > 8192:
                    self.error("oversized module record")
                yield key, [self.vbr(6) for _ in range(count)]
            else:
                if code - 4 >= len(abbrevs):
                    self.error("unknown abbreviation")
                values = []
                repeat = 1
                for kind, size in abbrevs[code - 4]:
                    if kind == 3:
                        repeat = self.vbr(6)
                        if repeat > 8192:
                            self.error("oversized module array")
                    else:
                        values.extend(self.field(kind, size) for _ in range(repeat))
                if not values:
                    self.error("empty record")
                yield values[0], values[1:]
        self.error("unterminated block")


def _module_stream(data):
    start, end = 0, len(data)
    if data[:4] == b"\xde\xc0\x17\x0b":  # Darwin wrapper, padded to a 16-byte boundary
        if end < 20:
            raise ValueError("truncated LLVM bitcode wrapper")
        version, start, size, cpu = struct.unpack_from("<4I", data, 4)
        end = start + size
        if (version or start != 20 or cpu not in (0xffffffff, 0x0100000c)
                or len(data) != ((end + 15) & ~15) or any(data[end:])):
            raise ValueError("invalid LLVM bitcode wrapper size, target or version")
    if data[start:start + 4] != b"BC\xc0\xde" or end % 4 or end <= start + 4:
        raise ValueError("invalid or truncated LLVM bitcode")

    stream = _Bits(data, (start + 4) * 8, end * 8)
    if stream.take(2) != 1:
        stream.error("missing identification block")
    kind, width, block = stream.block()
    if kind != 13 or block.end - block.pos > 4096:
        block.error("invalid producer identification block")
    records = list(block.records(width))
    if (len(records) != 2 or records[0][0] != 1 or not records[0][1] or records[1] != (2, [0])
            or any(c < 32 or c > 126 for c in records[0][1])):
        block.error("unsupported producer identification")
    return bytes(records[0][1]).decode("ascii"), stream


def bitstream_producer(data):
    """Apple and upstream Clang use different LLVM identification schemes."""
    return _module_stream(data)[0]


def check_bitcode(data, triple, layout, producer):
    """Check the original bitstream before allowing Clang to read the module."""
    actual, stream = _module_stream(data)
    if actual != producer:
        stream.error(f"incompatible LLVM producer {actual}, expected {producer}")
    for expected in (8, 25, 23):
        if stream.take(2) != 1:
            stream.error("expected a top-level block")
        kind, width, block = stream.block()
        if kind != expected:
            stream.error("expected ordinary single-module bitcode without LTO")
        if kind == 8:
            required = {1: ("module version", [2]), 2: ("target triple", list(triple.encode())),
                        3: ("data layout", list(layout.encode()))}
            for code, fields in block.records(width):
                if code in required:
                    name, wanted = required.pop(code)
                    if fields != wanted:
                        block.error(f"incompatible {name}")
                elif code == 17:  # MODULE_CODE_HASH
                    block.error("unsupported LTO module hash")
                elif code not in (8, 13, 16, 20):
                    block.error(f"unsupported module record {code}")
            if required:
                block.error("missing module version, target triple or data layout")
    if stream.pos != stream.end:
        stream.error("trailing blocks or multiple modules")


_TYPE = r"(?:i32|i64|double|float)"
_NAME = r"[A-Za-z_][A-Za-z0-9_]*"
_LOCAL = r"%[\w.]+"
_VALUE = rf"(?:{_LOCAL}|-?[0-9]+(?:\.[0-9]+e[+-][0-9]+)?|0x[0-9A-F]+)"
_FUNCTION = re.compile(rf"(define|declare) (?:dso_local )?({_TYPE}) @({_NAME})\(([^()]*)\) (#\d+)( \{{)?")
_CALL = re.compile(rf"{_LOCAL} = call ({_TYPE}) @({_NAME})\(([^()]*)\)")
_INSTRUCTION = re.compile(
    rf"ret {_TYPE} {_VALUE}|store {_TYPE} {_VALUE}, ptr {_LOCAL}, align [48]|"
    rf"{_LOCAL} = (?:alloca {_TYPE}, align [48]|load {_TYPE}, ptr {_LOCAL}, align [48]|"
    rf"(?:add|sub|mul)(?: nsw)? i(?:32|64) {_VALUE}, {_VALUE}|"
    rf"f(?:add|sub|mul|div) (?:double|float) {_VALUE}, {_VALUE}|fneg (?:double|float) {_VALUE})")


def _signature(result, arguments, kind):
    signature = [result]
    suffix = {"define": " " + _LOCAL, "declare": "", "call": " " + _VALUE}[kind]
    if arguments:
        for arg in arguments.split(", "):
            match = re.fullmatch(rf"({_TYPE})(?: noundef)?{suffix}", arg)
            if not match:
                raise ValueError(f"unsupported bitcode {kind} argument {arg!r}")
            signature.append(match[1])
    return signature


def _check_attrs(attrs, baseline, definition, name):
    if definition and not {"optnone", "noinline"}.issubset(attrs):
        raise ValueError(f"unsupported optimization on {name}, expected -O0")
    # A declaration normally carries the same target options and none of
    # the code-generation attributes of a definition. Reject attributes
    # on direct call sites separately through the exact instruction grammar.
    wanted = baseline[0 if definition else 1]
    if sorted(attrs) != sorted(wanted):
        raise ValueError(f"incompatible bitcode target or function attributes on {name}")


def check_ir(ir, triple, layout, producer, reference_ir):
    """Inspect Clang's canonical textual rendering, without running optimization passes."""
    ir = ir.replace("\r\n", "\n")
    if re.search(r'^define .* !guid |^!\d+ = .*!"(?:EnableSplitLTOUnit|ThinLTO|UnifiedLTO)"', ir, re.M):
        raise ValueError("unsupported LTO bitcode")
    if re.search(r'^  %[^ ]+ = \w+ (?:fast|contract|reassoc|nnan|ninf|nsz|arcp|afn)\s|'
                 r'^attributes .*"(?:unsafe-fp-math|no-nans-fp-math|no-infs-fp-math|'
                 r'no-signed-zeros-fp-math)"="true"', ir, re.M):
        raise ValueError("unsupported floating-point optimization in bitcode")
    ident = re.findall(r"^!llvm.ident = !\{(!\d+)\}$", ir, re.M)
    lines = ir.splitlines()
    if len(ident) != 1 or ident[0] + ' = !{!"' + producer + '"}' not in lines:
        raise ValueError("incompatible bitcode producer, expected " + producer)
    if f'target triple = "{triple}"' not in lines or f'target datalayout = "{layout}"' not in lines:
        raise ValueError("incompatible bitcode target triple or data layout")

    reference = re.search(r"^attributes #0 = \{ (.*) \}\r?$", reference_ir, re.M)
    if not reference:
        raise ValueError("cannot identify installed Clang bitcode attributes")
    decl = re.search(r'^attributes #1 = \{ (.*) \}\r?$', reference_ir, re.M)
    baseline = (reference[1].split(), decl[1].split() if decl else
                [a for a in reference[1].split() if a.startswith('"')])
    groups = dict(re.findall(r"^attributes (#\d+) = \{ (.*) \}$", ir, re.M))
    definitions, imports, signatures, calls = [], [], {}, {}
    body = None
    for number, line in enumerate(lines, 1):
        if not line or line.startswith(";"):
            continue
        if body:
            if line == "}":
                body = None
                continue
            line = line.strip()
            call = _CALL.fullmatch(line)
            if call:
                result, name, args = call.groups()
                signature = _signature(result, args, "call")
                if calls.setdefault(name, signature) != signature:
                    raise ValueError(f"conflicting bitcode calls to {name}")
            elif not _INSTRUCTION.fullmatch(line):
                raise ValueError(f"IR line {number}: unsupported bitcode operation in {body}")
            continue

        fn = _FUNCTION.fullmatch(line)
        if fn:
            kind, result, name, args, group, brace = fn.groups()
            definition = kind == "define"
            if name in signatures or bool(brace) != definition or group not in groups:
                raise ValueError(f"IR line {number}: invalid bitcode function {name}")
            _check_attrs(groups[group].split(), baseline, definition, name)
            signatures[name] = _signature(result, args, kind)
            if definition:
                body = name
                definitions.append(name)
            else:
                imports.append(name)
            continue
        if (line.startswith("!llvm.dbg.cu = ") and "!llvm.dbg.cu = " in reference_ir
                and "emissionKind: NoDebug" in ir):
            continue
        if (line.startswith(("source_filename = ", "target datalayout = ", "target triple = ",
                             "attributes #", "!llvm.ident = ", "!llvm.module.flags = "))
                or re.match(r"!\d+ = ", line)):
            continue
        raise ValueError(f"IR line {number}: unsupported bitcode declaration or optimization")
    if body or not definitions:
        raise ValueError("bitcode has no complete function definitions")
    for name, signature in calls.items():
        if signatures.get(name) != signature:
            raise ValueError(f"incompatible bitcode call to {name}")
    if set(imports) - calls.keys():
        raise ValueError("unexpected unused bitcode import")
    return {"definitions": sorted(definitions), "imports": sorted(imports), "signatures": signatures}
