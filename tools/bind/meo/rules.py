"""Development-only audit of the closed rule compiler. No input plugins."""
import argparse
import ast
import hashlib
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import compile_rules as rules


# One implementation may replace several old interpreter helpers. This
# map identifies an exercised path, not a claim of complete policy parity.
COVERAGE = {
    "calls.callInteger": "bindings.integer calls.constant",
    "calls.callName": "calls.name",
    "calls.callSignature": "calls.signature",
    "calls.reviewedCalls": "bindings.reviewed_calls calls.CallPlan.__init__",
    "calls.callFunction": "calls.CallPlan.function",
    "calls.emitCall": "calls.CallPlan.emit",
    "calls.callWrapper": "calls.CallPlan.wrapper",
    "calls.constructCall": "calls.CallPlan.construct",
    "calls.renderCalls": "calls.CallPlan.render",
    "calls.projectParameters": "calls.Projection.__init__",
    "calls.callGuard": "calls.Projection.guard",
    "calls.callReceiver": "calls.Projection.receiver",
    "calls.callParameter": "calls.Projection.parameter",
    "calls.projectCall": "calls.Projection.call",
    "calls.fixedOperand": "calls.Projection.fixed",
    "calls.projectOperand": "calls.Projection.operand",
    "profiles.fixedProfile": "contracts.fixed_variadic contracts.macro_prototype",
    "render.renderBindings": "bindings.render",
    "resources.ownerPlan": "resources.owner_class",
    "resources.bytePlan": "resources.byte_adapter",
    "main.identifier": "resources.identifier",
    "sites.collectAttrs": "discovery.attributes",
    "record_policy.cInteger": "contracts.c_int",
    "record_policy.measuredMember": "bindings.member",
    "record_policy.layoutRow": "bindings.record_checks",
    "record_policy.taggedResult": "bindings.tagged_result",
    "record_policy.planAccessors": "records.add_accessors",
    "record_policy.checkedPath": "records.checked_path",
    "record_policy.declareRecord": "records.declare",
    "record_policy.measuredRecord": "records.record",
    "record_policy.recordName": "records.record_name",
    "protocols.eventCallback": "events.callback",
    "protocols.eventLayout": "events.layout",
    "protocols.plainType": "events.plain",
    "protocols.fixedPrototype": "events.prototype",
    "protocols.recordPointer": "events.record_pointer",
    "protocols.eventPlan": "events.review events.adapter",
    "protocols.workerPlan": "workers.adapter",
    "template.eventFragment": "events.fragments",
    "queue.queueTemplate": "events.queue_template",
    "replies.exactReplySlot": "bindings.exact_reply_slot",
    "replies.orderedSlot": "bindings.ordered_slot",
    "replies.replyAbi": "bindings.ordered_binding",
    "replies.replyPreview": "bindings.reply_binding",
    "replies.orderedReply": "contracts.ordered_reply",
    "replies.snapshotTypes": "contracts.snapshot_types",
    "changes.changes": "author.changes",
    "constants.finalDeclaration": "contracts.final_declarations",
    "contracts.obligation": "contracts.require",
    "contracts.exactSlot": "contracts.fields",
    "contracts.slotConst": "contracts.const_pointee",
    "contracts.parentSlot": "contracts.parent_index",
    "contracts.reviewedPredicate": "contracts.predicate contracts.choice",
    "contracts.slotPromise": "contracts.slot",
    "contracts.bufferPromise": "contracts.validate_buffer",
    "contracts.verifyRelease": "contracts.check_releases",
    "contracts.lowerReason": "bindings.lower_type bindings.pointee",
    "review.reviewedDirect": "bindings.lower bindings.preview contracts.check_call contracts.reviewed_function",
    "review.draftChoices": "contracts.draft_decisions",
    "review.draftSlot": "contracts.scalar",
    "review.expandDirect": "contracts.expand bindings.plan",
    "review.selectedNames": "contracts.selection",
    "review.resolveChoice": "contracts.resolve contracts.explanation",
    "discovery.expandedFile": "discovery.Sources.expand",
    "discovery.inspectHeader": "discovery.Sources.__init__ discovery.Sources.key discovery.collect discovery.discover",
    "discovery.sourcePoint": "discovery.Sources.point discovery.Sources.origin discovery.where",
    "discovery.sourceSite": "discovery.Sources.site",
    "discovery.measuredFunction": "discovery.restriction review.signature",
    "records.aliasTags": "types.alias_tags",
    "records.enumMetadata": "discovery.enum_members",
    "records.recordLayouts": "types.layouts",
    "types.clangType": "types.describe",
    "types.clangChildren": "types.children types.type_nodes",
    "types.probeTypes": "types.probe_types",
    "macros.measuredMacros": "discovery.Sources.macros",
    "missing.missingSymbol": "discovery.Sources.missing",
    "main.support": "resources.support_header",
}


def coverage(entries):
    for implementation, labels in COVERAGE.items():
        module, function = implementation.split(".")
        path = HERE / "src" / "bindtool" / (module + ".meo")
        if not any(line.split("(", 1)[0].endswith(" " + function) and not line.startswith(" ")
                   for line in path.read_text(encoding="utf8").splitlines()):
            raise ValueError("missing implementation " + implementation)
        test = "bind_commands"
        if implementation == "main.support":
            test = "bind_candidate"
        elif module in {"calls","profiles","render","resources","sites","record_policy",
                        "protocols","template","queue","replies","main"}:
            test = "bind_rules"
        if not (HERE.parents[2] / "tests/interop/author" / (test + ".py")).is_file():
            raise ValueError("missing regression " + test)
        for label in labels.split():
            if "implementation" in entries[label]:
                raise ValueError("duplicate rule mapping " + label)
            entries[label].update(implementation=implementation, regression=test)
    missing = sorted(k for k, row in entries.items() if "implementation" not in row)
    if missing:
        raise ValueError(f"missing Meo implementation or test for {missing}")
    return missing


def inventory():
    compiler = rules.Compiler()
    entries = {}
    for module in rules.SOURCES:
        file = rules.SCRIPTS / ("native_" + module + ".py")
        source = file.read_text(encoding="utf8")
        for node in ast.parse(source).body:
            members = node.body if isinstance(node, ast.ClassDef) else [node]
            for fn in members:
                if not isinstance(fn, ast.FunctionDef):
                    continue
                name = fn.name
                owner = node.name if isinstance(node, ast.ClassDef) else ""
                if module in ("author", "review") and name not in rules.SKIP[module]:
                    continue
                label = ".".join(filter(None, (module, owner, name)))
                if owner and name == "__init__":
                    name = owner
                elif owner:
                    name = {"expand":"expand_locations", "render":"render_calls"}.get(name, name)
                elif name == "adapter":
                    name = module+"_adapter"
                elif module == "calls" and name == "signature":
                    name = "call_signature"
                if name in compiler.functions and compiler.functions[name].lineno == fn.lineno:
                    lowered = "r_"+name
                elif name in rules.HOST:
                    lowered = rules.HOST[name]
                else:
                    raise ValueError("unclassified " + label)
                calls = {ast.unparse(x.func) for x in ast.walk(fn) if isinstance(x, ast.Call)}
                entries[label] = dict(target=lowered, line=fn.lineno,
                    body=hashlib.sha256(ast.get_source_segment(source, fn).encode()).hexdigest(),
                    primitives=sorted(calls.intersection(rules.PRIMITIVES)),
                    patterns=sorted(k for k in calls if k.startswith("re.")),
                    nested=sorted(x.name for x in ast.walk(fn) if isinstance(x, ast.FunctionDef) and x is not fn))
    actual = [e["target"][2:] for e in entries.values() if e["target"].startswith("r_")]
    if sorted(actual) != sorted(compiler.functions):
        raise ValueError("rule coverage mismatch")
    return dict(unmapped=coverage(entries), functions=entries, host=rules.HOST, aliases=compiler.aliases,
                primitives=rules.PRIMITIVES, constants=sorted(compiler.constants),
                special={k: sorted(v) for k,v in rules.SKIP.items()})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    output = HERE/"rules.json"
    data = (json.dumps(inventory(), sort_keys=True, indent=2)+"\n").encode()
    if parser.parse_args().check:
        if output.read_bytes() != data:
            raise SystemExit("binding rule inventory changed, review the diff")
    else:
        output.write_bytes(data)
    report = json.loads(data)
    print(len(report["functions"]), "reference rule entries,", len(report["unmapped"]), "unmapped")
