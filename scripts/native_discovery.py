"""Discover the configured public C surface, independently of binding approval."""
from bisect import bisect_right
import json
from pathlib import Path
import re

from native_types import IDENT, alias_tags, children, describe, layouts, probe_types, type_nodes


def where(point):
    return f'{point["file"]}:{point["line"]}:{point["column"]}'


class Sources:
    """Resolve compressed AST locations in dump order, before filtering nodes."""
    def __init__(self, tool, entry, roots):
        self.tool = tool
        self.paths = {}
        self.lines = {}
        self.files = {}
        self.current = None
        for file, key in tool.dependencies.items():
            system = key.startswith("@install/") or not file.is_relative_to(tool.root)
            public = not system and (file == entry or any(file.is_relative_to(root) for root in roots))
            self.files[key] = "public" if public else ("system" if system else "private")
            if public:
                data = file.read_bytes()
                self.lines[key] = (data, [0] + [m.end() for m in re.finditer(b"\n", data)])

    def key(self, name):
        if name not in self.paths:
            path = (self.tool.root / name).resolve()
            self.paths[name] = self.tool.dependencies.get(path, "<frontend>")
        return self.paths[name]

    def expand(self, obj):
        if isinstance(obj, list):
            for item in obj:
                self.expand(item)
        elif isinstance(obj, dict):
            if "offset" in obj and "col" in obj:
                if "file" in obj:
                    self.current = self.key(obj["file"])
                obj["source"] = self.current
            else:
                for value in obj.values():
                    self.expand(value)

    def point(self, loc, end=False):
        file = loc.get("source")
        offset = loc.get("offset", 0) + (loc.get("tokLen", 0) if end else 0)
        line, column = loc.get("line"), loc.get("col")
        if file in self.lines:
            starts = self.lines[file][1]
            line = bisect_right(starts, offset)
            column = offset - starts[line - 1] + 1
        return dict(file=file, line=line, column=column, offset=offset)

    def origin(self, node):
        loc = node.get("loc", {})
        return self.point(loc.get("expansionLoc", loc))

    def site(self, node):
        loc = node["loc"]
        bounds = node["range"]
        begin, end = bounds["begin"], bounds["end"]
        site = dict(location=self.origin(node),
                    begin=self.point(begin.get("expansionLoc", begin)),
                    end=self.point(end.get("expansionLoc", end), True))
        for key, pos in (("name", loc), ("begin", begin), ("end", end)):
            if "spellingLoc" in pos:
                site.setdefault("spelling", {})[key] = self.point(pos["spellingLoc"], key == "end")
        for comment in children(node, "FullComment"):
            span = comment["range"]
            start, stop = self.point(span["begin"]), self.point(span["end"], True)
            if start["file"] in self.lines and start["file"] == stop["file"]:
                data = self.lines[start["file"]][0]
                site["documentation"] = data[start["offset"]:stop["offset"]].decode("utf8", "replace")
        return site

    def macros(self, flags, requested):
        # -dD reports only definitions that survived the actual preprocessor.
        text = self.tool.clang(*flags, "-E", "-dD", "-", source="")
        macros, hidden = {}, {}
        file, line = None, 1
        for row in text.splitlines():
            marker = re.match(r'^# (\d+) ("(?:[^"\\]|\\.)*")', row)
            if marker:
                name = json.loads(marker[2])
                file = self.key(name) if not name.startswith("<") else None
                line = int(marker[1])
                continue
            match = re.match(r"^#(define|undef) (\w+)(.*)", row)
            if match:
                action, name, body = match.groups()
                macros.pop(name, None)
                hidden.pop(name, None)
                if action == "define" and name in requested and file not in self.lines:
                    hidden[name] = (f"{self.files[file]} macro in {file}:{line}" if file in self.files
                                    else "predefined or command-line macro")
                if action == "define" and file in self.lines:
                    source, starts = self.lines[file]
                    if 0 < line <= len(starts):
                        start = starts[line - 1]
                        offset = source.find(name.encode(), start, start + len(row.encode()) + 64)
                        if offset < start:
                            offset = start
                        loc = self.point(dict(source=file, offset=offset))
                        function = body.startswith("(")
                        macros[name] = dict(location=loc, definition=body.strip(),
                                            classification="adapter" if function else "macro",
                                            reason="function-like macro requires an adapter" if function
                                            else "request --constants for an integer measurement")
            line += 1
        return macros, hidden

    def missing(self, names, macros):
        """Explain inactive spellings without treating source text as an API."""
        excluded = {}
        if not names:
            return excluded
        for file, (data, _) in self.lines.items():
            stack = []
            for number, row in enumerate(data.decode("utf8", "replace").splitlines(), 1):
                directive = re.match(r"\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)", row)
                if directive:
                    op, expr = directive.groups()
                    if op == "endif" and stack:
                        stack.pop()
                    elif op in ("elif", "else") and stack:
                        stack[-1] += " / " + row.strip()
                    else:
                        stack.append("#" + op + expr)
                    continue
                for name in set(IDENT.findall(row)) & names:
                    reason = "no active top-level declaration"
                    if stack:
                        reason += " under " + " / ".join(stack)
                        guard = re.fullmatch(r"#ifndef\s+(\w+)\s*", stack[0])
                        if guard and guard[1] in macros:
                            owner = macros[guard[1]]["location"]
                            if owner["file"] != file:
                                reason += f", guard {guard[1]} defined at {where(owner)}"
                    excluded.setdefault(name, []).append(f"{file}:{number}: {reason}")
        return excluded


def attributes(node):
    return [item["kind"] for item in node.get("inner", ()) if item["kind"].endswith("Attr")]


def restriction(node, function):
    if node.get("variadic"):
        return "variadic calls require a fixed-arity adapter"
    if node.get("inline") or node.get("storageClass") == "static" or children(node, "CompoundStmt"):
        return "inline, static or defined function requires an adapter"
    if "UnavailableAttr" in attributes(node):
        return "unavailable on this target"
    if not function or not function["prototype"]:
        return "missing C prototype"
    if function["convention"] != "cdecl":
        return "unsupported calling convention " + function["convention"]
    attrs = attributes(node)
    for param in children(node, "ParmVarDecl"):
        attrs.extend(attributes(param))
    if attrs:
        return "unreviewed declaration attributes: " + ", ".join(attrs)
    for index, info in enumerate([function["result"], *function["parameters"]]):
        part = "result" if not index else f"parameter {index}"
        if "function" in info:
            return part + " requires callback lifetime review"
        if info["pointer_depth"]:
            return part + " requires pointer ownership and lifetime review"
        if "tag" in info:
            return part + " requires " + info["tag"] + " ABI review"
    return ""


def collect(sources, ast, requests):
    groups, hidden = {}, {}
    for node in ast["inner"]:
        sources.expand(node)
        file = sources.origin(node)["file"]
        if node.get("isImplicit") or file not in sources.lines:
            if node.get("name") in requests and file:
                hidden[node["name"]] = f"{sources.files.get(file, 'non-public')} dependency {file}"
            continue
        name = node.get("name") or where(sources.origin(node))
        # C has separate tag and ordinary identifier namespaces.
        tag = node.get("tagUsed", "enum" if node["kind"] == "EnumDecl" else "")
        key = f"{tag} {name}" if tag else name
        groups.setdefault(key, []).append(node)
    return groups, hidden


def enum_members(node, sources):
    value = -1
    for item in children(node, "EnumConstantDecl"):
        value += 1
        expr = item
        while expr.get("inner"):
            expr = expr["inner"][0]
            if expr["kind"] == "ConstantExpr":
                value = int(expr["value"])
                break
        yield dict(name=item["name"], value=value, location=sources.origin(item))


def discover(tool, path, settings, roots, requested, measured, signature):
    if len(set(requested)) != len(requested) or any(
            not re.fullmatch(r"(?:(?:enum|struct|union) )?[A-Za-z_]\w*", name) for name in requested):
        raise ValueError("expected distinct C symbol names")
    flags = ["-std=c99", "-x", "c", *settings, "-include", path,
             "-Werror=unknown-attributes", "-Werror=ignored-attributes"]
    sources = Sources(tool, path, roots)
    macros, other_macros = sources.macros(flags, requested)
    ast = json.loads(tool.clang(*flags, "-fsyntax-only", "-fparse-all-comments",
                                "-Xclang", "-ast-dump=json", "-", source=""))
    groups, hidden = collect(sources, ast, requested)
    hidden.update(other_macros)
    del ast
    aliases = alias_tags([node for group in groups.values() for node in group])
    functions, records, enums = [], {}, {}
    for key, group in groups.items():
        for node in group:
            kind = node["kind"]
            spelling = key if node.get("name") else aliases.get(node["id"])
            if kind == "FunctionDecl":
                if not any("UnavailableAttr" in attributes(item) for item in group):
                    functions.append(key)
                break
            if kind == "RecordDecl" and node.get("completeDefinition"):
                records[key] = (spelling, children(node, "FieldDecl"))
            if kind == "EnumDecl" and children(node, "EnumConstantDecl"):
                enums[key] = spelling

    def anonymous(file, line, column):
        return f"{sources.key(file)}:{line}:{column}"

    layout = layouts(tool, flags, anonymous) if records else {}
    facts = probe_types(tool, flags, functions, records, enums)
    api, declarations, skipped = {}, {}, []
    for name, group in groups.items():
        node = next((n for n in group if n.get("completeDefinition") or
                     children(n, "EnumConstantDecl")), group[-1])
        sites = [sources.site(item) for item in group]
        origin = where(sites[0]["location"])
        kind = node["kind"]
        entry = api[name] = dict(kind=kind, sites=sites, classification="type")
        if "type" in node:
            entry["spelling"] = node["type"]["qualType"]
        attrs = sorted({attr for item in group for attr in attributes(item)})
        if attrs:
            entry["attributes"] = attrs
        if kind == "FunctionDecl":
            param_attrs = {a for n in group for p in children(n, "ParmVarDecl") for a in attributes(p)}
            if param_attrs:
                entry["parameter_attributes"] = sorted(param_attrs)
            if any(n.get("inline") or n.get("storageClass") == "static" or
                   children(n, "CompoundStmt") for n in group):
                entry["requires_wrapper"] = True
            function = facts.get(("function", name), {}).get("function")
            if function:
                entry.update(function)
                for p, param in zip(entry["parameters"], children(node, "ParmVarDecl")):
                    p["name"] = param.get("name")
                    p["site"] = sources.site(param)
                    p["abi_spelling"] = param["type"]["qualType"]
            reasons = [restriction(item, function) for item in group]
            reason = next(filter(None, reasons), "")
            sig = signature(node)
            if not IDENT.fullmatch(name) or name.startswith("_"):
                reason = "unsupported external identifier"
            elif name in macros:
                reason = "active macro shadows the declaration"
            elif not reason and not sig:
                reason = "unsupported scalar spelling or ABI: " + entry["spelling"]
            if reason:
                entry.update(classification="review", reason=reason)
            else:
                entry["classification"] = "scalar-candidate"
                if not requested or name in requested:
                    result, args = sig
                    declarations[name] = f'// {origin}\nextern "C" {result} {name}({args});'
        elif kind == "TypedefDecl" and type_nodes(node):
            entry["type"] = describe(type_nodes(node)[0])
        elif kind == "RecordDecl" and name in records:
            spelling, fields = records[name]
            entry["tag"] = spelling
            actual = layout.get(name if node.get("name") else where(sources.origin(node)))
            if actual and len(actual["offsets_bits"]) == len(fields):
                entry["layout"] = actual
            else:
                entry.update(classification="review", reason="missing or ambiguous record layout")
            entry["fields"] = []
            for i, field in enumerate(fields):
                label = field.get("name")
                info = dict(name=label, spelling=field["type"]["qualType"], site=sources.site(field))
                if attributes(field):
                    info["attributes"] = sorted(attributes(field))
                if "layout" in entry:
                    info["offset_bits"] = actual["offsets_bits"][i]
                if field.get("isBitfield"):
                    info["width_bits"] = int(children(field, "ConstantExpr")[0]["value"])
                    if ("storage", name, label) in facts:
                        info["storage_bits"] = facts["storage", name, label]
                        info["representation"] = field["type"].get("desugaredQualType", info["spelling"])
                if ("field", name, label) in facts:
                    info["type"] = facts["field", name, label]
                entry["fields"].append(info)
        elif kind == "EnumDecl" and name in enums:
            entry["members"] = list(enum_members(node, sources))
            entry["tag"] = enums[name]
            if enums[name]:
                entry.update({k: facts[k, name] for k in ("representation", "bytes", "alignment")})
            else:
                entry["reason"] = "anonymous enum without a type name, review enumerators individually"
            for member in entry["members"]:
                api[member["name"]] = dict(kind="EnumConstantDecl", classification="enumerator",
                                          enum=name, **member)
        elif kind in ("RecordDecl", "EnumDecl"):
            entry.update(classification="opaque", reason="forward declaration only")
        else:
            entry.update(classification="unsupported", reason=f"{kind} has no direct function binding")
        if entry["classification"] != "scalar-candidate":
            skipped.append(f"{origin} {kind} {name}: " + entry.get("reason", "type metadata only"))
    # Link measured facts only after collecting all declarations, including
    # records and enums that follow functions and typedef chains.
    for entry in api.values():
        for value in [entry.get("result"), entry.get("type"), *entry.get("parameters", []),
                      *(f.get("type") for f in entry.get("fields", []))]:
            if value and value.get("tag_kind") == "EnumType":
                enum = api.get(value["tag"], {})
                if "representation" in enum:
                    value["enum_abi"] = {k: enum[k] for k in ("representation", "bytes", "alignment")}
    for name, macro in macros.items():
        if name not in measured:
            skipped.append(f'{where(macro["location"])} macro {name}: {macro["reason"]}')
    for name, value in measured.items():
        item = (macros if value["kind"] == "macro" else api).get(name)
        if not item:
            raise ValueError(f"{name}: constant outside public headers")
        item.update(classification="constant", measurement=value)
        item.pop("reason", None)
    missing = sources.missing(set(requested) - api.keys() - macros.keys() - hidden.keys(), macros)
    outcomes = {}
    for name in requested:
        item = api.get(name) or macros.get(name)
        if item:
            location = item.get("location") or item["sites"][0]["location"]
            outcome = dict(classification=item["classification"], location=location)
            if "reason" in item:
                outcome["reason"] = item["reason"]
        else:
            reason = hidden.get(name) or "; ".join(missing.get(name, []))
            outcome = dict(classification="excluded", reason=reason or
                           "no matching declaration or active macro in the configured public include tree")
        outcomes[name] = outcome
    include_dirs = [value.relative_to(tool.root).as_posix() for value in settings if isinstance(value, Path)]
    defines = [arg[2:] for arg in settings if isinstance(arg, str) and arg.startswith("-D")]
    return dict(declarations=declarations, unsupported=skipped,
                discovery=dict(entry=path.relative_to(tool.root).as_posix(), standard="c99",
                               public_roots=[p.relative_to(tool.root).as_posix() for p in roots],
                               include_dirs=include_dirs, defines=defines, dependencies=sources.files,
                               api=api, macros=macros, requested=outcomes))
