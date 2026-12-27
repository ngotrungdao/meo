"""Lower the repository's closed, data-only binding rules to C++ at build time.

No author input, imports, bytecode or dynamic dispatch to Python at runtime.
Unsupported rule syntax is a build error. I/O, subprocesses, target measurement
and file publication are implemented separately by the native executable.
"""
import ast
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SCRIPTS = ROOT / "scripts"
SOURCES = "types discovery contracts records resources events workers calls bindings author review".split()
SKIP = {"types": {"probe_types", "layouts"}, "author": {"changes"}, "review": {"signature"}}
HOST = {"probe_types": "types", "layouts": "layouts", "Sources": "locations",
        "bisect_right":"bisect_right","key": "identify", "macros": "macros", "missing": "missing"}
KINDS = dict(str="String", int="Number", bool="Boolean", dict="Object", list="Array", tuple="Tuple", Path="Path")
PRIMITIVES = "type list set dict str int len range any all next iter bool enumerate zip reversed sorted abs".split()


def quote(s):
    return json.dumps(s, ensure_ascii=False)


def stores(body):
    result = set()

    class Names(ast.NodeVisitor):
        def visit_Name(self, n):
            if isinstance(n.ctx, ast.Store):
                result.add(n.id)

        def visit_FunctionDef(self, n):
            pass

        def visit_comprehension(self, n):
            self.visit(n.iter)

    for node in body:
        Names().visit(node)
    return result


class Compiler:
    def __init__(self):
        self.functions, self.constants, self.methods = {}, {}, {}
        self.aliases = {}
        self.counter = 0
        self.scope = set()
        self.nested = set()
        for module in SOURCES:
            tree = ast.parse((SCRIPTS / ("native_" + module + ".py")).read_text(encoding="utf8"))
            if module == "calls":
                for child in ast.walk(tree):
                    if isinstance(child, ast.Name) and child.id == "signature":
                        child.id = "call_signature"
                    if isinstance(child, ast.FunctionDef) and child.name == "signature":
                        child.name = "call_signature"
            for node in tree.body:
                if isinstance(node, ast.ImportFrom):
                    for name in node.names:
                        if name.asname:
                            self.aliases[name.asname] = node.module[7:] + "_" + name.name
                if module in ("author", "review"):
                    if isinstance(node, ast.FunctionDef) and node.name in SKIP[module]:
                        if node.name in self.functions:
                            raise ValueError(node.name)
                        self.functions[node.name] = node
                    continue
                if isinstance(node, ast.ClassDef):
                    for fn in node.body:
                        if not isinstance(fn, ast.FunctionDef):
                            continue
                        if node.name == "Sources" and fn.name in ("__init__", "key", "macros", "missing"):
                            continue
                        if fn.name == "__init__":
                            fn.name = node.name
                            fn.args.args.pop(0)
                            fn.body.append(ast.Return(ast.Name("self", ast.Load())))
                        else:
                            if fn.name=="expand": fn.name="expand_locations"
                            if fn.name=="render": fn.name="render_calls"
                            self.methods[fn.name] = fn
                        self.functions[fn.name] = fn
                elif isinstance(node, ast.FunctionDef):
                    if node.name in SKIP.get(module, ()):
                        continue
                    if node.name == "adapter":
                        node.name = module + "_adapter"
                    if node.name in self.functions:
                        raise ValueError(node.name)
                    self.functions[node.name] = node
        self.constants = {"SCALAR", "IDENT", "INTEGERS", "PREFIX", "SCALARS", "ROLES", "REPLY_ABI", "TYPE", "KEYWORDS"}

    def temp(self):
        self.counter += 1
        return f"tmp{self.counter}"

    def value(self, node):
        if node is None:
            return "V()"
        try:
            return self.expression(node)
        except Exception as err:
            raise ValueError(f"line {getattr(node,'lineno','-')}: {ast.unparse(node)[:180]}") from err

    def sequence(self, nodes, kind="Array"):
        if any(isinstance(item, ast.Starred) for item in nodes):
            return "V::collection(V::" + kind + ")" + "".join(
                ".extend(" + self.value(n.value) + ")" if isinstance(n, ast.Starred)
                else ".add(" + self.value(n) + ")" for n in nodes)
        return "V::list({" + ",".join(self.value(n) for n in nodes) + "},V::" + kind + ")"

    def mapping(self, pairs):
        out = "obj()"
        for k, v in pairs:
            if k is None:
                out += ".update(" + self.value(v) + ")"
            else:
                out += ".update(obj({{" + self.value(k) + "," + self.value(v) + "}}))"
        return out

    def expression(self, n):
        e = self.value
        if isinstance(n, ast.Constant):
            if n.value is None:
                return "V()"
            if isinstance(n.value, bytes):
                return "V(" + quote(n.value.decode()) + ")"
            return f"V({quote(n.value)})"
        if isinstance(n, ast.Name):
            if n.id in self.scope:
                return "v_" + n.id
            if n.id in self.constants:
                return "facts->" + n.id
            if n.id in KINDS:
                return "V(int(V::" + KINDS[n.id] + "))"
            if n.id in ("signature", "anonymous"):
                return "V()"
            raise ValueError("unbound name " + n.id)
        if isinstance(n, ast.Attribute):
            return e(n.value) + ".at(" + quote(n.attr) + ")"
        if isinstance(n, ast.Subscript):
            if isinstance(n.slice, ast.Slice):
                s = n.slice
                return f"{e(n.value)}.slice({e(s.lower)},{e(s.upper)},{ast.literal_eval(s.step) if s.step else 1})"
            return f"{e(n.value)}.at({e(n.slice)})"
        if isinstance(n, ast.IfExp):
            return f"(bool({e(n.test)}) ? {e(n.body)} : {e(n.orelse)})"
        if isinstance(n, ast.BoolOp):
            value = e(n.values[-1])
            for child in reversed(n.values[:-1]):
                name = self.temp()
                test = "" if isinstance(n.op, ast.Or) else "!"
                value = f"([&]() -> V {{V {name}={e(child)}; if({test}{name}) return {name}; return {value};}}())"
            return value
        if isinstance(n, ast.UnaryOp):
            if isinstance(n.op, ast.Not):
                return f"V(!bool({e(n.operand)}))"
            if isinstance(n.op, ast.USub):
                return f"(V(0)-{e(n.operand)})"
        if isinstance(n, ast.BinOp):
            return self.binary(n.op, e(n.left), e(n.right))
        if isinstance(n, ast.Compare):
            terms = []
            a = e(n.left)
            for op, right in zip(n.ops, n.comparators):
                b = e(right)
                if isinstance(op, (ast.In, ast.NotIn)):
                    terms.append(("!" if isinstance(op, ast.NotIn) else "") + f"{b}.contains({a})")
                else:
                    sign = {ast.Eq: "==", ast.Is: "==", ast.IsNot: "!=", ast.NotEq: "!=", ast.Lt: "<",
                            ast.Gt: ">", ast.LtE: "<=", ast.GtE: ">="}[type(op)]
                    terms.append(f"({a}{sign}{b})")
                a = b
            return "V(" + "&&".join(terms) + ")"
        if isinstance(n, ast.JoinedStr):
            return '(V("")' + "".join("+" + e(t) for t in n.values) + ")"
        if isinstance(n, ast.FormattedValue):
            return "V(" + e(n.value) + (".repr()" if n.conversion == 114 else ".str()") + ")"
        if isinstance(n, (ast.List, ast.Tuple, ast.Set)):
            return self.sequence(n.elts, {ast.Tuple: "Tuple", ast.List: "Array", ast.Set: "Set"}[type(n)])
        if isinstance(n, ast.Dict):
            return self.mapping(zip(n.keys,n.values))
        if isinstance(n, (ast.ListComp, ast.SetComp, ast.GeneratorExp, ast.DictComp)):
            return self.comprehension(n)
        if isinstance(n, ast.Call):
            return self.call(n)
        raise ValueError(ast.dump(n)[:100])

    @staticmethod
    def binary(op, a, b):
        if isinstance(op, (ast.Pow, ast.LShift)):
            return f"shift({a},{b},{str(isinstance(op,ast.Pow)).lower()})"
        if isinstance(op, ast.FloorDiv):
            return f"V::integer({a}.num()/{b}.num())"
        if isinstance(op, ast.Div):
            return f"resolve_path({a},{b})"
        sign = {ast.Add:"+",ast.Sub:"-",ast.Mult:"*",ast.BitOr:"|",ast.BitAnd:"&"}[type(op)]
        return f"({a}{sign}{b})"

    def comprehension(self, n, test=None):
        name = self.temp()
        kind = "Object" if isinstance(n,ast.DictComp) else "Set" if isinstance(n,ast.SetComp) else "Array"
        out = ["([&]() -> V {", f"V {name}=V::collection(V::{kind});"]
        original = self.scope.copy()
        for gen in n.generators:
            key, values = self.temp(), self.value(gen.iter)
            out.append(f"for (V {key}: {values}.items()) {{")
            names = sorted(stores([gen.target]))
            self.scope.update(names)
            out.extend(f"V v_{item};" for item in names)
            out.append(self.assign(gen.target, key))
            for condition in gen.ifs:
                out.append(f"if (!bool({self.value(condition)})) continue;")
        if isinstance(n, ast.DictComp):
            out.append(f"{name}.put({self.value(n.key)},{self.value(n.value)});")
        elif test:
            out.append(f"if ({'!' if test=='all' else ''}bool({self.value(n.elt)})) return V({str(test=='any').lower()});")
        else:
            out.append(f"{name}.add({self.value(n.elt)});")
        self.scope = original
        out.extend("}" for _ in n.generators)
        return "".join(out) + "return " + (f"V({str(test=='all').lower()})" if test else name) + ";}())"

    def call(self,n):
        e = self.value
        args = list(n.args)
        kw = {k.arg:k.value for k in n.keywords}
        key = ast.unparse(n.func)
        if key == "dict" or key.endswith(".update") and n.keywords:
            result = "obj()" if not args else "obj().update("+e(args[0])+")"
            result += ".update("+self.mapping((ast.Constant(k.arg) if k.arg else None,k.value) for k in n.keywords)+")"
            return result if key=="dict" else f"{e(n.func.value)}.update({result})"
        if key.endswith(".read_text"):
            return f"template_text({e(n.func.value.args[0])})"
        if key in ("json.loads",):
            return f"parse({e(args[0])}.text)"
        if key == "isinstance":
            return f"V(int({e(args[0])}.kind)=={e(args[1])}.index())"
        if key in ("all","any") and isinstance(args[0],ast.GeneratorExp):
            return self.comprehension(args[0],key)
        if key in ("map","filter"):
            arg = e(args[1])
            f = "r_" + args[0].id if key=="map" else ""
            return "([&](){ V result=arr(); for(V i:"+arg+".items()) " + (
                f"result.add({f}(i));" if f else "if (i) result.add(i);") + " return result;}())"
        if key.endswith(".clang"):
            return f"clang({e(n.func.value)},{self.sequence(args)},{e(kw.get('source'))})"
        if key == "re.sub":
            return f"substitute({e(args[2])},v_replacements)"
        if key == "re.split":
            return f"fragments({e(args[1])})"
        if key.startswith("re."):
            return 'pattern(' + quote(n.func.attr) + ',{' + ",".join(e(a) for a in args) + '})'
        if key == "layouts":
            return f"layouts({e(args[0])},{e(args[1])},v_sources)"
        if key in ("fingerprint", "ValueError"):
            return f"V(hash(json({e(args[0])},false)))" if key=="fingerprint" else e(args[0])
        if key in PRIMITIVES:
            return 'builtin('+quote(key)+',{' + ",".join(e(a) for a in args) + "})"
        if isinstance(n.func,ast.Attribute):
            key = n.func.attr
            if key=="expand": key="expand_locations"
            if key=="render": key="render_calls"
            if key not in self.methods and key not in HOST:
                if kw:
                    raise ValueError(key)
                return f"{e(n.func.value)}.method({quote(key)},{{"+",".join(e(a) for a in args)+"})"
            args.insert(0,n.func.value)
        key = self.aliases.get(key,key)
        if key in self.nested:
            return "local_"+key+"("+",".join(e(a) for a in args)+")"
        if key in HOST:
            return HOST[key]+"("+",".join(e(a) for a in args)+")"
        fn = self.functions[key].args
        names = [x.arg for x in fn.args + fn.kwonlyargs]
        defaults = [None]*(len(fn.args)-len(fn.defaults)) + fn.defaults + fn.kw_defaults
        for i in range(len(args),len(names)):
            if names[i] not in kw and defaults[i] is None:
                raise ValueError(f"missing {names[i]} for {key}")
            args.append(kw.pop(names[i],defaults[i]))
        if kw: raise ValueError(str(kw))
        return "r_"+key+"("+",".join(e(a) for a in args)+")"

    def assign(self, target, value):
        e = self.value
        if isinstance(target,ast.Name):
            return f"v_{target.id}={value};"
        if isinstance(target,ast.Subscript):
            return f"{e(target.value)}.put({e(target.slice)},{value});"
        if isinstance(target,ast.Attribute):
            return f"{e(target.value)}.put({quote(target.attr)},{value});"
        if isinstance(target,(ast.List,ast.Tuple)):
            key=self.temp()
            lines=[f"V {key}={value};"]
            for i,t in enumerate(target.elts):
                if isinstance(t,ast.Starred):
                    lines.append(self.assign(t.value,f"{key}.slice({i},V(),1)"))
                else:
                    lines.append(self.assign(t,f"{key}.at({i})"))
            return "".join(lines)
        raise ValueError(ast.dump(target))

    def body(self,body):
        e = self.value
        lines=[]
        for n in body:
            if isinstance(n,ast.Expr):
                if isinstance(n.value,ast.Constant): continue
                if isinstance(n.value,ast.Yield):
                    lines.append("yielded.add("+e(n.value.value)+");")
                else:
                    lines.append(e(n.value)+";")
            elif isinstance(n,ast.Assign):
                lines.append(self.assign(n.targets[0],e(n.value)))
                for t in n.targets[1:]:
                    lines.append(self.assign(t,e(n.targets[0])))
            elif isinstance(n,ast.AugAssign):
                lines.append(self.assign(n.target,self.binary(n.op,e(n.target),e(n.value))))
            elif isinstance(n,ast.If):
                lines.append(f"if (bool({e(n.test)})) {{\n{self.body(n.body)}\n}}")
                if n.orelse: lines.append("else {\n"+self.body(n.orelse)+"\n}")
            elif isinstance(n,ast.For):
                assert not n.orelse
                key = self.temp()
                lines.append(f"for (V {key}: {e(n.iter)}.items()) {{\n{self.assign(n.target,key)}\n{self.body(n.body)}\n}}")
            elif isinstance(n,ast.While):
                lines.append(f"while (bool({e(n.test)})) {{\n{self.body(n.body)}\n}}")
            elif isinstance(n,ast.Try):
                handler, = n.handlers
                var = handler.name
                self.scope.add(var)
                lines.append("try {\n"+self.body(n.body)+"\n} catch (const Error &caught) {\nV v_"+var+
                             "(caught.what());\n"+self.body(handler.body)+"\n}")
            elif isinstance(n,ast.Raise): lines.append("fail("+e(n.exc)+".str());")
            elif isinstance(n,ast.Return): lines.append("return "+e(n.value)+";")
            elif isinstance(n,ast.Continue): lines.append("continue;")
            elif isinstance(n,ast.Break): lines.append("break;")
            elif isinstance(n,ast.Delete): lines.append(e(n.targets[0])+"=V();")
            elif isinstance(n,ast.FunctionDef):
                if n.name=="anonymous": continue
                self.nested.add(n.name)
                lines.append(self.function(n,True)+";")
            else: raise ValueError(ast.unparse(n))
        return "\n".join(lines)

    def function(self,fn,nested=False,declare=False):
        args=[a.arg for a in fn.args.args+fn.args.kwonlyargs]
        signature="(" + ",".join("V v_"+x for x in args) + ")"
        if declare: return "V r_"+fn.name+signature+";"
        start="auto local_"+fn.name+"=[&]"+signature+" -> V" if nested else "V r_"+fn.name+signature
        original = self.scope,self.nested
        locals_=stores(fn.body)-set(args)
        init = fn.name in ("CallPlan","Projection")
        self.scope = self.scope|locals_|set(args)|({"self"} if init else set())
        self.nested = set()
        prefix = "".join("V v_"+n+";" for n in sorted(locals_))
        if init: prefix += "V v_self=obj();"
        if fn.name=="enum_members": prefix += "V yielded=arr();"
        result=start+" {\n"+prefix+"\n"+self.body(fn.body)+"\nreturn "+(
            "yielded" if fn.name=="enum_members" else "V()")+";\n}"
        self.scope,self.nested=original
        return result

    def emit(self):
        import sys
        sys.path.insert(0, str(SCRIPTS))
        import native_types, native_contracts, native_events, native_calls, native_workers
        yield "struct Facts {"
        for key in sorted(self.constants):
            val = next(getattr(m,key) for m in (native_types,native_contracts,native_events,native_calls,native_workers)
                       if hasattr(m,key))
            if hasattr(val, "pattern"): val = val.pattern
            if isinstance(val,set): val = sorted(val)
            yield f"V {key} = parse({quote(json.dumps(val,sort_keys=True))});"
        yield "};"
        yield "static std::unique_ptr<const Facts> facts;"
        yield "V template_text(const V &name){"
        for path in sorted(SCRIPTS.glob("native*.in")):
            yield "if (name.text=="+quote(path.name)+") return "+quote(path.read_text(encoding="utf8"))+";"
        yield 'fail("unknown binding template");}'
        for definition in self.functions.values():
            yield self.function(definition,declare=True)
        for definition in self.functions.values():
            try:
                yield self.function(definition)
            except Exception as exc:
                raise ValueError(definition.name) from exc


if __name__ == "__main__":
    import sys
    Path(sys.argv[1]).write_text("\n".join(Compiler().emit()),encoding="utf8")
