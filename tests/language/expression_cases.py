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
