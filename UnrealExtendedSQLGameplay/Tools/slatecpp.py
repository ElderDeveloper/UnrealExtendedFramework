"""Writes C++ for the syntax tree of the page. One function of the page becomes one C++ function that works on FVal, see ESGValue.h."""
import re

from slatejs import PageError

NAMESPACES = {"Math", "Object", "Array", "Number", "JSON", "Date", "console", "performance", "Promise", "String"}
MATH = {"floor": "FMath::FloorToDouble({})", "ceil": "FMath::CeilToDouble({})", "abs": "FMath::Abs({})", "round": "JsRound({})", "sqrt": "FMath::Sqrt({})", "log10": "FMath::LogX(10., {})",
        "exp": "FMath::Exp({})", "cos": "FMath::Cos({})", "sin": "FMath::Sin({})", "sign": "FMath::Sign({})"}
NUMBER_OPS = {"-", "*", "/", "%", "**", "|", "&", "^", "<<", ">>", ">>>"}
COMPARE = {"<": "Lt", ">": "Gt", "<=": "Le", ">=": "Ge"}


class Var:
    def __init__(self, name, kind, scope):
        self.name, self.kind, self.scope = name, kind, scope
        self.captured = self.changed = self.numeric = False
        self.values, self.init, self.slot, self.cpp = [], None, -1, clean(name)


class Scope:
    def __init__(self, parent, func):
        self.parent, self.func, self.vars, self.slots, self.id = parent, func, {}, 0, 0


class Func:
    def __init__(self, parent, label, line):
        self.parent, self.label, self.line, self.cpp, self.scope = parent, label, line, "", None


def clean(name):
    return re.sub(r"\W", lambda m: f"x{ord(m[0]):x}", name) + "_"


def quoted(text):
    """A wide C++ literal. Everything that is not plain ASCII is written by its code, and long texts are split."""
    out = ['L"']
    after_code = False
    size = 0
    for unit in text.encode("utf-16-le").hex(" ", 2).split() if text else ():
        code = int(unit[2:] + unit[:2], 16)
        c = chr(code)
        if after_code and c in "0123456789abcdefABCDEF" or size > 2000:
            out.append('" L"')
            size = 0
        after_code = False
        if c in '"\\':
            out.append("\\" + c)
        elif c == "\n":
            out.append("\\n")
        elif c == "\t":
            out.append("\\t")
        elif c == "?":
            out.append("\\?")
        elif 32 <= code < 127:
            out.append(c)
        else:
            out.append(f"\\x{code:04x}")
            after_code = True
        size += 1
    return "".join(out) + '"'


class Page:
    """Everything that is known about the whole script."""

    def __init__(self, tree, src, natives=(), hosts=(), classes=()):
        self.tree, self.src, self.natives = tree, src, set(natives)
        self.hosts, self.classes = set(hosts), set(classes)  # what a browser brings and the window has as well
        self.lines = [m.start() for m in re.finditer("\n", src)]
        self.root = Scope(None, None)
        self.refs, self.scopes, self.funcs, self.candidates = [], [], [], []
        self.atoms, self.texts, self.regexes, self.templates, self.free = {}, {}, {}, [], {}
        self.names, self.unused = {}, set()
        for statement in tree.body:
            self.hoist(statement, self.root)
        for statement in tree.body:
            self.visit(statement, self.root)
        self.resolve()
        self.infer()

    def line(self, pos):
        from bisect import bisect
        return bisect(self.lines, pos) + 1

    # ---- names ----
    def declare(self, target, kind, scope, init=None):
        t = target.type
        if t == "Identifier":
            var = Var(target.name, kind, scope)
            if target.name in scope.vars:
                raise PageError(f"{target.name} is declared twice, line {self.line(target.pos)}")
            scope.vars[target.name] = var
            target.var = var
            var.init = init
            if init is not None:
                var.values.append(init)
                self.candidates.append(var)
        elif t == "AssignmentPattern":
            self.declare(target.left, kind, scope)
        elif t == "RestElement":
            self.declare(target.argument, kind, scope)
        elif t == "ObjectPattern":
            for p in target.properties:
                self.declare(p if p.type == "RestElement" else p.value, kind, scope)
        elif t == "ArrayPattern":
            for p in target.elements:
                if p is not None:
                    self.declare(p, kind, scope)

    def hoist(self, statement, scope):
        if statement.type == "VariableDeclaration":
            for d in statement.declarations:
                self.declare(d.id, statement.kind, scope, d.init)
        elif statement.type == "FunctionDeclaration":
            var = Var(statement.name, "function", scope)
            scope.vars[statement.name] = var
            var.init = statement
            statement.var = var

    def inner(self, scope):
        new = Scope(scope, scope.func)
        self.scopes.append(new)
        new.id = len(self.scopes)
        return new

    def pattern(self, target, scope):
        """The expressions inside a pattern: defaults, computed keys and targets of assignments."""
        t = target.type
        if t == "AssignmentPattern":
            self.pattern(target.left, scope)
            self.visit(target.right, scope)
        elif t == "RestElement":
            self.pattern(target.argument, scope)
        elif t == "ObjectPattern":
            for p in target.properties:
                if p.type == "RestElement":
                    self.pattern(p, scope)
                else:
                    if p.computed:
                        self.visit(p.computed, scope)
                    self.pattern(p.value, scope)
        elif t == "ArrayPattern":
            for p in target.elements:
                if p is not None:
                    self.pattern(p, scope)
        elif not hasattr(target, "var"):  # no declaration, so something that exists gets a value
            self.visit(target, scope)
            if t == "Identifier":
                self.refs[-1][2] = True

    def block(self, body, scope):
        for s in body:
            self.hoist(s, scope)
        for s in body:
            self.visit(s, scope)

    def function(self, node, scope):
        func = Func(scope.func, getattr(node, "label", None) or node.name or "", self.line(node.pos))
        inner = Scope(scope, func)
        self.scopes.append(inner)
        inner.id = len(self.scopes)
        func.scope, node.func, node.scope = inner, func, inner
        self.funcs.append(node)
        node.self_var = None
        if node.name and node.type == "FunctionExpression":
            node.self_var = inner.vars[node.name] = Var(node.name, "self", inner)
        for p in node.params:
            self.declare(p, "param", inner)
        for p in node.params:
            self.pattern(p, inner)
        if node.body.type == "BlockStatement":
            self.block(node.body.body, inner)
        else:
            self.visit(node.body, inner)

    def visit(self, node, scope):
        if node is None:
            return
        t = node.type
        if t == "Identifier":
            self.refs.append([node, scope, False])
        elif t in ("FunctionDeclaration", "FunctionExpression", "ArrowFunctionExpression"):
            self.function(node, scope)
        elif t == "VariableDeclaration":
            for d in node.declarations:
                self.pattern(d.id, scope)
                if d.init is not None and d.init.type in ("ArrowFunctionExpression", "FunctionExpression") and d.id.type == "Identifier":
                    d.init.label = d.id.name
                self.visit(d.init, scope)
        elif t == "BlockStatement":
            node.scope = self.inner(scope)
            self.block(node.body, node.scope)
        elif t == "ForStatement":
            node.scope = self.inner(scope)
            if node.init is not None and node.init.type == "VariableDeclaration":
                self.hoist(node.init, node.scope)
            for part in (node.init, node.test, node.update, node.body):
                self.visit(part, node.scope)
        elif t in ("ForOfStatement", "ForInStatement"):
            self.visit(node.right, scope)
            node.scope = self.inner(scope)
            self.declare(node.left, node.kind, node.scope)
            self.pattern(node.left, node.scope)
            self.visit(node.body, node.scope)
        elif t == "TryStatement":
            self.visit(node.block, scope)
            if node.handler is not None:
                node.scope = self.inner(scope)
                if node.param is not None:
                    self.declare(node.param, "let", node.scope)
                self.visit(node.handler, node.scope)
            self.visit(node.finalizer, scope)
        elif t == "SwitchStatement":
            self.visit(node.discriminant, scope)
            for c in node.cases:
                self.visit(c.test, scope)
                c.scope = self.inner(scope)
                self.block(c.consequent, c.scope)
        elif t == "AssignmentExpression":
            if node.left.type in ("ArrayPattern", "ObjectPattern"):
                self.pattern(node.left, scope)
            else:
                self.visit(node.left, scope)
                if node.left.type == "Identifier":
                    self.refs[-1][2] = node
            self.visit(node.right, scope)
        elif t == "UpdateExpression":
            self.visit(node.argument, scope)
            if node.argument.type == "Identifier":
                self.refs[-1][2] = node
        elif t == "MemberExpression":
            self.visit(node.object, scope)
            self.visit(node.index, scope)
        elif t == "Property":
            self.visit(node.computed, scope)
            if node.value.type in ("ArrowFunctionExpression", "FunctionExpression"):
                node.value.label = node.key or ""
            self.visit(node.value, scope)
        elif t in ("IfStatement", "ConditionalExpression"):
            for part in (node.test, node.consequent, node.alternate):
                self.visit(part, scope)
        elif t == "WhileStatement":
            self.visit(node.test, scope)
            self.visit(node.body, scope)
        elif t in ("BinaryExpression", "LogicalExpression"):
            self.visit(node.left, scope)
            self.visit(node.right, scope)
        elif t in ("CallExpression", "NewExpression"):
            self.visit(node.callee, scope)
            for a in node.arguments:
                self.visit(a, scope)
        elif t == "TaggedTemplateExpression":
            self.visit(node.tag, scope)
            self.visit(node.quasi, scope)
        elif t in ("TemplateLiteral", "SequenceExpression"):
            for e in node.expressions:
                self.visit(e, scope)
        elif t == "ArrayExpression":
            for e in node.elements:
                self.visit(e, scope)
        elif t == "ObjectExpression":
            for p in node.properties:
                self.visit(p, scope)
        elif t in ("ReturnStatement", "ThrowStatement", "UnaryExpression", "SpreadElement", "AwaitExpression"):
            self.visit(node.argument, scope)
        elif t in ("ExpressionStatement", "ChainExpression"):
            self.visit(node.expression, scope)

    def resolve(self):
        for node, scope, write in self.refs:
            at = scope
            while at is not None and node.name not in at.vars:
                at = at.parent
            node.var = var = at.vars[node.name] if at is not None else None
            if var is None:
                if write:
                    raise PageError(f"{node.name} is written but never declared, line {self.line(node.pos)}")
                continue
            if at is not self.root and scope.func is not at.func:
                var.captured = True
            if write:
                var.changed = True
                var.values.append(write if write is not True else None)
        for scope in self.scopes:
            for var in scope.vars.values():
                if var.captured:
                    var.slot = scope.slots
                    scope.slots += 1

    # ---- which local variables always hold a number ----
    def infer(self):
        left = [v for v in self.candidates if not v.captured and v.scope is not self.root]
        for v in left:
            v.numeric = True
        while True:
            wrong = [v for v in left if not all(x is not None and self.number_value(x) for x in v.values)]
            if not wrong:
                return
            for v in wrong:
                v.numeric = False
            left = [v for v in left if v.numeric]

    def number_value(self, node):
        if node.type == "AssignmentExpression":
            return node.operator in ("-=", "*=", "/=", "%=", "**=", "|=", "&=", "^=", "<<=", ">>=", ">>>=") or node.operator in ("=", "+=") and self.kind(node.right) == "n"
        return node.type == "UpdateExpression" or self.kind(node) == "n"

    def kind(self, node):
        """n for a number, b for true or false, v for anything."""
        t = node.type
        if t == "Literal":
            return "b" if isinstance(node.value, bool) else "n" if isinstance(node.value, float) else "v"
        if t == "Identifier":
            var = getattr(node, "var", None)
            return "n" if var is not None and var.numeric or var is None and node.name in ("NaN", "Infinity") else "v"
        if t == "UnaryExpression":
            return "b" if node.operator in ("!", "delete") else "n" if node.operator in ("-", "+", "~") else "v"
        if t == "UpdateExpression":
            return "n"
        if t == "BinaryExpression":
            if node.operator == "+":
                return "n" if self.kind(node.left) == "n" and self.kind(node.right) == "n" else "v"
            return "n" if node.operator in NUMBER_OPS else "b"
        if t == "LogicalExpression":
            a, b = self.kind(node.left), self.kind(node.right)
            return "b" if a == b == "b" and node.operator != "??" else a if node.operator == "??" and a != "v" else "v"
        if t == "ConditionalExpression":
            a, b = self.kind(node.consequent), self.kind(node.alternate)
            return a if a == b else "v"
        if t == "MemberExpression":
            return "n" if node.prop == "length" and not node.optional or self.space(node.object) == "Math" else "v"
        if t == "AssignmentExpression":
            return "n" if node.left.type == "Identifier" and node.left.var is not None and node.left.var.numeric else "v"
        if t == "CallExpression":
            c = node.callee
            if c.type == "Identifier" and getattr(c, "var", 0) is None:
                return "n" if c.name == "Number" else "b" if c.name == "Boolean" else "v"
            if c.type == "MemberExpression":
                space = self.space(c.object)
                if space == "Math" or space in ("Date", "performance") and c.prop == "now":
                    return "n"
                if space == "Number" and c.prop.startswith("is") or space == "Array" and c.prop == "isArray" or space == "Object" and c.prop == "is":
                    return "b"
        return "v"

    @staticmethod
    def space(node):
        return node.name if node.type == "Identifier" and getattr(node, "var", 0) is None and node.name in NAMESPACES else None

    # ---- tables of the generated code ----
    def atom(self, text):
        if re.fullmatch(r"[A-Za-z_$][\w$]{0,40}", text):
            self.atoms.setdefault(text, len(self.atoms))
            return "A." + clean(text)
        return f"K[{self.texts.setdefault(text, len(self.texts))}]"

    def template(self, texts):
        self.templates.append([self.atom(t) for t in texts])
        return f"Tpl({len(self.templates) - 1})"

    def direct(self, var):
        """The C++ function behind a name that always means the same function."""
        while var is not None and not var.changed and var.scope is self.root and var.init is not None:
            if var.init.type in ("FunctionDeclaration", "ArrowFunctionExpression", "FunctionExpression"):
                return self.cpp_name(var.init, var.name)
            if var.init.type != "Identifier":
                return None
            var = var.init.var
        return None

    def cpp_name(self, node, name=None):
        func = node.func
        if not func.cpp:
            if name is not None and name in self.natives:
                func.cpp = "N_" + clean(name)[:-1]
                return func.cpp
            base = "F_" + (clean(name or func.label or "fn")[:-1])
            n = self.names[base] = self.names.get(base, 0) + 1
            func.cpp = base if n == 1 and name is not None else f"{base}_{n}"
            if func.cpp in self.names and n > 1:
                func.cpp += "x"
        return func.cpp


class Body:
    """Writes the statements of one function."""

    def __init__(self, page, node, outer_env, functions):
        self.page, self.node, self.functions = page, node, functions
        self.func = node.func if node is not None else None
        self.env, self.outer = None, outer_env
        self.lines, self.depth, self.temps, self.numbers, self.flags, self.unique, self.paths = [], 1, 0, 0, 0, 0, 0
        self.env_names = {}

    # ---- writing ----
    def say(self, text):
        self.lines.append("\t" * self.depth + text)

    def temp(self):
        self.temps += 1
        return f"T{self.temps}"

    def fresh(self):
        self.unique += 1
        return f"Q{self.unique}"

    def fail(self, message, node):
        raise PageError(f"{message}, line {self.page.line(node.pos)}: {self.page.src[node.pos:node.pos + 80]!r}")

    # ---- variables ----
    def ref(self, var):
        if var.scope is self.page.root:
            return "P->" + var.cpp
        if not var.captured:
            return var.cpp
        name = self.env_names.get(var.scope)
        if name is None:
            at = self.outer.index(var.scope)
            self.paths = max(self.paths, at + 1)
            name = f"P{at}"
        return f"{name}->V[{var.slot}]"

    def env_now(self):
        if self.env is not None:
            return self.env
        if self.outer:
            self.paths = max(self.paths, 1)
            return "P0"
        return "nullptr"

    def open_env(self, scope):
        """A heap frame for the variables that inner functions keep."""
        if not scope.slots:
            return None
        name = f"E{scope.id}"
        self.say(f"FEnvPtr {name} = NewEnv({self.env_now()}, {scope.slots});")
        before, self.env = self.env, name
        self.env_names[scope] = name
        return (before,)

    def close_env(self, state):
        if state is not None:
            self.env = state[0]

    def chain(self, scope):
        """All frames around a function that is made here, the innermost first."""
        out = []
        while scope is not None:
            if scope.slots and scope is not self.page.root:
                out.append(scope)
            scope = scope.parent
        return out

    # ---- order of evaluation ----
    def pure(self, node):
        if node is None:
            return True
        t = node.type
        if t in ("Literal", "Identifier", "ArrowFunctionExpression", "FunctionExpression", "RegExp"):
            return True
        if t == "MemberExpression":
            return self.pure(node.object) and self.pure(node.index)
        if t in ("UnaryExpression", "SpreadElement"):
            return getattr(node, "operator", "") != "delete" and self.pure(node.argument)
        if t in ("BinaryExpression", "LogicalExpression"):
            return self.pure(node.left) and self.pure(node.right)
        if t == "ConditionalExpression":
            return self.pure(node.test) and self.pure(node.consequent) and self.pure(node.alternate)
        if t == "TemplateLiteral":
            return all(map(self.pure, node.expressions))
        if t == "ArrayExpression":
            return all(map(self.pure, node.elements))
        if t == "ObjectExpression":
            return all(self.pure(p.argument) if p.type == "SpreadElement" else self.pure(p.computed) and self.pure(p.value) for p in node.properties)
        if t == "ChainExpression":
            return self.pure(node.expression)
        return False

    def stable(self, node):
        """Does the value stay the same whatever happens in between?"""
        return node.type in ("Literal", "ArrowFunctionExpression", "FunctionExpression") or node.type == "Identifier" and (node.var is None or not node.var.changed)

    def ordered(self, parts):
        """parts: (node, writer). Returns assignments that go first, and the code of each part."""
        first, codes = [], []
        for i, (node, write) in enumerate(parts):
            code = write(node)
            if any(not self.pure(later) for later, _ in parts[i + 1:]) and not self.stable(node):
                if write == self.num:
                    self.numbers += 1
                    name = f"D{self.numbers}"
                elif write == self.cond:
                    self.flags += 1
                    name = f"B{self.flags}"
                else:
                    name = self.temp()
                first.append(f"{name} = {code}, ")
                code = name
            codes.append(code)
        return "".join(first), codes

    # ---- expressions ----
    def emit(self, node):
        return getattr(self, "e_" + node.type)(node)

    def val(self, node):
        code, kind = self.emit(node)
        return code if kind == "v" else f"FVal({code})"

    def num(self, node):
        code, kind = self.emit(node)
        return code if kind == "n" else f"Num({code})" if kind == "v" else f"double({code})"

    def cond(self, node):
        t = node.type
        if t == "LogicalExpression" and node.operator != "??":
            return f"({self.cond(node.left)} {node.operator} {self.cond(node.right)})"
        if t == "UnaryExpression" and node.operator == "!":
            return "!" + self.cond(node.argument)
        if t == "ConditionalExpression":
            return f"({self.cond(node.test)} ? {self.cond(node.consequent)} : {self.cond(node.alternate)})"
        code, kind = self.emit(node)
        return code if kind == "b" else f"Truthy({code})"

    def e_Literal(self, node):
        v = node.value
        if isinstance(v, str):
            return f"V({self.page.atom(v)})", "v"
        if v is None:
            return "Null", "v"
        if isinstance(v, bool):
            return "true" if v else "false", "b"
        return (f"{int(v)}." if v == int(v) and abs(v) < 1e15 else repr(v)), "n"

    def e_RegExp(self, node):
        key = (node.pattern, node.flags)
        return f"Rx({self.page.regexes.setdefault(key, len(self.page.regexes))})", "v"

    def e_Identifier(self, node):
        var = node.var
        if var is not None:
            if var.kind == "self" and not var.captured:
                return "FVal(C.Self)", "v"
            return self.ref(var), "n" if var.numeric else "v"
        name = node.name
        if name == "undefined":
            return "FVal()", "v"
        if name in ("NaN", "Infinity"):
            return {"NaN": "NotANumber", "Infinity": "Endless"}[name], "n"
        if name in NAMESPACES and name not in ("String", "Number"):
            self.fail("A namespace is used as a value", node)
        if name in ("innerWidth", "innerHeight"):
            self.page.free.setdefault("window", len(self.page.free))
            return f"Get(W.window_, {self.page.atom(name)})", "v"
        if name not in self.page.hosts:
            self.fail(f"The window has no {name}", node)
        self.page.free.setdefault(name, len(self.page.free))
        return f"W.{clean(name)}", "v"

    def e_TemplateLiteral(self, node):
        parts = []
        for i, text in enumerate(node.texts):
            if text:
                parts.append(f"V({self.page.atom(text)})")
            if i < len(node.expressions):
                parts.append(self.val(node.expressions[i]))
        if node.expressions:
            self.page.free.setdefault("window", len(self.page.free))
        return f"Cat({{{', '.join(parts)}}})", "v"

    def e_TaggedTemplateExpression(self, node):
        args = [self.page.template(node.quasi.texts)] + [self.val(e) for e in node.quasi.expressions]
        direct = self.page.direct(node.tag.var) if node.tag.type == "Identifier" else None
        if not direct:
            self.fail("Unknown template tag", node)
        return f"Do({direct}, {{{', '.join(args)}}})", "v"

    def e_ArrowFunctionExpression(self, node):
        page = self.page
        body = Body(page, node, self.chain(node.scope.parent), self.functions)
        name = page.cpp_name(node, getattr(node, "global_name", None))
        if not name.startswith("N_"):
            body.function(name)
        return f"Fn({name}, {self.env_now()})", "v"

    e_FunctionExpression = e_ArrowFunctionExpression

    def e_ArrayExpression(self, node):
        if not node.elements:
            return "NewArr()", "v"
        if any(e is not None and e.type == "SpreadElement" for e in node.elements):
            return "FArrB()" + "".join(f".Spread({self.val(e.argument)})" if e.type == "SpreadElement" else f".Add({self.val(e)})" for e in node.elements) + ".End()", "v"
        return f"Arr({{{', '.join('FVal()' if e is None else self.val(e) for e in node.elements)}}})", "v"

    def e_ObjectExpression(self, node):
        if not node.properties:
            return "NewObj()", "v"
        if any(p.type == "SpreadElement" or p.computed for p in node.properties):
            out = "FObjB()"
            for p in node.properties:
                if p.type == "SpreadElement":
                    out += f".Spread({self.val(p.argument)})"
                elif p.computed:
                    out += f".SetAt({self.val(p.computed)}, {self.val(p.value)})"
                else:
                    out += f".Set({self.page.atom(p.key)}, {self.val(p.value)})"
            return out + ".End()", "v"
        return f"Obj({{{', '.join('{' + self.page.atom(p.key) + ', ' + self.val(p.value) + '}' for p in node.properties)}}})", "v"

    def e_UnaryExpression(self, node):
        op = node.operator
        if op == "!":
            return "!" + self.cond(node.argument), "b"
        if op == "-":
            return f"(-{self.num(node.argument)})", "n"
        if op == "+":
            return self.num(node.argument), "n"
        if op == "~":
            return f"double(~I32({self.num(node.argument)}))", "n"
        if op == "typeof":
            return f"TypeOf({self.val(node.argument)})", "v"
        if op == "delete":
            target = node.argument
            if target.type == "ChainExpression":
                target, name = target.expression, self.temp()
                if target.type != "MemberExpression" or not target.optional or target.object.type == "ChainExpression":
                    self.fail("Unknown target of delete", node)
                return f"({name} = {self.val(target.object)}, IsNil({name}) || Del({name}, {self.val(target.index) if target.index else self.page.atom(target.prop)}))", "b"
            first, (o, *k) = self.ordered([(target.object, self.val)] + ([(target.index, self.val)] if target.index else []))
            return f"({first}Del({o}, {k[0] if k else self.page.atom(target.prop)}))", "b"
        return f"({self.val(node.argument)}, FVal())", "v"

    def e_UpdateExpression(self, node):
        step = "1" if node.operator == "++" else "-1"
        target = node.argument
        if target.type == "Identifier":
            name = self.ref(target.var)
            if target.var.numeric:
                return (f"({node.operator}{name})" if node.prefix else f"({name}{node.operator})"), "n"
            return f"Step({name}, {step}, {str(node.prefix).lower()})", "n"
        first, (o, *k) = self.ordered([(target.object, self.val)] + ([(target.index, self.val)] if target.index else []))
        return f"({first}StepAt({o}, {k[0] if k else self.page.atom(target.prop)}, {step}, {str(node.prefix).lower()}))", "n"

    def e_BinaryExpression(self, node):
        op, a, b, page = node.operator, node.left, node.right, self.page
        ka, kb = page.kind(a), page.kind(b)
        if op in ("===", "!==", "==", "!="):
            no = "!" if op[0] == "!" else ""
            for x, y in ((a, b), (b, a)):
                if y.type == "Literal" and y.value is None:
                    return f"{no}{'IsNull' if len(op) == 3 else 'IsNil'}({self.val(x)})", "b"
                if y.type == "Identifier" and y.var is None and y.name == "undefined":
                    return f"{no}{'IsUndef' if len(op) == 3 else 'IsNil'}({self.val(x)})", "b"
            if ka == kb and ka != "v":
                write = self.num if ka == "n" else self.cond
                first, (x, y) = self.ordered([(a, write), (b, write)])
                return f"({first}{x} {'!=' if no else '=='} {y})", "b"
            for x, y in ((a, b), (b, a)):
                if y.type == "Literal" and isinstance(y.value, str):
                    if x.type == "UnaryExpression" and x.operator == "typeof":
                        return f"{no}IsType({self.val(x.argument)}, {page.atom(y.value)})", "b"
                    return f"{no}Is({self.val(x)}, {page.atom(y.value)})", "b"
            first, (x, y) = self.ordered([(a, self.val), (b, self.val)])
            return f"({first}{no}{'Same' if len(op) == 3 else 'Loose'}({x}, {y}))", "b"
        if op in COMPARE:
            if ka == kb == "n":
                first, (x, y) = self.ordered([(a, self.num), (b, self.num)])
                return f"({first}{x} {op} {y})", "b"
            first, (x, y) = self.ordered([(a, self.num if ka == "n" else self.val), (b, self.num if kb == "n" else self.val)])
            return f"({first}{COMPARE[op]}({x}, {y}))", "b"
        if op == "in":
            first, (x, y) = self.ordered([(a, self.val), (b, self.val)])
            return f"({first}Has({y}, {x}))", "b"
        if op == "instanceof":
            if b.type != "Identifier" or b.var is not None:
                self.fail("Unknown type", node)
            return f"IsA({self.val(a)}, {page.atom(b.name)})", "b"
        if op == "+":
            if ka == kb == "n":
                first, (x, y) = self.ordered([(a, self.num), (b, self.num)])
                return f"({first}{x} + {y})", "n"
            first, (x, y) = self.ordered([(a, self.val), (b, self.val)])
            return f"({first}Add({x}, {y}))", "v"
        first, (x, y) = self.ordered([(a, self.num), (b, self.num)])
        code = {"%": f"Mod({x}, {y})", "**": f"FMath::Pow({x}, {y})", "|": f"double(I32({x}) | I32({y}))", "&": f"double(I32({x}) & I32({y}))", "^": f"double(I32({x}) ^ I32({y}))",
                "<<": f"double(int32(uint32(I32({x})) << (I32({y}) & 31)))", ">>": f"double(I32({x}) >> (I32({y}) & 31))", ">>>": f"double(uint32(I32({x})) >> (I32({y}) & 31))"}.get(op, f"{x} {op} {y}")
        return f"({first}{code})", "n"

    def e_LogicalExpression(self, node):
        op, a, b = node.operator, node.left, node.right
        ka, kb = self.page.kind(a), self.page.kind(b)
        if op == "??":
            if ka != "v":
                return self.emit(a)
            code = self.val(a)
            if a.type != "Identifier":
                name = self.temp()
                return f"({name} = {code}, IsNil({name}) ? {self.val(b)} : {name})", "v"
            return f"(IsNil({code}) ? {self.val(b)} : {code})", "v"
        if ka == kb == "b":
            return f"({self.cond(a)} {op} {self.cond(b)})", "b"
        if ka == "b":
            return (f"({self.cond(a)} ? {self.val(b)} : FVal(false))" if op == "&&" else f"({self.cond(a)} ? FVal(true) : {self.val(b)})"), "v"
        code = self.val(a)
        if a.type != "Identifier" or a.var is None or a.var.numeric:
            name = self.temp()
            start, code = f"{name} = {code}, ", name
        else:
            start = ""
        return (f"({start}Truthy({code}) ? {self.val(b)} : {code})" if op == "&&" else f"({start}Truthy({code}) ? {code} : {self.val(b)})"), "v"

    def e_ConditionalExpression(self, node):
        kind = self.page.kind(node)
        write = {"n": self.num, "b": self.cond, "v": self.val}[kind]
        return f"({self.cond(node.test)} ? {write(node.consequent)} : {write(node.alternate)})", kind

    def e_SequenceExpression(self, node):
        return f"({', '.join('void(' + self.emit(e)[0] + ')' for e in node.expressions[:-1])}, {self.val(node.expressions[-1])})", "v"

    def e_AwaitExpression(self, node):
        return f"Await({self.val(node.argument)})", "v"

    def e_SpreadElement(self, node):
        self.fail("Nothing to spread into", node)

    def e_MemberExpression(self, node):
        page = self.page
        if page.space(node.object):
            if node.object.name == "Math" and node.prop == "PI":
                return "UE_DOUBLE_PI", "n"
            return f"FunctionOf({page.atom(node.object.name)}, {page.atom(node.prop)})", "v"
        if node.index is None:
            return (f"LenN({self.val(node.object)})", "n") if node.prop == "length" else (f"Get({self.val(node.object)}, {page.atom(node.prop)})", "v")
        first, (o, k) = self.ordered([(node.object, self.val), (node.index, self.num if page.kind(node.index) == "n" else self.val)])
        return f"({first}GetAt({o}, {k}))" if first else f"GetAt({o}, {k})", "v"

    # ---- calls ----
    def args(self, items):
        if any(a.type == "SpreadElement" for a in items):
            return "FArrB()" + "".join(f".Spread({self.val(a.argument)})" if a.type == "SpreadElement" else f".Add({self.val(a)})" for a in items) + ".List()"
        return "{" + ", ".join(map(self.val, items)) + "}"

    def e_CallExpression(self, node):
        c, page, items = node.callee, self.page, node.arguments
        if c.type == "Identifier":
            if c.var is None:
                if c.name in ("Number", "Boolean", "String"):
                    if len(items) != 1:
                        self.fail("Expected one argument", node)
                    return {"Number": (f"ToNumber({self.val(items[0])})", "n"), "Boolean": (self.cond(items[0]), "b"), "String": (f"ToText({self.val(items[0])})", "v")}[c.name]
                if c.name == "Error":
                    return f"NewError({self.val(items[0])})", "v"
            else:
                direct = page.direct(c.var)
                if direct:
                    return f"Do({direct}, {self.args(items)})", "v"
            return f"Call({self.val(c)}, {self.args(items)})", "v"
        if c.type == "MemberExpression":
            space = page.space(c.object)
            if space:
                return self.namespace(space, c.prop, items, node)
            method = page.atom(c.prop) if c.index is None else None
            if method is None:
                first, (o, k) = self.ordered([(c.object, self.val), (c.index, self.val)])
                return f"({first}Call(GetAt({o}, {k}), {self.args(items)}))", "v"
            code = self.val(c.object)
            if not self.stable(c.object) and not all(map(self.pure, items)):
                name = self.temp()
                return f"({name} = {code}, Send({name}, {method}, {self.args(items)}))", "v"
            return f"Send({code}, {method}, {self.args(items)})", "v"
        return f"Call({self.val(c)}, {self.args(items)})", "v"

    def namespace(self, space, prop, items, node):
        spread = any(a.type == "SpreadElement" for a in items)
        if space == "Math":
            if prop in ("max", "min", "hypot"):
                name = {"max": "JsMax", "min": "JsMin", "hypot": "JsHypot"}[prop]
                if spread:
                    return f"{name}Of({self.args(items)})", "n"
                return f"{name}({{{', '.join(map(self.num, items))}}})", "n"
            if prop == "imul":
                first, (a, b) = self.ordered([(items[0], self.num), (items[1], self.num)])
                return f"({first}double(int32(uint32(I32({a})) * uint32(I32({b})))))", "n"
            if prop == "random":
                return "RandomNow()", "n"
            if prop == "pow":
                return f"FMath::Pow({self.num(items[0])}, {self.num(items[1])})", "n"
            if prop not in MATH:
                self.fail("Unknown function of Math", node)
            return MATH[prop].format(self.num(items[0])), "n"
        simple = {("Date", "now"): ("DateNow()", "n"), ("performance", "now"): ("PerformanceNow()", "n")}.get((space, prop))
        if simple:
            return simple
        if (space, prop) == ("String", "fromCharCode"):
            return f"TextOfCodes({self.args(items)})", "v"
        if (space, prop) == ("Object", "assign"):
            return f"AssignAll({self.args(items)})", "v"
        if spread:
            self.fail("Cannot spread into this call", node)
        a = [self.val(x) for x in items]
        table = {("Object", "keys"): "Keys", ("Object", "values"): "Values", ("Object", "entries"): "Entries", ("Object", "fromEntries"): "FromEntries", ("Object", "is"): "SameValue",
                 ("Object", "freeze"): "Freeze", ("Array", "isArray"): "IsArr", ("Array", "from"): "ArrayFrom", ("Number", "isFinite"): "IsFinite", ("Number", "isNaN"): "IsNaN", ("Number", "isInteger"): "IsInteger",
                 ("Number", "isSafeInteger"): "IsSafeInteger", ("JSON", "parse"): "JsonParse", ("JSON", "stringify"): "JsonText", ("console", "error"): "LogError", ("console", "log"): "LogLine",
                 ("Promise", "all"): "AwaitAll"}
        name = table.get((space, prop))
        if not name:
            self.fail(f"Unknown function {space}.{prop}", node)
        kind = "b" if name in ("SameValue", "IsArr", "IsFinite", "IsNaN", "IsInteger", "IsSafeInteger") else "v"
        return f"{name}({{{', '.join(a)}}})" if name in ("LogError", "LogLine") else f"{name}({', '.join(a)})", kind

    def e_NewExpression(self, node):
        c = node.callee
        if c.type != "Identifier" or c.var is not None:  # what the host makes, such as new D.SQL.Database(bytes)
            return f"Call({self.val(c)}, {self.args(node.arguments)})", "v"
        if c.name in ("Map", "Set", "WeakMap", "WeakSet") and len(node.arguments) < 2:
            return f"New{c.name}({self.val(node.arguments[0]) if node.arguments else 'FVal()'})", "v"
        if c.name not in self.page.classes:
            self.fail("The window cannot make this", node)
        return f"New({self.page.atom(c.name)}, {self.args(node.arguments)})", "v"

    def e_ChainExpression(self, node):
        """a?.b.c(d): the first missing link ends the whole chain."""
        guards = []

        def hold(code):
            name = self.temp()
            guards.append((name, code, f"IsNil({name})"))
            return name

        def link(n):
            if n.type == "MemberExpression":
                if self.page.space(n.object):
                    self.fail("Not in a chain", n)
                o = link(n.object)
                if n.optional:
                    o = hold(o)
                if n.index is None:
                    return f"FVal(LenN({o}))" if n.prop == "length" else f"Get({o}, {self.page.atom(n.prop)})"
                if not self.pure(n.index) and not n.optional and not self.stable(n.object):
                    name = self.temp()
                    guards.append((name, o, None))
                    o = name
                return f"GetAt({o}, {self.val(n.index)})"
            if n.type == "CallExpression":
                c = n.callee
                if c.type == "MemberExpression" and not self.page.space(c.object):
                    o = link(c.object)
                    if c.optional:
                        o = hold(o)
                    elif not self.stable(c.object) and not all(map(self.pure, n.arguments)):
                        name = self.temp()
                        guards.append((name, o, None))
                        o = name
                    if c.index is not None:
                        f = f"GetAt({o}, {self.val(c.index)})"
                        if n.optional:
                            f = hold(f)
                        return f"Call({f}, {self.args(n.arguments)})"
                    method = self.page.atom(c.prop)
                    if n.optional:
                        if not c.optional:
                            name = self.temp()
                            guards.append((name, o, f"!CanSend({name}, {method})"))
                            o = name
                        else:
                            guards.append((None, None, f"!CanSend({o}, {method})"))
                    return f"Send({o}, {method}, {self.args(n.arguments)})"
                if not n.optional and (c.type == "Identifier" or c.type == "MemberExpression"):
                    return self.val(n)
                f = link(c)
                if n.optional:
                    f = hold(f)
                return f"Call({f}, {self.args(n.arguments)})"
            return self.val(n)

        code = link(node.expression)
        for name, value, test in reversed(guards):
            step = f"{name} = {value}, " if name else ""
            code = f"({step}{test} ? FVal() : {code})" if test else f"({step}{code})"
        return code, "v"

    # ---- assignments ----
    def e_AssignmentExpression(self, node):
        op, target, right, page = node.operator, node.left, node.right, self.page
        if target.type in ("ArrayPattern", "ObjectPattern"):
            name = self.temp()
            parts = [f"{name} = {self.val(right)}"]
            if target.type == "ArrayPattern":
                parts.append(f"{name} = AsList({name})")
                for i, x in enumerate(target.elements):
                    parts.append(self.store(x, f"ItemAt({name}, {i})"))
            else:
                for p in target.properties:
                    parts.append(self.store(p.value, f"Get({name}, {page.atom(p.key)})"))
            return f"({', '.join(parts)}, {name})", "v"
        if target.type == "Identifier":
            var = target.var
            name = self.ref(var)
            if var.numeric:
                if op == "=":
                    return f"({name} = {self.num(right)})", "n"
                if op in ("+=", "-=", "*=", "/="):
                    return f"({name} {op} {self.num(right)})", "n"
                fake = type(node)("BinaryExpression", node.pos, operator=op[:-1], left=target, right=right)
                return f"({name} = {self.e_BinaryExpression(fake)[0]})", "n"
            if op == "=":
                return f"({name} = {self.val(right)})", "v"
            if op in ("||=", "&&=", "??="):
                test = {"||=": f"Truthy({name}) ? {name} : ({name} = {{}})", "&&=": f"Truthy({name}) ? ({name} = {{}}) : {name}", "??=": f"IsNil({name}) ? ({name} = {{}}) : {name}"}[op]
                return "(" + test.replace("{}", self.val(right)) + ")", "v"
            fake = type(node)("BinaryExpression", node.pos, operator=op[:-1], left=target, right=right)
            code, kind = self.e_BinaryExpression(fake)
            return f"({name} = {code if kind == 'v' else 'FVal(' + code + ')'})", "v"
        if op == "=":
            parts = [(target.object, self.val)] + ([(target.index, self.val)] if target.index else []) + [(right, self.val)]
            first, (o, *k, v) = self.ordered(parts)
            code = f"Put({o}, {k[0] if k else page.atom(target.prop)}, {v})"
            return f"({first}{code})" if first else code, "v"
        o, k = self.temp(), None
        start = f"{o} = {self.val(target.object)}, "
        if target.index is None:
            key = page.atom(target.prop)
        else:
            key = self.temp()
            start += f"{key} = {self.val(target.index)}, "
        old = self.temp()
        start += f"{old} = Get({o}, {key}), "
        if op in ("||=", "&&=", "??="):
            put = f"Put({o}, {key}, {self.val(right)})"
            return f"({start}{ {'||=': f'Truthy({old}) ? {old} : {put}', '&&=': f'Truthy({old}) ? {put} : {old}', '??=': f'IsNil({old}) ? {put} : {old}'}[op] })", "v"
        if op == "+=":
            return f"({start}Put({o}, {key}, Add({old}, {self.val(right)})))", "v"
        r = self.num(right)
        code = {"-=": f"Num({old}) - {r}", "*=": f"Num({old}) * {r}", "/=": f"Num({old}) / {r}", "%=": f"Mod(Num({old}), {r})"}.get(op)
        if code is None:
            self.fail("Unknown assignment", node)
        return f"({start}Put({o}, {key}, FVal({code})))", "v"

    def store(self, target, code):
        """One element of a pattern that writes to something that exists."""
        if target.type == "Identifier":
            return f"{self.ref(target.var)} = {code}"
        if target.type == "MemberExpression":
            return f"Put({self.val(target.object)}, {self.val(target.index) if target.index else self.page.atom(target.prop)}, {code})"
        self.fail("Unknown target", target)

    def bind(self, target, code):
        """Declares the names of a pattern."""
        t = target.type
        if t == "Identifier":
            var = target.var
            if var.captured or var.scope is self.page.root:
                self.say(f"{self.ref(var)} = {code};")
            else:
                self.say(f"FVal {var.cpp} = {code};")
        elif t == "AssignmentPattern":
            left = target.left
            if left.type == "Identifier":
                self.bind(left, code)
                name = self.ref(left.var)
                self.say(f"if (IsUndef({name})) {name} = {self.val(target.right)};")
            else:
                name = self.fresh()
                self.say(f"FVal {name} = {code};")
                self.say(f"if (IsUndef({name})) {name} = {self.val(target.right)};")
                self.bind(left, name)
        elif t == "ObjectPattern":
            name = code
            if not re.fullmatch(r"Q\d+", code):
                name = self.fresh()
                self.say(f"const FVal {name} = {code};")
            keys = []
            for p in target.properties:
                if p.type == "RestElement":
                    self.bind(p.argument, f"Omit({name}, {{{', '.join(keys)}}})")
                elif p.computed:
                    self.bind(p.value, f"GetAt({name}, {self.val(p.computed)})")
                else:
                    keys.append(self.page.atom(p.key))
                    self.bind(p.value, f"Get({name}, {keys[-1]})")
        elif t == "ArrayPattern":
            name = self.fresh()
            self.say(f"const FVal {name} = AsList({code});")
            for i, x in enumerate(target.elements):
                if x is not None:
                    self.bind(x.argument, f"Slice({name}, {i})") if x.type == "RestElement" else self.bind(x, f"ItemAt({name}, {i})")
        else:
            self.fail("Unknown pattern", target)

    # ---- statements ----
    def statement(self, node):
        getattr(self, "s_" + node.type)(node)

    def braces(self, node):
        """A statement in its own block."""
        self.say("{")
        self.depth += 1
        if node.type == "BlockStatement":
            state = self.open_env(node.scope)
            self.body(node.body)
            self.close_env(state)
        else:
            self.statement(node)
        self.depth -= 1
        self.say("}")

    def body(self, statements):
        for s in statements:
            if s.type == "FunctionDeclaration":
                code = self.e_ArrowFunctionExpression(s)[0]
                var = s.var
                self.say(f"{self.ref(var)} = {code};" if var.captured else f"FVal {var.cpp} = {code};")
        for s in statements:
            if s.type != "FunctionDeclaration":
                self.statement(s)

    def s_BlockStatement(self, node):
        self.braces(node)

    def s_EmptyStatement(self, node):
        pass

    def s_ExpressionStatement(self, node):
        self.say(self.emit(node.expression)[0] + ";")

    def s_VariableDeclaration(self, node):
        for d in node.declarations:
            target = d.id
            if target.type != "Identifier":
                name = self.fresh()
                self.say(f"const FVal {name} = {self.val(d.init)};")
                self.bind(target, name)
                continue
            var = target.var
            if var.numeric:
                self.say(f"double {var.cpp} = {self.num(d.init)};")
            elif d.init is None:
                self.say(f"{self.ref(var)} = FVal();" if var.captured else f"FVal {var.cpp};")
            else:
                self.bind(target, self.val(d.init))

    def s_IfStatement(self, node):
        self.say(f"if ({self.cond(node.test)})")
        self.braces(node.consequent)
        if node.alternate is not None:
            self.say("else")
            self.braces(node.alternate)

    def s_WhileStatement(self, node):
        self.say(f"while ({self.cond(node.test)})")
        self.braces(node.body)

    def s_ForStatement(self, node):
        self.say("{")
        self.depth += 1
        state = self.open_env(node.scope)
        if node.init is not None:
            self.statement(node.init) if node.init.type == "VariableDeclaration" else self.say(self.emit(node.init)[0] + ";")
        steps = []
        if state is not None:  # each turn has its own variables, as the functions made in it may keep them
            steps.append(f"{self.env} = CopyEnv({self.env})")
        if node.update is not None:
            steps.append(f"void({self.emit(node.update)[0]})")
        self.say(f"for (; {self.cond(node.test) if node.test is not None else ''}; {', '.join(steps)})")
        self.braces(node.body)
        self.close_env(state)
        self.depth -= 1
        self.say("}")

    def loop(self, node, iterator):
        name = self.fresh()
        self.say(f"for ({iterator} {name}({self.val(node.right)}); {name}.Next();)")
        self.say("{")
        self.depth += 1
        state = self.open_env(node.scope)
        self.bind(node.left, f"{name}.Value")
        if node.body.type == "BlockStatement" and not node.body.scope.slots and not set(node.body.scope.vars) & set(node.scope.vars):
            self.body(node.body.body)
        else:
            self.braces(node.body)
        self.close_env(state)
        self.depth -= 1
        self.say("}")

    def s_ForOfStatement(self, node):
        self.loop(node, "FIter")

    def s_ForInStatement(self, node):
        self.loop(node, "FKeyIter")

    def s_ReturnStatement(self, node):
        self.say(f"return {self.val(node.argument)};" if node.argument is not None else "return FVal();")

    def s_BreakStatement(self, node):
        self.say("break;")

    def s_ContinueStatement(self, node):
        self.say("continue;")

    def s_ThrowStatement(self, node):
        self.say(f"Throw({self.val(node.argument)});")

    def s_TryStatement(self, node):
        if node.finalizer is not None:
            self.say("{")
            self.depth += 1
            self.say(f"FFinally {self.fresh()}([&]()")
            self.braces(node.finalizer)
            self.lines[-1] += ");"
        if node.handler is not None:
            self.say("try")
            self.braces(node.block)
            name = self.fresh()
            self.say(f"catch (const FThrow& {name})")
            self.say("{")
            self.depth += 1
            state = self.open_env(node.scope)
            if node.param is not None:
                self.bind(node.param, f"{name}.Value")
            else:
                self.say(f"(void){name};")
            self.braces(node.handler)
            self.close_env(state)
            self.depth -= 1
            self.say("}")
        else:
            self.braces(node.block)
        if node.finalizer is not None:
            self.depth -= 1
            self.say("}")

    def s_SwitchStatement(self, node):
        name = self.fresh()
        self.say("{")
        self.depth += 1
        self.say(f"const FVal {name} = {self.val(node.discriminant)};")
        tests = [f"Same({name}, {self.val(c.test)}) ? {i} : " for i, c in enumerate(node.cases) if c.test is not None]
        other = next((i for i, c in enumerate(node.cases) if c.test is None), -1)
        self.say(f"switch ({''.join(tests)}{other})")
        self.say("{")
        for i, c in enumerate(node.cases):
            self.say(f"case {i}:")
            if c.consequent:
                self.say("{")
                self.depth += 1
                state = self.open_env(c.scope)
                self.body(c.consequent)
                self.close_env(state)
                self.depth -= 1
                self.say("}")
                self.say("[[fallthrough]];" if i + 1 < len(node.cases) and c.consequent[-1].type not in ("BreakStatement", "ReturnStatement", "ThrowStatement", "ContinueStatement") else "break;")
        self.say("}")
        self.depth -= 1
        self.say("}")

    # ---- the function around it ----
    def function(self, name):
        node = self.node
        state = self.open_env(node.scope)
        if node.self_var is not None and node.self_var.captured:
            self.say(f"{self.ref(node.self_var)} = FVal(C.Self);")
        for i, p in enumerate(node.params):
            if p.type == "RestElement":
                self.bind(p.argument, f"Rest(C, {i})")
            elif p.type == "Identifier" and not p.var.captured and not p.var.changed:
                self.say(f"const FVal& {p.var.cpp} = C[{i}];")
            else:
                self.bind(p, f"C[{i}]")
        if node.body.type == "BlockStatement":
            self.body(node.body.body)
            if not node.body.body or node.body.body[-1].type != "ReturnStatement":
                self.say("return FVal();")
        else:
            self.say(f"return {self.val(node.body)};")
        self.close_env(state)
        head = [f"/* {node.func.label or 'function'}, line {node.func.line} */" if node.func.label else f"/* line {node.func.line} */",
                f"{'' if name in self.page.exported else 'static '}FVal {name}(const FCall& C)", "{"]
        self.functions.append("\n".join(head + self.prologue() + self.lines + ["}", ""]))

    def prologue(self):
        out = []
        for i in range(self.paths):
            out.append(f"\tFEnv* const P{i} = {'C.Env' if i == 0 else f'P{i - 1}->Up'};")
        if self.temps:
            out.append("\tFVal " + ", ".join(f"T{i + 1}" for i in range(self.temps)) + ";")
        if self.numbers:
            out.append("\tdouble " + ", ".join(f"D{i + 1} = 0" for i in range(self.numbers)) + ";")
        if self.flags:
            out.append("\tbool " + ", ".join(f"B{i + 1} = false" for i in range(self.flags)) + ";")
        return out


def translate(page, chunks):
    """chunks: (name, first statement, last statement). Returns {name: (functions, hoisted lines, main lines)}."""
    page.exported = set()

    def unused(s):
        names = [s.name] if s.type == "FunctionDeclaration" else [d.id.name for d in s.declarations if d.id.type == "Identifier"] if s.type == "VariableDeclaration" else []
        return len(names) == 1 and names[0] in page.unused

    page.tree.body = [s for s in page.tree.body if s.type != "EmptyStatement"]
    for s in page.tree.body:
        if unused(s):
            continue
        if s.type == "FunctionDeclaration":
            page.exported.add(page.cpp_name(s, s.name))
        elif s.type == "VariableDeclaration":
            for d in s.declarations:
                if d.init is not None and d.init.type in ("ArrowFunctionExpression", "FunctionExpression") and d.id.type == "Identifier":
                    d.init.global_name = d.id.name
                    page.exported.add(page.cpp_name(d.init, d.id.name))
    files = {}
    for name, first, last in chunks:
        functions = []
        main = Body(page, None, [], functions)
        for s in page.tree.body[first:last]:
            if s.type == "FunctionDeclaration" and not unused(s):
                main.say(f"P->{s.var.cpp} = {main.e_ArrowFunctionExpression(s)[0]};")
        hoisted = main.lines
        main.lines = []
        for s in page.tree.body[first:last]:
            if s.type != "FunctionDeclaration" and not unused(s):
                main.statement(s)
        files[name] = (functions, hoisted, main.prologue() + main.lines)
    return files
