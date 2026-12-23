#!/usr/bin/env python3
"""Rewrite a C source for Open Watcom.

    watcom_src.py in.c out.c

Open Watcom's C compiler takes C99, but not an automatic array whose
initialiser holds run-time values:

    int v[3] = { p[0], 0, p[2] };

This turns each one into a declaration and assignments on the same line, so
line numbers in errors still match:

    int v[3]; v[0] = p[0]; v[1] = 0; v[2] = p[2];

Constant initialisers, statics and everything at file scope stay as they are.
"""

import re
import sys

START = re.compile(
    r'(?P<pre>^[ \t]+|[;{}][ \t]*)(?P<const>const\s+)?(?P<type>[A-Za-z_]\w*(?:\s+const)?)\s+'
    r'(?=\**\s*[A-Za-z_]\w*\s*(?:\[[^\]=;]*\])+\s*=\s*\{)', re.M)
DECL = re.compile(r'\s*(?P<stars>\**)\s*(?P<name>[A-Za-z_]\w*)\s*(?P<dims>(?:\[[^\]]*\])*)\s*')
LITERAL = re.compile(r'^[\s+\-]*(?:0[xX][0-9a-fA-F]+[uUlL]*|[\d.][\d.eE]*[uUlLfF]*|\'(?:\\.|[^\'])\'|"(?:\\.|[^"\\])*"|NULL|&\w+(?:\.\w+)*)?\s*$')
NOT_TYPES = {'return', 'else', 'static', 'extern', 'typedef', 'struct', 'case', 'goto'}


def blank_comments(s):
    """Comments replaced by spaces, so offsets stay the same."""
    def sub(m):
        t = m.group(0)
        return t if t[0] in '"\'' else re.sub(r'[^\n]', ' ', t)
    return re.sub(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|/\*.*?\*/|//[^\n]*', sub, s, flags=re.S)


def split_top(s):
    """Split at the commas outside brackets and strings."""
    out, depth, at, i = [], 0, 0, 0
    while i < len(s):
        c = s[i]
        if c in '"\'':
            i += 1
            while s[i] != c:
                i += 2 if s[i] == '\\' else 1
        elif c in '([{':
            depth += 1
        elif c in ')]}':
            depth -= 1
        elif c == ',' and depth == 0:
            out.append(s[at:i])
            at = i + 1
        i += 1
    out.append(s[at:])
    return out


def statement_end(s, i):
    depth = 0
    while True:
        c = s[i]
        if c in '"\'':
            i += 1
            while s[i] != c:
                i += 2 if s[i] == '\\' else 1
        elif c in '([{':
            depth += 1
        elif c in ')]}':
            depth -= 1
        elif c == ';' and depth == 0:
            return i
        i += 1


def items(brace):
    parts = [p.strip() for p in split_top(brace.strip()[1:-1])]
    if parts and not parts[-1]:
        parts.pop()
    return parts


def constant(brace):
    return all(constant(p) if p.startswith('{') else LITERAL.match(p) for p in items(brace))


def assigns(ref, dims, brace, where):
    parts = items(brace)
    size = dims[0].strip()
    n = len(parts) if not size else int(size, 0) if re.match(r'^\w*$', size) and size[0].isdigit() else None
    if n is None:
        n = len(parts)          # a named size: the list must be complete
    if len(parts) > n or any(p.startswith('[') or p.startswith('.') for p in parts):
        raise SystemExit('%s: initialiser not understood' % where)
    out = []
    for i in range(n):
        p = parts[i] if i < len(parts) else '0'
        r = '%s[%d]' % (ref, i)
        if len(dims) > 1:
            out += assigns(r, dims[1:], p if p.startswith('{') else '{ 0 }', where)
        else:
            out.append('%s = %s;' % (r, p))
    return out


def convert(text, name):
    code = blank_comments(text)
    out, at = [], 0
    for m in START.finditer(code):
        if m.start('type') < at or m.group('type').split()[0] in NOT_TYPES:
            continue
        body = m.end()
        end = statement_end(code, body)
        decls, sets, touched = [], [], False
        where = '%s:%d' % (name, code.count('\n', 0, body) + 1)
        for d in split_top(code[body:end]):
            dm = DECL.match(d)
            init = d[dm.end():]
            dims = re.findall(r'\[([^\]]*)\]', dm.group('dims'))
            brace = init[1:].strip() if init.startswith('=') else ''
            if dims and brace.startswith('{') and not constant(brace):
                touched = True
                if not dims[0].strip():
                    dims[0] = str(len(items(brace)))
                decls.append(dm.group('stars') + dm.group('name') + ''.join('[%s]' % x for x in dims))
                sets += assigns(dm.group('name'), dims, brace, where)
            else:
                decls.append(d.strip())
        if not touched:
            continue
        typ = m.group('type')
        if m.group('const') and any(x.startswith('*') for x in decls):
            typ = 'const ' + typ    # pointer to const: the array itself is not
        new = '%s %s; %s' % (typ, ', '.join(decls), ' '.join(sets))
        new = re.sub(r'\s*\n\s*', ' ', new)
        start = m.start('const') if m.group('const') else m.start('type')
        out.append(text[at:start])
        out.append(new + '\n' * code.count('\n', start, end))
        at = end + 1
    out.append(text[at:])
    return ''.join(out)


def main():
    src, dst = sys.argv[1:3]
    with open(src, encoding='utf-8') as f:
        text = f.read()
    with open(dst, 'w', encoding='utf-8') as f:
        f.write('#line 1 "%s"\n' % src + convert(text, src))


main()
