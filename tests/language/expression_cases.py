"""Shared project and compiler-API cases for expression compatibility."""


def expression_cases():
    """Yield a stable name, complete source, and the first expected diagnostic."""
    definitions = ("class Box { int64 v_n; } void take(int64 v_n) {} "
                   "T identity<T : value>(T v_x) { return v_x; } ")
    destinations = {
        "local": "int64 v_n = @;",
        "field": "Box s_b = new Box(); s_b.v_n = @;",
        "argument": "take(@);",
        "generic": "int64 v_n = identity<int64>(@);",
        "list": "List<int64> s_l = new List<int64>(); s_l.add(@);",
        "task": "Task<int64> s_t = async { return @; };",
        "isolate": "Isolate<int64> s_i = isolate { return @; };",
        "sender": ("Channel<int64> s_q = new Channel<int64>(1, 16); "
                   "Sender<int64> v_s = s_q.sender(); v_s.send(@);"),
    }
    for slot, statement in destinations.items():
        for kind, expr in (("literal", "false"), ("comparison", "1 == 1"), ("unary", "!false")):
            yield (slot + "-" + kind, definitions + "void main() { " +
                   statement.replace("@", expr) + " }", "expected int64, got bool")
    for name, statement, error in (
        ("bool-add", "int64 v_n = true + false;", "arithmetic requires numeric"),
        ("concat", 'string v_s = "x" + 1;', "expected string, got int64"),
        ("numeric-text", "string v_s = 1 + 2;", "expected string, got int64"),
        ("literal-method", "true.fake();", "bool has no method 'fake'"),
        ("numeric-method", "(1 + 2).fake();", "int64 has no method 'fake'"),
        ("task-value", "int64 v_n = async { return 1; };", "closure literal requires a callable type"),
        ("closure-value", "int64 v_n = () { return 1; };", "closure literal requires a callable type"),
        ("task-argument", "take(async { return 1; });", "async requires a strong or embedded"),
        ("closure-argument", "take(() { return 1; });", "closure literal requires an expected callable"),
        ("negate", "bool v_b = -1;", "expected bool, got int64"),
        ("logic", "string v_s = !false;", "expected string, got bool"),
        ("arithmetic", "int64 v_n = 1 + true;", "expected int64, got bool"),
        ("equality", "bool v_b = 1 == true;", "got bool"),
        ("negate-bool", "int64 v_n = -true;", "arithmetic requires numeric"),
        ("mixed", "float32 v_x = 1.0; float64 v_y = 2.0; float64 v_n = v_y + v_x;", "got float32"),
        ("weak", "Box s_b = new Box(); Box w_b = s_b; int64 v_n = w_b;", "got weak reference"),
        ("test", "Box s_b = new Box(); int64 v_n = s_b is Box;", "got bool"),
        ("read", "List<int64> s_l = new List<int64>(); bool v_b = s_l[0];", "got int64"),
        ("fallback", "int64? v_x = null; bool v_b = v_x ?? 0;", "got int64"),
        ("fallback-input", "int64? v_x = null; take(v_x ?? false);", "got bool"),
        ("await", "Task<int64> s_t = async { return 1; }; bool v_b = await s_t;", "got int64"),
        ("capacity", "Channel<int64> s_q = new Channel<int64>(false, 16);", "got bool"),
        ("bytes", "Channel<int64> s_q = new Channel<int64>(1, !false);", "got bool"),
        ("method", "float32 v_x = 1.0; v_x.fake();", "float32 has no method 'fake'"),
        ("bool-method", "bool v_x = true; v_x.fake();", "bool has no method 'fake'"),
        ("statement", "int64 v_x = 1; v_x + 2;", "expected an assignment or function call"),
        ("literal-statement", "1;", "expected an assignment or function call"),
    ):
        yield name, definitions + "void main() { " + statement + " }", error
    for prefix in ("v_", "w_"):
        yield ("closure-" + prefix[0], "alias F = int64 Function(); void main() { F " +
               prefix + "fn = () { return 1; }; }", "must be declared with s_ ownership")
    yield ("strong-callable", "alias F = int64 Function(); int64 one() { return 1; } "
           "void main() { F s_fn = one; }", "requires a closure literal")
    yield ("exception-local", "exception Oops {} void main() { Oops v_e = Oops(); }",
           "exception values can only be bound in a catch clause")
    yield "return", "int64 bad() { return !false; } void main() {}", "expected int64, got bool"
    yield from ownership_cases()
    yield from factoring_cases()
    yield from rule_owner_cases()


def rule_owner_cases():
    """Phase 43 operation contracts consumed by API, CLI, LSP and DAP."""
    enum = 'enum Color : uint8 { Red, Blue } '
    flags = 'flags Access : uint8 { Read, Write } '
    yield 'count-weak-control', enum + 'void main(){Color?.count();}', "expected an identifier, got '?.'"
    yield ('name-argument-control', enum + 'void main(){Color v_c=Color.Red;v_c.name(1);}',
           'enum value methods do not accept weak access or arguments')
    yield 'enum-convert-control', enum + 'void main(){Color.fromInt64(true);}', 'expected int64, got bool'
    yield ('numeric-convert-control', 'void main(){int64 v_n=1;v_n.toInt8(1);}',
           "numeric conversion 'toInt8' uses '.' and takes no arguments")
    yield ('enum-static-generics', 'enum E { A static int64 identity(int64 v_x){return v_x;} } '
           'void main(){E.identity<int64>(1);}', "method 'identity' is not generic")
    yield ('enum-instance-generics', 'enum E { A int64 identity(int64 v_x){return v_x;} } '
           'void main(){E v_e=E.A;v_e.identity<int64>(1);}', "method 'identity' is not generic")
    yield ('closure-fallthrough', 'alias F = int64 Function(); void main(){F s_f=(){};}',
           'must return int64')
    yield ('task-fallthrough', 'void main(){Task<int64> s_t=async {};}', 'must return int64')
    yield ('isolate-fallthrough', 'void main(){Isolate<int64> s_i=isolate {};}', 'must return int64')
    yield ('closure-branch-fallthrough', 'alias F = int64 Function(); void main(){bool v_ready=true;'
           'F s_f=(){if(v_ready){return 1;}};}', 'must return int64')
    yield ('task-branch-fallthrough', 'void main(){bool v_ready=true;'
           'Task<int64> s_t=async {if(v_ready){return 1;}};}', 'must return int64')
    yield ('isolate-branch-fallthrough', 'void main(){bool v_ready=true;'
           'Isolate<int64> s_i=isolate {if(v_ready){return 1;}};}', 'must return int64')
    for name, args, error in (
            ('argument', '(1)', 'enum count expects no arguments'),
            ('label', '(v_x=1)', 'enum count expects no arguments'),
            ('generic', '<int64>()', "method 'count' is not generic")):
        yield 'count-' + name, enum + 'void main(){Color.count' + args + ';}', error
    for name, value, extra, error in (
            ('bool', 'true', '', 'expected Access, got bool'),
            ('text', '"x"', '', 'expected Access, got string'),
            ('other', 'Other.One', 'flags Other : uint8 { One } ', 'expected Access, got Other'),
            ('computed', 'wrong()', 'bool wrong(){return true;} ', 'expected Access, got bool')):
        yield ('has-' + name, flags + extra + 'void main(){Access v_a=Access.Read;v_a.has(' + value + ');}', error)
    stream = ('import std.net; class Server { static Map<int64, embed net.TcpStream> s_peers='
              'new Map<int64, embed net.TcpStream>(); } ')
    for name, key, method, args, error in (
            ('key', 'true', 'readAsync', 's_b,0,1,1', 'expected int64, got bool'),
            ('offset', '1', 'readAsync', 's_b,false,1,1', 'expected int64, got bool'),
            ('length', '1', 'readAsync', 's_b,0,false,1', 'expected int64, got bool'),
            ('timeout', '1', 'readAsync', 's_b,0,1,false', 'expected int64, got bool'),
            ('buffer', '1', 'readAsync', '42,0,1,1', 'requires a strong NativeBuffer local'),
            ('write-offset', '1', 'writeAsync', 's_b,false,1,1', 'expected int64, got bool')):
        yield ('stream-' + name, stream + 'void main(){NativeBuffer s_b=new NativeBuffer(8);'
               'Server.s_peers[' + key + ']?.' + method + '(' + args + ');}', error)
    for name, key, timeout in (('key', 'true', '1'), ('timeout', '1', 'true')):
        yield ('stream-insert-' + name, stream + 'void main(){'
               'net.TcpListener s_l=net.listen("127.0.0.1",0);Server.s_peers.insert(' +
               key + ',s_l.acceptAsync(' + timeout + '));}', 'expected int64, got bool')
    yield ('stream-insert-factory', stream + 'void main(){'
           'net.TcpStream s_p=net.connectAsync("127.0.0.1",0,1);Server.s_peers.insert(1,s_p);}',
           'direct listener.acceptAsync')
    resource = ('extern "C" c_owned uint8 open_item(); extern "C" void drop_item(c_inout uint8 v_p); '
                'NativeResource<drop_item> makeItem(){unsafe{'
                'NativeResource s_r=new NativeResource(open_item(),drop_item);return transfer s_r;}} ')
    for name, value in (('direct', 'transfer s_r'), ('nested', '1+(transfer s_r)')):
        yield ('resource-transfer-' + name, resource + 'void main(){unsafe{'
               'NativeResource s_r=new NativeResource(open_item(),drop_item);int64 v_n=' + value + ';}}',
               'transfer is only supported for a native transfer parameter')
    yield ('resource-call-use', resource + 'void main(){unsafe{makeItem();}}',
           'NativeResource result requires an explicit transfer')
    for name, modifier, receiver, setup in (
            ('static', 'static ', 'Factory.make', ''),
            ('method', '', 's_f.make', 'Factory s_f=new Factory();')):
        yield ('resource-' + name + '-use', resource + 'class Factory {' + modifier +
               'NativeResource<drop_item> make(){unsafe{return transfer makeItem();}}} '
               'void main(){' + setup + 'unsafe{' + receiver + '();}}',
               'NativeResource result requires an explicit transfer')


def factoring_cases():
    """Phase 42 source rules, shared by API, projects, LSP and DAP."""
    for name, body, error in (
        ('runtime-resize-arity', 'void main(){NativeBuffer s_b=new NativeBuffer(8);s_b.resize();}', 'NativeBuffer.resize expects one positional size'),
        ('runtime-resize-type', 'void main(){NativeBuffer s_b=new NativeBuffer(8);s_b.resize(true);}', 'expected int64, got bool'),
        ('runtime-count-arity', 'void main(){NativeBuffer s_b=new NativeBuffer(8);s_b.count(1);}', 'NativeBuffer supports only count()'),
        ('runtime-view-arity', 'void main(){NativeBuffer s_b=new NativeBuffer(8);NativeView s_v=new NativeView(s_b,0,8);s_v.count(1);}', 'NativeView supports only count()'),
        ('runtime-read-arity', 'void main(){NativeBuffer s_b=new NativeBuffer(8);s_b.readUtf8(0);}', 'NativeBuffer.readUtf8 expects offset and length'),
        ('runtime-write-type', 'void main(){NativeBuffer s_b=new NativeBuffer(8);s_b.writeUtf8(42,0,0);}', 'expected string, got int64'),
        ('native-scalar-alias', 'extern "C" void pair(c_in c_int v_a,c_in c_long v_b);void main(){int64 v_n=0;unsafe{pair(v_n,v_n);}}', 'C pointer arguments borrowing the same local require identical native pointee types'),
        ('native-slot-value', 'extern "C" void slots(c_inout c_ptr c_int v_a);void main(){int64 v_n=0;unsafe{slots(v_n);}}', 'C pointer-to-pointer argument requires a matching NativePtr'),
        ('native-slot-alias', 'extern "C" void alias_slots(c_inout c_ptr c_int v_a,c_inout c_ptr c_long v_b);void main(){NativePtr v_p=null;unsafe{alias_slots(v_p,v_p);}}', 'C pointer-to-pointer aliases require identical native pointee types'),
        ('native-output-role', 'extern "C" void owned(c_owned_out c_int v_a);void main(){int64 v_n=0;unsafe{owned(v_n);}}', 'owned output requires a strong NativeResource local'),
        ('template-weak', 'class Item {} void main(){Item s_i=new Item();Item w_i=s_i;string v_s=`${w_i}`;}', 'cannot print weak reference'),
        ('template-void', 'void noop(){} void main(){string v_s=`${noop()}`;}', 'cannot print void'),
        ('constructor-list-identity', 'void main(){List<int64> s_l=new List<string>();}', "constructor must match list type 'List<int64>'"),
        ('record-result-place', 'extern "C" struct Record {int64 v_n as "n";} Record get(){return Record(1);} void main(){get().v_n=2;}', 'struct field assignment requires a mutable local'),
        ('template-native-record', 'extern "C" struct Record {int64 v_n as "n";} void main(){Record v_r=Record(1);string v_s=`${v_r}`;}', 'cannot interpolate Record'),
        ('runtime-read-type', 'bool wrong(){return true;} void main(){NativeBuffer s_b=new NativeBuffer(8);s_b.readUtf8(0,wrong());}', 'expected int64, got bool'),
        ('native-opaque-value', 'extern "C" void plain(NativePtr v_p);void main(){unsafe{plain(42);}}', 'expected NativePtr, got int64'),
        ('native-erased-value', 'extern "C" void plain(c_ptr c_int v_p);void main(){unsafe{plain(42);}}', 'expected NativePtr, got int64'),
        ('native-string-value', 'extern "C" void plain(cstring v_s);void main(){unsafe{plain(true);}}', 'expected string, got bool'),
        ('native-utf8-value', 'extern "C" void plain(c_in string v_s);void main(){unsafe{plain(true);}}', 'expected string, got bool'),
        ('ready-factory-timeout', 'import std.net; void main(){net.TcpListener s_l=net.listen("127.0.0.1",0);net.TcpStream s_p=s_l.acceptAsync(true);}', 'expected int64, got bool'),
        ('ready-factory-owner', 'import std.net; void main(){net.TcpListener s_l=net.listen("127.0.0.1",0);s_l.acceptAsync(1);}', 'requires a strong local initializer'),
        ('native-field-place', 'extern "C" void drop(c_inout uint8 v_p);extern "C" void use(c_in uint8 v_p);class Child {NativeResource<drop> e_r;} class Holder {static Child s_child=new Child();} void main(){unsafe{use(Holder.s_child.e_r);}}', 'NativeResource field move requires a strong local class receiver'),
        ('native-worker-reference', 'extern "C" int64 staged_step(c_inout uint8 v_bytes,int64 v_length);void main(){NativeBuffer s_b=new NativeBuffer(2);unsafe{s_b.runAsync(staged_step<int64>,0);}}', 'explicit type arguments require a generic function reference or call'),
        ('alias-diagnostic-order', 'alias F = int64 Function();void main(){int64 v_n=; /*', "expected an identifier, got ';'"),
    ):
        yield name, body, error


def ownership_cases():
    """Source rules shared by projects, API, editor and debugger consumers."""
    model = ("alias F = int64 Function(); int64 one() { return 1; } "
             "void take(F v_f) {} class Box { F v_f; F e_f; } ")
    literal = "() { return v_n; }"
    selection = "switch (v_n) { case 1 => @, default => @ }"
    for prefix in ("v_", "w_"):
        for form, value in (("direct", literal), ("switch", selection.replace("@", literal))):
            yield ("owner-store-" + prefix[0] + "-" + form,
                   model + "void main() { int64 v_n = 42; F " + prefix +
                   "f = one; " + prefix + "f = " + value + "; }",
                   "capturing closure requires a strong local")
    yield ("owner-field", model + "void main() { int64 v_n = 42; Box s_b = new Box(); "
           "s_b.v_f = " + literal + "; }", "capturing closure requires a strong local")
    yield ("owner-optional-field", model + "void main() { int64 v_n = 42; Box s_b = new Box(); "
           "Box w_b = s_b; w_b?.v_f = " + literal + "; }", "capturing closure requires a strong local")
    yield ("owner-switch-local", model + "void main() { int64 v_n = 42; F v_f = " +
           selection.replace("@", literal) + "; }", "capturing closure requires a strong local")
    yield ("owner-switch-return", model + "F bad(int64 v_n) { return " +
           selection.replace("@", literal) + "; } void main() {}", "capturing closures cannot be returned")
    yield ("owner-alias-return", model + "F bad(int64 v_n) { F v_f = one; v_f = " +
           literal + "; return v_f; } void main() {}", "capturing closure requires a strong local")
    yield ("owner-switch-argument", model + "void main() { int64 v_n = 42; F s_f = " +
           literal + "; take(" + selection.replace("@", "s_f") + "); }", "strong argument")
    yield ("owner-nested-argument", model + "void main() { int64 v_n = 42; F s_f = " +
           literal + "; F w_f = s_f; take(" + selection.replace("@", selection.replace("@", "s_f")) +
           "); }", "strong argument")
    yield ("owner-mixed-argument", model + "void main() { int64 v_n = 42; F s_f = " +
           literal + "; F w_f = s_f; take(switch (v_n) { case 1 => w_f, default => s_f }); }", "strong argument")
    yield ("owner-alias-switch-return", model + "F bad(int64 v_n) { F s_f = " + literal +
           "; F w_f = s_f; return " + selection.replace("@", "w_f") +
           "; } void main() {}", "expires on return")
    for name, target, declarations in (
            ("generic", "generic<int64>", "void generic<T : value>(F v_f) {} "),
            ("method", "s_sink.use", "class Sink { void use(F v_f) {} } "),
            ("constructor", "new Sink", "class Sink { constructor(F v_f) {} } "),
            ("callable", "v_sink", "alias Sink = void Function(F); ")):
        setup = "Sink s_sink = new Sink(); " if name == "method" else "Sink v_sink = take; " if name == "callable" else ""
        statement = "Sink s_sink = " if name == "constructor" else ""
        yield ("owner-inline-" + name, model + declarations + "void main() { int64 v_n = 42; " +
               setup + statement + target + "(" + literal + "); }", "capturing closure requires a strong local")
    yield ("owner-inline-argument", model + "void main() { int64 v_n = 42; take(" +
           literal + "); }", "capturing closure requires a strong local")
    yield ("owner-embedded-assignment", model + "void main() { Box s_b = new Box(); s_b.e_f = one; }",
           "embedded callable assignment requires create")
    for name, args in (("empty", ""), ("scalar", "1"), ("function", "one"),
                       ("extra", literal + ", 1"), ("label", "v_arg = " + literal)):
        yield ("embedded-create-" + name, model + "void main() { int64 v_n = 42; "
               "Box s_b = new Box(); s_b.e_f.create(" + args + "); }",
               "embedded callable create requires one closure literal")
    yield ("embedded-create-generic", model + "void main() { Box s_b = new Box(); "
           "s_b.e_f.create<int64>(() { return 1; }); }", "embedded callable create requires one closure literal")
    for name, args, error in (("empty", "", "expects one positional size"),
                              ("extra", "1, 2", "expects one positional size"),
                              ("label", "v_size = 1", "expects one positional size"),
                              ("bool", "true", "expected int64, got bool")):
        yield "buffer-" + name, "void main() { NativeBuffer s_b = new NativeBuffer(" + args + "); }", error
    for name, args, error in (("missing", "s_b", "constructor expects"),
                              ("extra", "s_b, 0, 1, 2", "constructor expects"),
                              ("source", "42, 0, 1", "requires a strong NativeBuffer"),
                              ("offset", "s_b, false, 1", "expected int64, got bool"),
                              ("count", "s_b, 0, true", "expected int64, got bool")):
        yield ("view-" + name, "void main() { NativeBuffer s_b = new NativeBuffer(8); "
               "NativeView s_v = new NativeView(" + args + "); }", error)
    for name, setup, arg in (("scalar", "", "42"), ("null", "", "null"),
                             ("text", "List<string> s_l = new List<string>();", "s_l"),
                             ("weak", "List<int64> s_l = new List<int64>(); List<int64> w_l = s_l;", "w_l")):
        yield ("native-array-" + name, 'extern "C" c_int total(c_in c_int[] v_items, c_int v_count); '
               'void main() { ' + setup + ' unsafe { total(' + arg + ', 1); } }',
               "array argument requires a strong List<int64> local")


def lifetime_cases():
    for label, receiver in (("plain", "forward(w_box)"), ("cast", "(forward(w_box) as Box)"),
                            ("optional", "(forward(w_box) as? Box)")):
        for alias in (False, True):
            child = receiver + "?.e_item"
            result = "Item w_i = " + child + "; return w_i;" if alias else "return " + child + ";"
            yield ("origin-" + label + ("-alias" if alias else ""),
                   "class Item {} class Box { Item e_item; } "
                   "weak Box forward(Box w_b) { return w_b; } "
                   "weak Item bad() { Box s_b = new Box(); s_b.e_item = new Item(); "
                   "Box w_box = s_b; " + result + " } void main() { Item w_i = bad(); }",
                   "expires on return")
