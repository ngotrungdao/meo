"""Shared project and compiler-API cases for expression compatibility."""


def expression_cases():
    """Yield a stable name, complete source, and the first expected diagnostic."""
    definitions = ("class Box { int64 nValue; } void take(int64 nValue) {} "
                   "T identity<T : value>(T xValue) { return xValue; } ")
    destinations = {
        "local": "int64 nValue = @;",
        "field": "own Box bOwner = new Box(); bOwner.nValue = @;",
        "argument": "take(@);",
        "generic": "int64 nValue = identity<int64>(@);",
        "list": "own List<int64> l = new List<int64>(); l.add(@);",
        "task": "own Task<int64> t = async { return @; };",
        "isolate": "own Isolate<int64> i = isolate { return @; };",
        "sender": ("own Channel<int64> q = new Channel<int64>(1, 16); "
                   "Sender<int64> s = q.sender(); s.send(@);"),
    }
    for slot, statement in destinations.items():
        for kind, expr in (("literal", "false"), ("comparison", "1 == 1"), ("unary", "!false")):
            yield (slot + "-" + kind, definitions + "void main() { " +
                   statement.replace("@", expr) + " }", "expected int64, got bool")
    for name, statement, error in (
        ("bool-add", "int64 nValue = true + false;", "arithmetic requires numeric"),
        ("concat", 'string s = "x" + 1;', "expected string, got int64"),
        ("numeric-text", "string s = 1 + 2;", "expected string, got int64"),
        ("literal-method", "true.fake();", "bool has no method 'fake'"),
        ("numeric-method", "(1 + 2).fake();", "int64 has no method 'fake'"),
        ("task-value", "int64 nValue = async { return 1; };", "closure literal requires a callable type"),
        ("closure-value", "int64 nValue = () { return 1; };", "closure literal requires a callable type"),
        ("task-argument", "take(async { return 1; });", "async requires a strong or embedded"),
        ("closure-argument", "take(() { return 1; });", "closure literal requires an expected callable"),
        ("negate", "bool bValue = -1;", "expected bool, got int64"),
        ("logic", "string s = !false;", "expected string, got bool"),
        ("arithmetic", "int64 nValue = 1 + true;", "expected int64, got bool"),
        ("equality", "bool bValue = 1 == true;", "got bool"),
        ("negate-bool", "int64 nValue = -true;", "arithmetic requires numeric"),
        ("mixed", "float32 xValue = 1.0; float64 yValue = 2.0; float64 nValue = yValue + xValue;", "got float32"),
        ("weak", "own Box bOwner = new Box(); weak Box bView = &bOwner; int64 nValue = bView;", "got weak reference"),
        ("test", "own Box bOwner = new Box(); int64 nValue = bOwner is Box;", "got bool"),
        ("read", "own List<int64> l = new List<int64>(); bool bValue = l[0];", "got int64"),
        ("fallback", "own Map<int64,int64> values = new Map<int64,int64>(); bool bValue = values[1] ?? 0;", "got int64"),
        ("fallback-input", "own Map<int64,int64> values = new Map<int64,int64>(); take(values[1] ?? false);", "got bool"),
        ("await", "own Task<int64> t = async { return 1; }; bool bValue = await t;", "got int64"),
        ("capacity", "own Channel<int64> q = new Channel<int64>(false, 16);", "got bool"),
        ("bytes", "own Channel<int64> q = new Channel<int64>(1, !false);", "got bool"),
        ("method", "float32 xValue = 1.0; xValue.fake();", "float32 has no method 'fake'"),
        ("bool-method", "bool xValue = true; xValue.fake();", "bool has no method 'fake'"),
        ("statement", "int64 xValue = 1; xValue + 2;", "expected an assignment or function call"),
        ("literal-statement", "1;", "expected an assignment or function call"),
    ):
        yield name, definitions + "void main() { " + statement + " }", error
    for label, decl in (("v", "F"), ("w", "weak F")):
        yield ("closure-" + label, "alias F = int64 Function(); void main() { " +
               decl + " fn = () { return 1; }; }", "must be declared with 'own'")
    yield ("strong-callable", "alias F = int64 Function(); int64 one() { return 1; } "
           "void main() { own F fnOwner = one; }", "requires a closure literal")
    yield ("exception-local", "exception Oops {} void main() { Oops e = Oops(); }",
           "exception values can only be bound in a catch clause")
    yield "return", "int64 bad() { return !false; } void main() {}", "expected int64, got bool"
    yield from ownership_cases()
    yield from factoring_cases()
    yield from rule_owner_cases()


def rule_owner_cases():
    """Operation contracts consumed by API, CLI, LSP and DAP."""
    rx = ("void main(){ own Channel<int64> ch = new Channel<int64>(1, 128); "
          "Receiver<int64> rx = ch.receiver(); ")
    yield "receive-temporary", rx + "int64 n = rx.tryReceive().value; }", "before reading value"
    yield ("receive-inference", "void take<T:value>(T x) {} " + rx + "take(rx.tryReceive()); }",
           "ReceiveResult cannot be used as a generic argument")
    yield ("set-slot", "void main(){ own Set<int64> a = new Set<int64>(); "
           "own List<embed Set<int64>> sets = new List<embed Set<int64>>(); "
           "a.union(sets[0], &a); }", "use a compatible weak argument")
    enum = 'enum Color : uint8 { Red, Blue } '
    flags = 'flags Access : uint8 { Read, Write } '
    yield 'count-weak-control', enum + 'void main(){Color?.count();}', "expected an identifier, got '?.'"
    yield ('name-argument-control', enum + 'void main(){Color cValue=Color.Red;cValue.name(1);}',
           'enum value methods do not accept weak access or arguments')
    yield 'enum-convert-control', enum + 'void main(){Color.fromInt64(true);}', 'expected int64, got bool'
    yield ('numeric-convert-control', 'void main(){int64 nValue=1;nValue.toInt8(1);}',
           "numeric conversion 'toInt8' uses '.' and takes no arguments")
    yield ('enum-static-generics', 'enum E { A static int64 identity(int64 xValue){return xValue;} } '
           'void main(){E.identity<int64>(1);}', "method 'identity' is not generic")
    yield ('enum-instance-generics', 'enum E { A int64 identity(int64 xValue){return xValue;} } '
           'void main(){E e=E.A;e.identity<int64>(1);}', "method 'identity' is not generic")
    yield ('closure-fallthrough', 'alias F = int64 Function(); void main(){own F fOwner=(){};}',
           'must return int64')
    yield ('task-fallthrough', 'void main(){own Task<int64> t=async {};}', 'must return int64')
    yield ('isolate-fallthrough', 'void main(){own Isolate<int64> i=isolate {};}', 'must return int64')
    yield ('closure-branch-fallthrough', 'alias F = int64 Function(); void main(){bool readyValue=true;'
           'own F fOwner=(){if(readyValue){return 1;}};}', 'must return int64')
    yield ('task-branch-fallthrough', 'void main(){bool readyValue=true;'
           'own Task<int64> t=async {if(readyValue){return 1;}};}', 'must return int64')
    yield ('isolate-branch-fallthrough', 'void main(){bool readyValue=true;'
           'own Isolate<int64> i=isolate {if(readyValue){return 1;}};}', 'must return int64')
    for name, args, error in (
            ('argument', '(1)', 'enum count expects no arguments'),
            ('label', '(xValue=1)', 'enum count expects no arguments'),
            ('generic', '<int64>()', "method 'count' is not generic")):
        yield 'count-' + name, enum + 'void main(){Color.count' + args + ';}', error
    for name, value, extra, error in (
            ('bool', 'true', '', 'expected Access, got bool'),
            ('text', '"x"', '', 'expected Access, got string'),
            ('other', 'Other.One', 'flags Other : uint8 { One } ', 'expected Access, got Other'),
            ('computed', 'wrong()', 'bool wrong(){return true;} ', 'expected Access, got bool')):
        yield ('has-' + name, flags + extra + 'void main(){Access aValue=Access.Read;aValue.has(' + value + ');}', error)
    stream = ('import std.net; class Server { static own Map<int64, embed net.TcpStream> peers='
              'new Map<int64, embed net.TcpStream>(); } ')
    for name, key, method, args, error in (
            ('key', 'true', 'readAsync', 'bOwner,0,1,1', 'expected int64, got bool'),
            ('offset', '1', 'readAsync', 'bOwner,false,1,1', 'expected int64, got bool'),
            ('length', '1', 'readAsync', 'bOwner,0,false,1', 'expected int64, got bool'),
            ('timeout', '1', 'readAsync', 'bOwner,0,1,false', 'expected int64, got bool'),
            ('buffer', '1', 'readAsync', '42,0,1,1', 'requires a strong NativeBuffer local'),
            ('write-offset', '1', 'writeAsync', 'bOwner,false,1,1', 'expected int64, got bool')):
        yield ('stream-' + name, stream + 'void main(){own NativeBuffer bOwner=new NativeBuffer(8);'
               'Server.peers[' + key + ']?.' + method + '(' + args + ');}', error)
    for name, key, timeout in (('key', 'true', '1'), ('timeout', '1', 'true')):
        yield ('stream-insert-' + name, stream + 'void main(){'
               'own net.TcpListener l=net.listen("127.0.0.1",0);Server.peers.insert(' +
               key + ',l.acceptAsync(' + timeout + '));}', 'expected int64, got bool')
    yield ('stream-insert-factory', stream + 'void main(){'
           'own net.TcpStream pOwner=net.connectAsync("127.0.0.1",0,1);Server.peers.insert(1,pOwner);}',
           'direct listener.acceptAsync')
    resource = ('extern "C" c_owned uint8 open_item(); extern "C" void drop_item(c_inout uint8 p); '
                'NativeResource<drop_item> makeItem(){unsafe{'
                'own NativeResource rOwner=new NativeResource(open_item(),drop_item);return transfer rOwner;}} ')
    for name, value in (('direct', 'transfer rOwner'), ('nested', '1+(transfer rOwner)')):
        yield ('resource-transfer-' + name, resource + 'void main(){unsafe{'
               'own NativeResource rOwner=new NativeResource(open_item(),drop_item);int64 nValue=' + value + ';}}',
               'transfer is only supported for a native transfer parameter')
    yield ('resource-call-use', resource + 'void main(){unsafe{makeItem();}}',
           'NativeResource result requires an explicit transfer')
    for name, modifier, receiver, setup in (
            ('static', 'static ', 'Factory.make', ''),
            ('method', '', 'fOwner.make', 'own Factory fOwner=new Factory();')):
        yield ('resource-' + name + '-use', resource + 'class Factory {' + modifier +
               'NativeResource<drop_item> make(){unsafe{return transfer makeItem();}}} '
               'void main(){' + setup + 'unsafe{' + receiver + '();}}',
               'NativeResource result requires an explicit transfer')


def factoring_cases():
    """Phase 42 source rules, shared by API, projects, LSP and DAP."""
    for name, body, error in (
        ('runtime-resize-arity', 'void main(){own NativeBuffer bOwner=new NativeBuffer(8);bOwner.resize();}', 'NativeBuffer.resize expects one positional size'),
        ('runtime-resize-type', 'void main(){own NativeBuffer bOwner=new NativeBuffer(8);bOwner.resize(true);}', 'expected int64, got bool'),
        ('runtime-count-arity', 'void main(){own NativeBuffer bOwner=new NativeBuffer(8);bOwner.count(1);}', 'NativeBuffer supports only count()'),
        ('runtime-view-arity', 'void main(){own NativeBuffer bOwner=new NativeBuffer(8);own NativeView v=new NativeView(bOwner,0,8);v.count(1);}', 'NativeView supports only count()'),
        ('runtime-read-arity', 'void main(){own NativeBuffer bOwner=new NativeBuffer(8);bOwner.readUtf8(0);}', 'NativeBuffer.readUtf8 expects offset and length'),
        ('runtime-write-type', 'void main(){own NativeBuffer bOwner=new NativeBuffer(8);bOwner.writeUtf8(42,0,0);}', 'expected string, got int64'),
        ('native-scalar-alias', 'extern "C" void pair(c_in c_int aValue,c_in c_long bValue);void main(){int64 nValue=0;unsafe{pair(nValue,nValue);}}', 'C pointer arguments borrowing the same local require identical native pointee types'),
        ('native-slot-value', 'extern "C" void slots(c_inout c_ptr c_int aValue);void main(){int64 nValue=0;unsafe{slots(nValue);}}', 'C pointer-to-pointer argument requires a matching NativePtr'),
        ('native-slot-alias', 'extern "C" void alias_slots(c_inout c_ptr c_int aValue,c_inout c_ptr c_long bValue);void main(){NativePtr p=null;unsafe{alias_slots(p,p);}}', 'C pointer-to-pointer aliases require identical native pointee types'),
        ('native-output-role', 'extern "C" void owned(c_owned_out c_int aValue);void main(){int64 nValue=0;unsafe{owned(nValue);}}', 'owned output requires a strong NativeResource local'),
        ('template-weak', 'class Item {} void main(){own Item i=new Item();weak Item iView=&i;string s=`${iView}`;}', 'cannot print weak reference'),
        ('template-void', 'void noop(){} void main(){string s=`${noop()}`;}', 'cannot print void'),
        ('constructor-list-identity', 'void main(){own List<int64> l=new List<string>();}', "constructor must match list type 'List<int64>'"),
        ('record-result-place', 'extern "C" struct Record {int64 nValue as "n";} Record get(){return Record(1);} void main(){get().nValue=2;}', 'struct field assignment requires a mutable local'),
        ('template-native-record', 'extern "C" struct Record {int64 nValue as "n";} void main(){Record rValue=Record(1);string s=`${rValue}`;}', 'cannot interpolate Record'),
        ('runtime-read-type', 'bool wrong(){return true;} void main(){own NativeBuffer bOwner=new NativeBuffer(8);bOwner.readUtf8(0,wrong());}', 'expected int64, got bool'),
        ('native-opaque-value', 'extern "C" void plain(NativePtr p);void main(){unsafe{plain(42);}}', 'expected NativePtr, got int64'),
        ('native-erased-value', 'extern "C" void plain(c_ptr c_int p);void main(){unsafe{plain(42);}}', 'expected NativePtr, got int64'),
        ('native-string-value', 'extern "C" void plain(cstring s);void main(){unsafe{plain(true);}}', 'expected string, got bool'),
        ('native-utf8-value', 'extern "C" void plain(c_in string s);void main(){unsafe{plain(true);}}', 'expected string, got bool'),
        ('ready-factory-timeout', 'import std.net; void main(){own net.TcpListener l=net.listen("127.0.0.1",0);own net.TcpStream pOwner=l.acceptAsync(true);}', 'expected int64, got bool'),
        ('ready-factory-owner', 'import std.net; void main(){own net.TcpListener l=net.listen("127.0.0.1",0);l.acceptAsync(1);}', 'requires a strong local initializer'),
        ('native-field-place', 'extern "C" void drop(c_inout uint8 p);extern "C" void use(c_in uint8 p);class Child {embed NativeResource<drop> r;} class Holder {static own Child childOwner=new Child();} void main(){unsafe{use(Holder.childOwner.r);}}', 'NativeResource field move requires a strong local class receiver'),
        ('native-worker-reference', 'extern "C" int64 staged_step(c_inout uint8 bytesValue,int64 lengthValue);void main(){own NativeBuffer bOwner=new NativeBuffer(2);unsafe{bOwner.runAsync(staged_step<int64>,0);}}', 'explicit type arguments require a generic function reference or call'),
        ('alias-diagnostic-order', 'alias F = int64 Function();void main(){int64 nValue=; /*', "expected an identifier, got ';'"),
    ):
        yield name, body, error


def ownership_cases():
    """Source rules shared by projects, API, editor and debugger consumers."""
    model = ("alias F = int64 Function(); int64 one() { return 1; } "
             "void take(F f) {} class Box { F f; embed F fChild; constructor() { this.fChild.create(() { return 1; }); } } ")
    literal = "() { return nValue; }"
    selection = "switch (nValue) { case 1 => @, default => @ }"
    for role, declaration in (("v", "F"), ("w", "weak F")):
        for form, value in (("direct", literal), ("switch", selection.replace("@", literal))):
            yield ("owner-store-" + role + "-" + form,
                   model + "void main() { int64 nValue = 42; " + declaration +
                   " callback = one; callback = " + value + "; }",
                   "capturing closure requires a strong local")
    yield ("owner-field", model + "void main() { int64 nValue = 42; own Box bOwner = new Box(); "
           "bOwner.f = " + literal + "; }", "capturing closure requires a strong local")
    yield ("owner-optional-field", model + "void main() { int64 nValue = 42; own Box bOwner = new Box(); "
           "weak Box bView = &bOwner; bView?.f = " + literal + "; }", "capturing closure requires a strong local")
    yield ("owner-switch-local", model + "void main() { int64 nValue = 42; F f = " +
           selection.replace("@", literal) + "; }", "capturing closure requires a strong local")
    yield ("owner-switch-return", model + "F bad(int64 nValue) { return " +
           selection.replace("@", literal) + "; } void main() {}", "capturing closures cannot be returned")
    yield ("owner-alias-return", model + "F bad(int64 nValue) { F f = one; f = " +
           literal + "; return f; } void main() {}", "capturing closure requires a strong local")
    yield ("owner-switch-argument", model + "void main() { int64 nValue = 42; own F fOwner = " +
           literal + "; take(" + selection.replace("@", "fOwner") + "); }", "strong argument")
    yield ("owner-nested-argument", model + "void main() { int64 nValue = 42; own F fOwner = " +
           literal + "; weak F fView = fOwner; take(" + selection.replace("@", selection.replace("@", "fOwner")) +
           "); }", "strong argument")
    yield ("owner-mixed-argument", model + "void main() { int64 nValue = 42; own F fOwner = " +
           literal + "; weak F fView = fOwner; take(switch (nValue) { case 1 => fView, default => fOwner }); }", "strong argument")
    yield ("owner-alias-switch-return", model + "F bad(int64 nValue) { own F fOwner = " + literal +
           "; weak F fView = fOwner; return " + selection.replace("@", "fView") +
           "; } void main() {}", "expires on return")
    for name, target, declarations in (
            ("generic", "generic<int64>", "void generic<T : value>(F f) {} "),
            ("method", "sinkOwner.use", "class Sink { void use(F f) {} } "),
            ("constructor", "new Sink", "class Sink { constructor(F f) {} } "),
            ("callable", "sink", "alias Sink = void Function(F); ")):
        setup = "own Sink sinkOwner = new Sink(); " if name == "method" else "Sink sink = take; " if name == "callable" else ""
        statement = "own Sink sinkOwner = " if name == "constructor" else ""
        yield ("owner-inline-" + name, model + declarations + "void main() { int64 nValue = 42; " +
               setup + statement + target + "(" + literal + "); }", "capturing closure requires a strong local")
    yield ("owner-inline-argument", model + "void main() { int64 nValue = 42; take(" +
           literal + "); }", "capturing closure requires a strong local")
    yield ("owner-embedded-assignment", model + "void main() { own Box bOwner = new Box(); bOwner.fChild = one; }",
           "embedded callable assignment requires create")
    for name, args in (("empty", ""), ("scalar", "1"), ("function", "one"),
                       ("extra", literal + ", 1"), ("label", "argValue = " + literal)):
        yield ("embedded-create-" + name, model + "void main() { int64 nValue = 42; "
               "own Box bOwner = new Box(); bOwner.fChild.create(" + args + "); }",
               "embedded callable create requires one closure literal")
    yield ("embedded-create-generic", model + "void main() { own Box bOwner = new Box(); "
           "bOwner.fChild.create<int64>(() { return 1; }); }", "embedded callable create requires one closure literal")
    for name, args, error in (("empty", "", "expects one positional size"),
                              ("extra", "1, 2", "expects one positional size"),
                              ("label", "sizeValue = 1", "expects one positional size"),
                              ("bool", "true", "expected int64, got bool")):
        yield "buffer-" + name, "void main() { own NativeBuffer bOwner = new NativeBuffer(" + args + "); }", error
    for name, args, error in (("missing", "bOwner", "constructor expects"),
                              ("extra", "bOwner, 0, 1, 2", "constructor expects"),
                              ("source", "42, 0, 1", "requires a strong NativeBuffer"),
                              ("offset", "bOwner, false, 1", "expected int64, got bool"),
                              ("count", "bOwner, 0, true", "expected int64, got bool")):
        yield ("view-" + name, "void main() { own NativeBuffer bOwner = new NativeBuffer(8); "
               "own NativeView v = new NativeView(" + args + "); }", error)
    for name, setup, arg in (("scalar", "", "42"), ("null", "", "null"),
                             ("text", "own List<string> l = new List<string>();", "l"),
                             ("weak", "own List<int64> l = new List<int64>(); weak List<int64> lView = &l;", "lView")):
        yield ("native-array-" + name, 'extern "C" c_int total(c_in c_int[] itemsValue, c_int countValue); '
               'void main() { ' + setup + ' unsafe { total(' + arg + ', 1); } }',
               "array argument requires a strong List<int64> local")


def lifetime_cases():
    for label, receiver in (("plain", "forward(boxView)"), ("cast", "(forward(boxView) as Box)"),
                            ("optional", "(forward(boxView) as? Box)")):
        for alias in (False, True):
            child = receiver + "?.itemChild"
            result = "weak Item iView = " + child + "; return iView;" if alias else "return " + child + ";"
            yield ("origin-" + label + ("-alias" if alias else ""),
                   "class Item {} class Box { embed Item itemChild = new Item(); } "
                   "weak Box forward(weak Box bView) { return bView; } "
                   "weak Item bad() { own Box bOwner = new Box(); bOwner.itemChild = new Item(); "
                   "weak Box boxView = &bOwner; " + result + " } void main() { weak Item iView = bad(); }",
                   "expires on return")
