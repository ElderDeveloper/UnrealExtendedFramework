"""Reads the JavaScript of the gameplay editor page into a syntax tree. Only what the page uses: no classes, no generators, no labels."""


class PageError(ValueError):
    """What the page asks for and the window cannot do. pos is the place in the script, until it is known in which line that is."""

    def __init__(self, message, pos=None):
        super().__init__(message)
        self.pos = pos


class Node:
    """One node. The names follow ESTree, but property names are plain text."""
    __slots__ = ("type", "pos", "__dict__")

    def __init__(self, type_, pos, **fields):
        self.type, self.pos = type_, pos
        self.__dict__.update(fields)


class Token:
    __slots__ = ("kind", "text", "pos", "line_before", "match", "end")

    def __init__(self, kind, text, pos, line_before, end):
        self.kind, self.text, self.pos, self.line_before, self.end, self.match = kind, text, pos, line_before, end, -1


OPERATORS = sorted(">>>= ... === !== **= <<= >>= >>> &&= ||= ??= => == != <= >= && || ?? ?. ++ -- += -= *= /= %= &= |= ^= << >> ** "
                   "{ } ( ) [ ] ; , < > + - * / % & | ^ ! ~ ? : = .".split(), key=len, reverse=True)
BY_START = {}
for _op in OPERATORS:
    BY_START.setdefault(_op[0], []).append(_op)
REGEX_AFTER_WORD = {"return", "typeof", "case", "in", "of", "delete", "void", "throw", "new", "else", "do", "await", "instanceof"}
ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "b": "\b", "f": "\f", "v": "\v", "0": "\0"}
PAIRS = {")": "(", "]": "[", "}": "{"}


def escape(src, i):
    """The character after a backslash. Returns text and the next place."""
    c = src[i]
    if c == "x":
        return chr(int(src[i + 1:i + 3], 16)), i + 3
    if c == "u":
        if src[i + 1] == "{":
            end = src.index("}", i)
            return chr(int(src[i + 2:end], 16)), end + 1
        return chr(int(src[i + 1:i + 5], 16)), i + 5
    if c == "\n":
        return "", i + 1
    return ESCAPES.get(c, c), i + 1


def tokenize(src, i=0, inside=False):
    """All tokens up to the end, or up to the brace that closes a template hole."""
    out, stack, line, n = [], [], False, len(src)

    def add(kind, text, start, end):
        nonlocal line
        out.append(Token(kind, text, start, line, end))
        line = False

    while i < n:
        c = src[i]
        if c in " \t\r\n\ufeff":
            line = line or c == "\n"
            i += 1
        elif src.startswith("//", i):
            i = src.find("\n", i)
            i = n if i < 0 else i
        elif src.startswith("/*", i):
            end = src.index("*/", i) + 2
            line = line or "\n" in src[i:end]
            i = end
        elif c.isalpha() or c in "_$":
            start = i
            while i < n and (src[i].isalnum() or src[i] in "_$"):
                i += 1
            add("word", src[start:i], start, i)
        elif c.isdigit() or c == "." and i + 1 < n and src[i + 1].isdigit():
            start = i
            if src[i:i + 2] in ("0x", "0X"):
                i += 2
                while src[i] in "0123456789abcdefABCDEF":
                    i += 1
                add("number", float(int(src[start:i], 16)), start, i)
                continue
            while i < n and (src[i].isdigit() or src[i] == "." or src[i] in "eE" or src[i] in "+-" and src[i - 1] in "eE"):
                i += 1
            add("number", float(src[start:i]), start, i)
        elif c in "'\"":
            start, text = i, []
            i += 1
            while src[i] != c:
                if src[i] == "\\":
                    piece, i = escape(src, i + 1)
                    text.append(piece)
                else:
                    text.append(src[i])
                    i += 1
            i += 1
            add("string", "".join(text), start, i)
        elif c == "`":
            start, text, texts, holes = i, [], [], []
            i += 1
            while src[i] != "`":
                if src[i] == "\\":
                    piece, i = escape(src, i + 1)
                    text.append(piece)
                elif src.startswith("${", i):
                    texts.append("".join(text))
                    text = []
                    tokens, i = tokenize(src, i + 2, True)
                    holes.append(tokens)
                else:
                    text.append(src[i])
                    i += 1
            i += 1
            texts.append("".join(text))
            add("template", (texts, holes), start, i)
        elif c == "/" and (not out or out[-1].kind == "op" and out[-1].text not in (")", "]", "}") or out[-1].kind == "word" and out[-1].text in REGEX_AFTER_WORD):
            start, group = i, False
            i += 1
            while src[i] != "/" or group:
                if src[i] == "\\":
                    i += 1
                elif src[i] == "[":
                    group = True
                elif src[i] == "]":
                    group = False
                i += 1
            body = src[start + 1:i]
            i += 1
            flags = i
            while i < n and src[i].isalpha():
                i += 1
            add("regex", (body, src[flags:i]), start, i)
        else:
            for op in BY_START.get(c, ()):
                if src.startswith(op, i):
                    break
            else:
                raise PageError(f"Unknown character {c!r}", i)
            if op == "?." and src[i + 2].isdigit():
                op = "?"
            if op == "}" and inside and not stack:
                add("end", "", i, i)
                return out, i + 1
            add("op", op, i, i + len(op))
            i += len(op)
            if op in "([{" and len(op) == 1:
                stack.append(len(out) - 1)
            elif op in PAIRS:
                at = stack.pop()
                out[at].match = len(out) - 1
    if inside:
        raise PageError("A template hole stays open")
    add("end", "", n, n)
    return out, n


BINARY = {"??": 1, "||": 2, "&&": 3, "|": 4, "^": 5, "&": 6, "==": 7, "!=": 7, "===": 7, "!==": 7, "<": 8, ">": 8, "<=": 8, ">=": 8, "in": 8,
          "instanceof": 8, "<<": 9, ">>": 9, ">>>": 9, "+": 10, "-": 10, "*": 11, "/": 11, "%": 11, "**": 12}
ASSIGN = {"=", "+=", "-=", "*=", "/=", "%=", "**=", "<<=", ">>=", ">>>=", "&=", "|=", "^=", "&&=", "||=", "??="}


class Parser:
    def __init__(self, tokens):
        self.tokens, self.i = tokens, 0

    @property
    def now(self):
        return self.tokens[self.i]

    def fail(self, message):
        raise PageError(f"{message}, found {self.now.text!r}", self.now.pos)

    def op(self, text):
        t = self.tokens[self.i]
        return t.kind == "op" and t.text == text

    def word(self, text):
        t = self.tokens[self.i]
        return t.kind == "word" and t.text == text

    def eat(self, text):
        t = self.tokens[self.i]
        if t.kind in ("op", "word") and t.text == text:
            self.i += 1
            return True
        return False

    def need(self, text):
        if not self.eat(text):
            self.fail(f"Expected {text}")

    def name(self):
        t = self.now
        if t.kind != "word":
            self.fail("Expected a name")
        self.i += 1
        return t.text

    def semicolon(self):
        if not self.eat(";") and not self.op("}") and self.now.kind != "end" and not self.now.line_before:
            self.fail("Expected ;")

    # ---- statements ----
    def program(self):
        body = []
        while self.now.kind != "end":
            body.append(self.statement())
        return Node("Program", 0, body=body)

    def block(self):
        pos = self.now.pos
        self.need("{")
        body = []
        while not self.eat("}"):
            body.append(self.statement())
        return Node("BlockStatement", pos, body=body)

    def declaration(self):
        t = self.now
        kind, items = self.name(), []
        while True:
            at, target = self.now.pos, self.pattern()
            items.append(Node("VariableDeclarator", at, id=target, init=self.assignment() if self.eat("=") else None))
            if not self.eat(","):
                return Node("VariableDeclaration", t.pos, kind=kind, declarations=items)

    def statement(self):
        t = self.now
        if t.kind == "op":
            if t.text == "{":
                return self.block()
            if t.text == ";":
                self.i += 1
                return Node("EmptyStatement", t.pos)
        elif t.kind == "word":
            w = t.text
            if w in ("const", "let", "var"):
                node = self.declaration()
                self.semicolon()
                return node
            if w == "function" or w == "async" and self.tokens[self.i + 1].text == "function" and not self.tokens[self.i + 1].line_before:
                node = self.function()
                node.type = "FunctionDeclaration"
                return node
            if w in ("if", "for", "while", "return", "break", "continue", "throw", "try", "switch"):
                return getattr(self, w + "_")(t.pos)
        node = self.expression()
        self.semicolon()
        return Node("ExpressionStatement", t.pos, expression=node)

    def condition(self):
        self.need("(")
        node = self.expression()
        self.need(")")
        return node

    def if_(self, pos):
        self.i += 1
        test, yes = self.condition(), self.statement()
        return Node("IfStatement", pos, test=test, consequent=yes, alternate=self.statement() if self.eat("else") else None)

    def while_(self, pos):
        self.i += 1
        test = self.condition()
        return Node("WhileStatement", pos, test=test, body=self.statement())

    def for_(self, pos):
        self.i += 1
        self.need("(")
        init = None
        if self.now.kind == "word" and self.now.text in ("const", "let", "var"):
            at, kind = self.now.pos, self.name()
            target = self.pattern()
            if self.word("of") or self.word("in"):
                of = self.name() == "of"
                right = self.assignment() if of else self.expression()
                self.need(")")
                return Node("ForOfStatement" if of else "ForInStatement", pos, kind=kind, left=target, right=right, body=self.statement())
            items = [Node("VariableDeclarator", at, id=target, init=self.assignment() if self.eat("=") else None)]
            while self.eat(","):
                at, target = self.now.pos, self.pattern()
                items.append(Node("VariableDeclarator", at, id=target, init=self.assignment() if self.eat("=") else None))
            init = Node("VariableDeclaration", at, kind=kind, declarations=items)
        elif not self.op(";"):
            init = self.expression()
        self.need(";")
        test = None if self.op(";") else self.expression()
        self.need(";")
        update = None if self.op(")") else self.expression()
        self.need(")")
        return Node("ForStatement", pos, init=init, test=test, update=update, body=self.statement())

    def return_(self, pos):
        self.i += 1
        value = None if self.op(";") or self.op("}") or self.now.kind == "end" or self.now.line_before else self.expression()
        self.semicolon()
        return Node("ReturnStatement", pos, argument=value)

    def break_(self, pos):
        self.i += 1
        self.semicolon()
        return Node("BreakStatement", pos)

    def continue_(self, pos):
        self.i += 1
        self.semicolon()
        return Node("ContinueStatement", pos)

    def throw_(self, pos):
        self.i += 1
        value = self.expression()
        self.semicolon()
        return Node("ThrowStatement", pos, argument=value)

    def try_(self, pos):
        self.i += 1
        block, param, handler, final = self.block(), None, None, None
        if self.eat("catch"):
            if self.eat("("):
                param = self.pattern()
                self.need(")")
            handler = self.block()
        if self.eat("finally"):
            final = self.block()
        return Node("TryStatement", pos, block=block, param=param, handler=handler, finalizer=final)

    def switch_(self, pos):
        self.i += 1
        value, cases = self.condition(), []
        self.need("{")
        while not self.eat("}"):
            at = self.now.pos
            test = None if self.eat("default") else (self.need("case"), self.expression())[1]
            self.need(":")
            body = []
            while not (self.word("case") or self.word("default") or self.op("}")):
                body.append(self.statement())
            cases.append(Node("SwitchCase", at, test=test, consequent=body))
        return Node("SwitchStatement", pos, discriminant=value, cases=cases)

    # ---- patterns and functions ----
    def pattern(self):
        t = self.now
        if self.eat("{"):
            items = []
            while not self.eat("}"):
                at = self.now.pos
                if self.eat("..."):
                    items.append(Node("RestElement", at, argument=self.pattern()))
                else:
                    key, computed = None, None
                    if self.eat("["):
                        computed = self.assignment()
                        self.need("]")
                    else:
                        key = self.key()
                    target = self.pattern() if self.eat(":") else Node("Identifier", at, name=key)
                    items.append(Node("Property", at, key=key, computed=computed, value=self.default(target)))
                if not self.op("}"):
                    self.need(",")
            return Node("ObjectPattern", t.pos, properties=items)
        if self.eat("["):
            items = []
            while not self.eat("]"):
                at = self.now.pos
                if self.eat(","):
                    items.append(None)
                    continue
                items.append(Node("RestElement", at, argument=self.pattern()) if self.eat("...") else self.default(self.pattern()))
                if not self.op("]"):
                    self.need(",")
            return Node("ArrayPattern", t.pos, elements=items)
        return Node("Identifier", t.pos, name=self.name())

    def default(self, target):
        return Node("AssignmentPattern", target.pos, left=target, right=self.assignment()) if self.eat("=") else target

    def key(self):
        t = self.now
        self.i += 1
        if t.kind in ("word", "string"):
            return t.text
        if t.kind == "number":
            return str(int(t.text)) if t.text == int(t.text) else repr(t.text)
        self.i -= 1
        self.fail("Expected a property name")

    def parameters(self):
        self.need("(")
        out = []
        while not self.eat(")"):
            at = self.now.pos
            out.append(Node("RestElement", at, argument=self.pattern()) if self.eat("...") else self.default(self.pattern()))
            if not self.op(")"):
                self.need(",")
        return out

    def function(self):
        pos, is_async = self.now.pos, self.eat("async")
        self.need("function")
        name = self.name() if self.now.kind == "word" else None
        params = self.parameters()
        return Node("FunctionExpression", pos, name=name, params=params, body=self.block(), is_async=is_async)

    def arrow(self, pos, params, is_async):
        self.need("=>")
        if self.op("{"):
            return Node("ArrowFunctionExpression", pos, name=None, params=params, body=self.block(), is_async=is_async)
        return Node("ArrowFunctionExpression", pos, name=None, params=params, body=self.assignment(), is_async=is_async)

    def arrow_ahead(self, at):
        """Does the bracket at this token hold the parameters of an arrow function?"""
        end = self.tokens[at].match
        return end > 0 and self.tokens[end + 1].kind == "op" and self.tokens[end + 1].text == "=>"

    # ---- expressions ----
    def expression(self):
        pos, first = self.now.pos, self.assignment()
        if not self.op(","):
            return first
        items = [first]
        while self.eat(","):
            items.append(self.assignment())
        return Node("SequenceExpression", pos, expressions=items)

    def assignment(self):
        t = self.now
        if t.kind == "word":
            following = self.tokens[self.i + 1]
            if t.text == "async" and not following.line_before:
                if following.kind == "op" and following.text == "(" and self.arrow_ahead(self.i + 1):
                    self.i += 1
                    return self.arrow(t.pos, self.parameters(), True)
                if following.kind == "word" and self.tokens[self.i + 2].text == "=>":
                    self.i += 1
                    return self.arrow(t.pos, [Node("Identifier", following.pos, name=self.name())], True)
            if following.kind == "op" and following.text == "=>":
                return self.arrow(t.pos, [Node("Identifier", t.pos, name=self.name())], False)
        elif t.kind == "op" and t.text == "(" and self.arrow_ahead(self.i):
            return self.arrow(t.pos, self.parameters(), False)
        left = self.conditional()
        if self.now.kind == "op" and self.now.text in ASSIGN:
            operator = self.now.text
            self.i += 1
            if operator == "=" and left.type in ("ArrayExpression", "ObjectExpression"):
                left = self.to_pattern(left)
            elif left.type not in ("Identifier", "MemberExpression"):
                self.fail("Nothing to assign to")
            return Node("AssignmentExpression", t.pos, operator=operator, left=left, right=self.assignment())
        return left

    def to_pattern(self, node):
        if node.type == "ArrayExpression":
            return Node("ArrayPattern", node.pos, elements=[x and self.to_pattern(x) for x in node.elements])
        if node.type == "ObjectExpression":
            return Node("ObjectPattern", node.pos, properties=[Node("Property", p.pos, key=p.key, computed=p.computed, value=self.to_pattern(p.value)) for p in node.properties])
        if node.type == "AssignmentExpression":
            return Node("AssignmentPattern", node.pos, left=node.left, right=node.right)
        if node.type in ("Identifier", "MemberExpression"):
            return node
        self.fail("Not a target for an assignment")

    def conditional(self):
        pos, test = self.now.pos, self.binary(0)
        if not self.eat("?"):
            return test
        yes = self.assignment()
        self.need(":")
        return Node("ConditionalExpression", pos, test=test, consequent=yes, alternate=self.assignment())

    def binary(self, least):
        pos, left = self.now.pos, self.unary()
        while True:
            t = self.now
            level = BINARY.get(t.text, 0) if t.kind == "op" or t.kind == "word" and t.text in ("in", "instanceof") else 0
            if not level or level <= least:
                return left
            self.i += 1
            right = self.binary(level - 1 if t.text == "**" else level)
            left = Node("LogicalExpression" if t.text in ("&&", "||", "??") else "BinaryExpression", pos, operator=t.text, left=left, right=right)

    def unary(self):
        t = self.now
        if t.kind == "op" and t.text in ("!", "-", "+", "~"):
            self.i += 1
            return Node("UnaryExpression", t.pos, operator=t.text, argument=self.unary())
        if t.kind == "word" and t.text in ("typeof", "delete", "void"):
            self.i += 1
            return Node("UnaryExpression", t.pos, operator=t.text, argument=self.unary())
        if t.kind == "word" and t.text == "await":
            self.i += 1
            return Node("AwaitExpression", t.pos, argument=self.unary())
        if t.kind == "op" and t.text in ("++", "--"):
            self.i += 1
            return Node("UpdateExpression", t.pos, operator=t.text, prefix=True, argument=self.unary())
        node = self.postfix(self.primary(), t.pos)
        if self.now.kind == "op" and self.now.text in ("++", "--") and not self.now.line_before:
            operator = self.now.text
            self.i += 1
            return Node("UpdateExpression", t.pos, operator=operator, prefix=False, argument=node)
        return node

    def arguments(self):
        out = []
        while not self.eat(")"):
            at = self.now.pos
            out.append(Node("SpreadElement", at, argument=self.assignment()) if self.eat("...") else self.assignment())
            if not self.op(")"):
                self.need(",")
        return out

    def postfix(self, node, pos, calls=True):
        chain = False
        while True:
            t = self.now
            if t.kind == "template":
                self.i += 1
                node = Node("TaggedTemplateExpression", pos, tag=node, quasi=self.template(t))
            elif t.kind != "op":
                break
            elif t.text == ".":
                self.i += 1
                node = Node("MemberExpression", pos, object=node, prop=self.name(), index=None, optional=False)
            elif t.text == "[":
                self.i += 1
                index = self.expression()
                self.need("]")
                node = Node("MemberExpression", pos, object=node, prop=None, index=index, optional=False)
            elif t.text == "(" and calls:
                self.i += 1
                node = Node("CallExpression", pos, callee=node, arguments=self.arguments(), optional=False)
            elif t.text == "?.":
                self.i += 1
                chain = True
                if self.eat("("):
                    node = Node("CallExpression", pos, callee=node, arguments=self.arguments(), optional=True)
                elif self.eat("["):
                    index = self.expression()
                    self.need("]")
                    node = Node("MemberExpression", pos, object=node, prop=None, index=index, optional=True)
                else:
                    node = Node("MemberExpression", pos, object=node, prop=self.name(), index=None, optional=True)
            else:
                break
        return Node("ChainExpression", pos, expression=node) if chain else node

    def template(self, token):
        texts, holes = token.text
        return Node("TemplateLiteral", token.pos, texts=texts, expressions=[Parser(t).whole() for t in holes])

    def whole(self):
        node = self.expression()
        if self.now.kind != "end":
            self.fail("Expected the end of a template hole")
        return node

    def primary(self):
        t = self.now
        if t.kind == "number" or t.kind == "string":
            self.i += 1
            return Node("Literal", t.pos, value=t.text)
        if t.kind == "template":
            self.i += 1
            return self.template(t)
        if t.kind == "regex":
            self.i += 1
            return Node("RegExp", t.pos, pattern=t.text[0], flags=t.text[1])
        if t.kind == "word":
            if t.text == "function" or t.text == "async" and self.tokens[self.i + 1].text == "function":
                return self.function()
            self.i += 1
            if t.text in ("true", "false", "null"):
                return Node("Literal", t.pos, value={"true": True, "false": False, "null": None}[t.text])
            if t.text == "new":
                at = self.now.pos
                callee = self.postfix(self.primary(), at, calls=False)
                return Node("NewExpression", t.pos, callee=callee, arguments=self.arguments() if self.eat("(") else [])
            return Node("Identifier", t.pos, name=t.text)
        if self.eat("("):
            node = self.expression()
            self.need(")")
            return node
        if self.eat("["):
            items = []
            while not self.eat("]"):
                at = self.now.pos
                if self.eat(","):
                    items.append(None)
                    continue
                items.append(Node("SpreadElement", at, argument=self.assignment()) if self.eat("...") else self.assignment())
                if not self.op("]"):
                    self.need(",")
            return Node("ArrayExpression", t.pos, elements=items)
        if self.eat("{"):
            items = []
            while not self.eat("}"):
                items.append(self.member())
                if not self.op("}"):
                    self.need(",")
            return Node("ObjectExpression", t.pos, properties=items)
        self.fail("Expected an expression")

    def member(self):
        t = self.now
        if self.eat("..."):
            return Node("SpreadElement", t.pos, argument=self.assignment())
        is_async = self.word("async") and not (self.tokens[self.i + 1].kind == "op")
        if is_async:
            self.i += 1
        key, computed = None, None
        if self.eat("["):
            computed = self.assignment()
            self.need("]")
        else:
            key = self.key()
        if self.op("("):
            params = self.parameters()
            value = Node("FunctionExpression", t.pos, name=key, params=params, body=self.block(), is_async=is_async)
        elif self.eat(":"):
            value = self.assignment()
        else:
            value = Node("Identifier", t.pos, name=key)
            if self.op("="):  # only in what turns out to be a pattern
                self.i += 1
                value = Node("AssignmentExpression", t.pos, operator="=", left=value, right=self.assignment())
        return Node("Property", t.pos, key=key, computed=computed, value=value)


def parse(src):
    try:
        return Parser(tokenize(src)[0]).program()
    except PageError as wrong:
        if wrong.pos is None:
            raise
        raise PageError(f"{wrong}, line {src.count(chr(10), 0, wrong.pos) + 1} of the script") from None
