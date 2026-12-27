"""The links between the scripts of a web front that has no import, for the graphs of S3 and E1.

Classic scripts loaded by one page share a single scope: a script reads what another declares at its
top level, and nothing in the file says so. Here a script depends on another when a page loads both
and it reads a name that the other declares at its top level (or gives to window), outside the blocks
where it binds that name itself. A page loads the scripts of its script tags, and those that they name in a string.

It reads the code, never a comment that lists the links. When the end of a scope is in doubt (a var,
the body of an arrow without braces), the larger one is taken: a link may be missed, one is not made up.
"""

import functools
import posixpath
import re

TAG = re.compile(r"<script\b([^>]*)>", re.IGNORECASE)
SOURCE = re.compile(r"""\bsrc\s*=\s*["']([^"'?#]+)""", re.IGNORECASE)
MODULE = re.compile(r"""\btype\s*=\s*["']?module\b""", re.IGNORECASE)
HTML_COMMENT = re.compile(r"<!--.*?-->", re.DOTALL)
NAME = re.compile(r"[A-Za-z_$][\w$]*")
SPACE = re.compile(r"\s+|//[^\n]*|/\*.*?\*/", re.DOTALL)
STRING = re.compile(r"""'(?:\\.|[^'\\\n])*'|"(?:\\.|[^"\\\n])*\"""", re.DOTALL)
REGEX = re.compile(r"/(?:\\.|\[(?:\\.|[^\]\\\n])*\]|[^/\\\[\n])+/[a-z]*")
NUMBER = re.compile(r"\d[\w.]*")
SIGN = re.compile(r"=>|\.\.\.|\?\.(?!\d)|[=!]==?|.", re.DOTALL)
# After one of these, a slash starts a regular expression; after a name or a closing sign, it divides.
BEFORE_REGEX = {"return", "typeof", "case", "in", "of", "delete", "void", "throw", "else", "do", "await", "yield"}
OPEN, CLOSE = {"(", "[", "{"}, {")", "]", "}"}
BINDS = {"const", "let", "var"}
# A bracket after one of these holds no parameter.
CONTROL = {"if", "for", "while", "switch", "with"}
GLOBALS = {"window", "globalThis"}
# What a browser already has: a script that replaces one declares nothing for the others.
BROWSER = re.compile(r"on[a-z]+$|fetch$|location$|name$|alert$|confirm$|prompt$")


def template(text, at):
    """The end of the template that starts at `at`, and the code of its ${...}."""
    codes, at = [], at + 1
    while at < len(text) and text[at] != "`":
        if text.startswith("${", at):
            inside, at = tokens(text, at + 2, nested=True)
            codes += ["(", *inside, ")"]
        else:
            at += 2 if text[at] == "\\" else 1
    return codes, at + 1


def divides(before):
    """Whether a slash after this token divides."""
    return before in CLOSE or before[:1] in "\"'0123456789" or (NAME.match(before) and before not in BEFORE_REGEX)


def token_at(text, at, before):
    """The token at this place and its end; an empty one for a space or a comment."""
    space = SPACE.match(text, at)
    if space:
        return "", space.end()
    regex = REGEX.match(text, at) if text[at] == "/" and not (before and divides(before)) else None
    if regex:
        return '"/"', regex.end()
    match = next(m for kind in (STRING, NAME, NUMBER, SIGN) if (m := kind.match(text, at)))
    return match.group(), match.end()


def tokens(text, at=0, nested=False):
    """The names, signs and strings of a script, comments left out, and where the reading stopped.

    Nested, it stops after the bracket that closes the ${ of a template.
    """
    found, depth = [], 0
    while at < len(text):
        if text[at] == "`":
            codes, at = template(text, at)
            found += ['"`"', *codes]
            continue
        token, at = token_at(text, at, found[-1] if found else "")
        depth += (token == "{") - (token == "}")
        if nested and depth < 0:
            break
        found += [token] if token else []
    return found, at


def matching(code):
    """The place of the closing sign of each opening one, and the reverse."""
    pairs, waiting = {}, []
    for at, token in enumerate(code):
        if token in OPEN:
            waiting.append(at)
        elif token in CLOSE and waiting:
            start = waiting.pop()
            pairs[start], pairs[at] = at, start
    return pairs


def target(code, pairs, at, end):
    """The names bound by the target at this place, `a`, `key: a`, `{...}` or `[...]`, and its end."""
    if code[at] in ("{", "["):
        close = pairs.get(at, end)
        return pattern(code, pairs, at + 1, close), close + 1
    if code[at + 1 : at + 2] == [":"]:
        return target(code, pairs, at + 2, end) if at + 2 < end else (set(), end)
    return ({code[at]} if NAME.match(code[at]) else set()), at + 1


def pattern(code, pairs, start, end):
    """The names that a list of binding targets binds between two places: `a, {b: c = 1}, ...d`."""
    found, at = set(), start
    while at < end:
        if code[at] not in (",", "..."):
            bound, at = target(code, pairs, at, end)
            found |= bound
            # The default value, up to the next target.
            while at < end and code[at] != ",":
                at = pairs.get(at, end) + 1 if code[at] in OPEN else at + 1
        else:
            at += 1
    return found


def statement_end(code, pairs, at):
    """The end of a declaration: its semicolon, its `of` or `in`, or the end of its block."""
    while at < len(code) and code[at] not in {";", "of", "in"} | CLOSE:
        at = pairs.get(at, len(code)) + 1 if code[at] in OPEN else at + 1
    return at


def named(code, at):
    """The name a `function` or a `class` at this place gives, if any."""
    at += 2 if code[at + 1 : at + 2] == ["*"] else 1
    return {code[at]} if at < len(code) and NAME.match(code[at]) and code[at] != "extends" else set()


def parameters(code, pairs, at):
    """The names bound by the bracket at this place, when a body or an arrow follows it."""
    if at not in pairs or (at and code[at - 1] in CONTROL):
        return set()
    after = code[pairs[at] + 1 : pairs[at] + 2]
    return pattern(code, pairs, at + 1, pairs[at]) if after in (["{"], ["=>"]) else set()


def bindings(code, pairs, at):
    """The names bound by the token at this place: a declaration, or the bracket of parameters."""
    token = code[at]
    if token == "(":
        return parameters(code, pairs, at)
    if at and code[at - 1] in (".", "?."):
        return set()
    if token in BINDS:
        return pattern(code, pairs, at + 1, statement_end(code, pairs, at + 1))
    if token in ("function", "class"):
        return named(code, at)
    return {token} if NAME.match(token) and code[at + 1 : at + 2] == ["=>"] else set()


def given_to_window(code, at):
    """The name of `window.name = ...` when it starts here."""
    shape = len(code) > at + 3 and code[at] in GLOBALS and code[at + 1] == "." and code[at + 3] == "="
    return {code[at + 2]} if shape and not BROWSER.match(code[at + 2]) else set()


def enclosing(code, pairs):
    """For each place, the end of the bracket around it and the end of the block around it."""
    ends, around = [], [(len(code), len(code))]
    for at, token in enumerate(code):
        if token in CLOSE and len(around) > 1:
            around.pop()
        ends.append(around[-1])
        if token in OPEN:
            end = pairs.get(at, len(code))
            around.append((end, end if token == "{" else around[-1][1]))
    return ends


def scope(code, pairs, ends, at):
    """The first and the last place where the names bound at this place are the script's own."""
    if code[at] in BINDS | {"function", "class"}:
        # From the start of its block: a name is its block's own before its declaration too.
        end = len(code) if code[at] == "var" else ends[at][1]
        return pairs.get(end, 0) if end < len(code) else 0, end
    body = (pairs[at] if code[at] == "(" else at) + 1
    body += code[body] == "=>"
    return at, pairs.get(body, ends[at][0]) if code[body : body + 1] == ["{"] else ends[at][0]


@functools.cache
def code_of(text):
    return tokens(text)[0]


def names(text):
    """What a script declares for the others, and what it reads without binding it."""
    code = code_of(text)
    pairs = matching(code)
    ends = enclosing(code, pairs)
    declared, own = set(), {}
    for at, token in enumerate(code):
        found = bindings(code, pairs, at)
        for name in found:
            own.setdefault(name, []).append(scope(code, pairs, ends, at))
        if ends[at][0] == len(code) and token in BINDS | {"function", "class"}:
            declared |= found
        declared |= given_to_window(code, at)
    read = {
        token
        for at, token in enumerate(code)
        if NAME.match(token)
        and reads(code, pairs, at)
        and not any(start <= at <= end for start, end in own.get(token, ()))
    }
    return declared, read


def reads(code, pairs, at):
    """Whether the name at this place is read: no property, no key of an object, no method defined."""
    before, after = code[at - 1] if at else "", code[at + 1] if at + 1 < len(code) else ""
    if before in (".", "?."):
        return before == "." and at > 1 and code[at - 2] in GLOBALS
    if after == "(" and at + 1 in pairs and code[pairs[at + 1] + 1 : pairs[at + 1] + 2] == ["{"]:
        return False
    return not (after == ":" and before in ("{", ","))


def tagged(html):
    """The sources of the classic scripts of a page."""
    tags = [tag for tag in TAG.findall(HTML_COMMENT.sub("", html)) if not MODULE.search(tag)]
    return [source.group(1) for tag in tags if (source := SOURCE.search(tag))]


def loaded(page, html, texts):
    """The scripts a page loads: its tags, then those that a loaded script names in a string."""
    folder = posixpath.dirname(page)
    todo, found = tagged(html), set()
    while todo:
        path = posixpath.normpath(posixpath.join(folder, todo.pop().lstrip("/")))
        if path in texts and path not in found:
            found.add(path)
            strings = (token[1:-1] for token in code_of(texts[path]) if token[0] in "\"'")
            todo += [value for value in strings if value.endswith(".js")]
    return found


def edges(pages, texts):
    """For each script a page loads, the scripts loaded with it whose names it reads."""
    beside = {}
    for page, html in pages.items():
        together = loaded(page, html, texts)
        for path in together:
            beside.setdefault(path, set()).update(together - {path})
    known = {path: names(texts[path]) for path in beside}
    return {path: {other for other in others if known[path][1] & known[other][0]} for path, others in beside.items()}
