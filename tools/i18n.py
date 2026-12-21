# SPDX-License-Identifier: MIT
"""MEVR's translatable text and its catalogs (core/I18n, docs/systems/localization.md).

    python tools/i18n.py extract     writes assets/menu/lang/mevr.pot from the menu's .rml and the C++'s Tr/TrF/TrC/TrN calls
    python tools/i18n.py update      extract, then brings every assets/menu/lang/<code>.po in line with it: new strings added
                                     untranslated, gone ones dropped (listed), translations kept
    python tools/i18n.py check       exit 1 when mevr.pot is stale, a catalog lacks a string or carries one that's gone,
                                     or a translation loses a placeholder ({0}, {{expr}}) or an inline tag
    python tools/i18n.py stats       translated / total per catalog
    python tools/i18n.py todo CODE [--limit N] [--offset K]
                                     the untranslated msgids of CODE.po as a JSON object {msgid: ""} (a translator's batch)
    python tools/i18n.py fill CODE FILE.json...
                                     sets CODE.po's msgstr from JSON objects {msgid: msgstr} (plural entries: a list);
                                     unknown msgids are listed and skipped

The msgid is the English text as the runtime looks it up:
  - .rml: each text run between tags, outside comments, whitespace collapsed, entities kept (&amp;): RmlUi's
    TranslateString sees it so (Factory::InstanceElementText translates before decoding). A run with no letters, or
    nothing but {{expressions}}, isn't extracted.
  - C++ (src/): the string literal(s) of Tr("..."), TrF("...", ...), TrC("ctx", "..."), TrN(n, "one", "many", ...),
    adjacent literals joined, C escapes decoded (\\xC2\\xB0 is the UTF-8 degree sign).
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LANG_DIR = os.path.join(ROOT, 'assets', 'menu', 'lang')
POT = os.path.join(LANG_DIR, 'mevr.pot')
RML_DIR = os.path.join(ROOT, 'assets', 'menu')
SRC_DIR = os.path.join(ROOT, 'src')
# Halcyon's trees and LExSDKv2-era code never call our lookups; skip them for speed.
SRC_SKIP = (os.path.join('src', 'halcyon'),)

LANGUAGE_NAMES = {'it': 'Italian', 'es': 'Spanish', 'fr': 'French', 'de': 'German', 'ru': 'Russian', 'pl': 'Polish',
                  'zh': 'Chinese (Simplified)', 'ja': 'Japanese'}
PLURAL_FORMS = {
    'it': 'nplurals=2; plural=(n != 1);', 'es': 'nplurals=2; plural=(n != 1);', 'de': 'nplurals=2; plural=(n != 1);',
    'fr': 'nplurals=2; plural=(n > 1);', 'zh': 'nplurals=1; plural=0;', 'ja': 'nplurals=1; plural=0;',
    'ru': 'nplurals=3; plural=(n%10==1 && n%100!=11 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);',
    'pl': 'nplurals=3; plural=(n==1 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);',
}


class Entry:
    def __init__(self, msgid, context='', plural=''):
        self.msgid = msgid
        self.context = context
        self.plural = plural
        self.refs = []
        self.comments = []   # translator comments ("# ...") kept from a .po
        self.strs = []       # msgstr, or msgstr[n]
        self.fuzzy = False

    @property
    def key(self):
        return (self.context, self.msgid)


# ---------------------------------------------------------------------------------------------------- extraction

def collapse(text):
    return ' '.join(text.split())


def has_letters(text):
    stripped = re.sub(r'\{\{.*?\}\}', '', text)
    stripped = re.sub(r'&[a-zA-Z#0-9]+;', '', stripped)
    return any(ch.isalpha() for ch in stripped)


def rml_strings(path):
    text = open(path, encoding='utf-8').read()
    rel = os.path.relpath(path, ROOT).replace(os.sep, '/')
    # Comments out (their newlines kept, so line numbers stay true).
    text = re.sub(r'<!--.*?-->', lambda m: '\n' * m.group(0).count('\n'), text, flags=re.S)
    out = []
    pos = 0
    in_head = False
    for m in re.finditer(r'''<(?:[^>"']|"[^"]*"|'[^']*')*>''', text):
        run = text[pos:m.start()]
        tag = m.group(0)
        if not in_head or text[max(0, pos - 7):pos].lower().endswith('<title>'):
            s = collapse(run)
            if s and has_letters(s):
                first = pos + len(run) - len(run.lstrip())
                out.append((s, rel, text.count('\n', 0, first) + 1))
        name = tag.strip('</>').split()[0].lower() if tag.strip('</>') else ''
        if name == 'head':
            in_head = not tag.startswith('</')
        pos = m.end()
    return out


C_LITERAL = r'"(?:[^"\\\n]|\\.)*"'


def decode_c(literal):
    """A C++ string literal's bytes as UTF-8 text."""
    body = literal[1:-1]
    out = bytearray()
    i = 0
    while i < len(body):
        c = body[i]
        if c != '\\':
            out += c.encode('utf-8')
            i += 1
            continue
        e = body[i + 1]
        if e == 'x':
            j = i + 2
            while j < len(body) and body[j] in '0123456789abcdefABCDEF':
                j += 1
            out.append(int(body[i + 2:j], 16) & 0xFF)
            i = j
            continue
        out += {'n': b'\n', 't': b'\t', 'r': b'\r', '"': b'"', '\\': b'\\', "'": b"'", '0': b'\0'}.get(e, e.encode())
        i += 2
    return out.decode('utf-8')


def read_literals(text, pos, count):
    """`count` comma-separated string arguments starting at text[pos:] (each may be adjacent literals); None if not."""
    args = []
    for n in range(count):
        m = re.compile(r'\s*((?:' + C_LITERAL + r'\s*)+)').match(text, pos)
        if not m:
            return None, pos
        args.append(''.join(decode_c(lit) for lit in re.findall(C_LITERAL, m.group(1))))
        pos = m.end()
        if n + 1 < count:
            c = re.compile(r'\s*,').match(text, pos)
            if not c:
                return None, pos
            pos = c.end()
    return args, pos


CALL = re.compile(r'\b(?:i18n::)?(TrF|TrC|TrN|Tr)\s*\(')


def cpp_strings(path):
    text = open(path, encoding='utf-8', errors='replace').read()
    if 'Tr' not in text:
        return []
    rel = os.path.relpath(path, ROOT).replace(os.sep, '/')
    out = []
    for m in CALL.finditer(text):
        kind = m.group(1)
        line = text.count('\n', 0, m.start()) + 1
        pos = m.end()
        if kind == 'TrN':
            c = re.compile(r'[^,()]+,').match(text, pos)  # the count
            if not c:
                continue
            args, _ = read_literals(text, c.end(), 2)
            if args:
                out.append(('', args[0], args[1], rel, line))
        elif kind == 'TrC':
            args, _ = read_literals(text, pos, 2)
            if args:
                out.append((args[0], args[1], '', rel, line))
        else:
            args, _ = read_literals(text, pos, 1)
            if args:
                out.append(('', args[0], '', rel, line))
    return out


def extract():
    entries = {}
    order = []

    def add(context, msgid, plural, ref):
        key = (context, msgid)
        if key not in entries:
            entries[key] = Entry(msgid, context, plural)
            order.append(key)
        entries[key].refs.append(ref)

    for name in sorted(os.listdir(RML_DIR)):
        if name.endswith('.rml'):
            for s, rel, line in rml_strings(os.path.join(RML_DIR, name)):
                add('', s, '', f'{rel}:{line}')
    for base, dirs, files in os.walk(SRC_DIR):
        rel_base = os.path.relpath(base, ROOT)
        if any(rel_base.startswith(skip) for skip in SRC_SKIP):
            dirs[:] = []
            continue
        dirs.sort()
        for name in sorted(files):
            if name.endswith(('.cpp', '.hpp', '.h')) and name not in ('I18n.hpp', 'I18n.cpp'):
                for context, msgid, plural, rel, line in cpp_strings(os.path.join(base, name)):
                    add(context, msgid, plural, f'{rel}:{line}')
    return [entries[k] for k in order]


# ---------------------------------------------------------------------------------------------------- .po files

def po_quote(s):
    s = s.replace('\\', '\\\\').replace('"', '\\"').replace('\t', '\\t').replace('\r', '\\r')
    if '\n' in s.rstrip('\n') or len(s) > 70:
        parts = s.split('\n')
        lines = [p + '\n' for p in parts[:-1]] + ([parts[-1]] if parts[-1] else [])
        return '""\n' + '\n'.join('"' + p.replace('\n', '\\n') + '"' for p in lines)
    return '"' + s.replace('\n', '\\n') + '"'


def po_unquote(line):
    body = line[line.index('"') + 1:line.rindex('"')]
    out = []
    i = 0
    while i < len(body):
        c = body[i]
        if c == '\\' and i + 1 < len(body):
            out.append({'n': '\n', 't': '\t', 'r': '\r', '"': '"', '\\': '\\'}.get(body[i + 1], '\\' + body[i + 1]))
            i += 2
        else:
            out.append(c)
            i += 1
    return ''.join(out)


def read_po(path):
    """(header text, [Entry]) of a .po file."""
    entries = []
    header = ''
    cur = Entry('')
    field = None
    idx = 0
    started = False

    def flush():
        nonlocal cur, header, started
        if started:
            if cur.msgid == '' and not cur.context:
                header = cur.strs[0] if cur.strs else ''
            else:
                entries.append(cur)
        cur = Entry('')
        started = False

    for raw in open(path, encoding='utf-8-sig').read().split('\n'):
        line = raw.strip()
        if not line:
            if field == 'str':
                flush()
                field = None
            continue
        if line.startswith('#'):
            if field == 'str':
                flush()
                field = None
            if line.startswith('#,') and 'fuzzy' in line:
                cur.fuzzy = True
            elif line.startswith('#:'):
                pass  # references come from the template
            elif line.startswith('# ') or line == '#':
                cur.comments.append(line[2:])
            continue
        if line.startswith('"'):
            val = po_unquote(line)
            if field == 'ctx':
                cur.context += val
            elif field == 'id':
                cur.msgid += val
            elif field == 'plural':
                cur.plural += val
            elif field == 'str':
                cur.strs[idx] += val
            continue
        if line.startswith('msgctxt'):
            if field == 'str':
                flush()
            field, started = 'ctx', True
            cur.context = po_unquote(line)
        elif line.startswith('msgid_plural'):
            field = 'plural'
            cur.plural = po_unquote(line)
        elif line.startswith('msgid'):
            if field == 'str':
                flush()
            field, started = 'id', True
            cur.msgid = po_unquote(line)
        elif line.startswith('msgstr'):
            field = 'str'
            idx = int(line[7:line.index(']')]) if line.startswith('msgstr[') else 0
            while len(cur.strs) <= idx:
                cur.strs.append('')
            cur.strs[idx] = po_unquote(line)
    if field == 'str':
        flush()
    return header, entries


def write_entries(f, entries, translations=None):
    for e in entries:
        f.write('\n')
        t = translations.get(e.key) if translations else None
        for c in (t.comments if t else []):
            f.write(f'# {c}\n')
        for ref in e.refs[:6]:
            f.write(f'#: {ref}\n')
        if t and t.fuzzy:
            f.write('#, fuzzy\n')
        if e.context:
            f.write(f'msgctxt {po_quote(e.context)}\n')
        f.write(f'msgid {po_quote(e.msgid)}\n')
        if e.plural:
            f.write(f'msgid_plural {po_quote(e.plural)}\n')
            strs = (t.strs if t else []) + ['', '', '']
            n = int(PLURAL_HEADER_N.get(LANG_CURRENT[0], 2))
            for i in range(n):
                f.write(f'msgstr[{i}] {po_quote(strs[i])}\n')
        else:
            f.write(f'msgstr {po_quote(t.strs[0] if t and t.strs else "")}\n')


PLURAL_HEADER_N = {'zh': 1, 'ja': 1, 'ru': 3, 'pl': 3}
LANG_CURRENT = ['']


def render_pot(entries):
    import io
    f = io.StringIO()
    f.write('# SPDX-License-Identifier: MIT\n')
    f.write('# MEVR\'s translatable text: generated by tools/i18n.py extract, never edited by hand.\n')
    f.write('msgid ""\nmsgstr ""\n"Content-Type: text/plain; charset=UTF-8\\n"\n')
    LANG_CURRENT[0] = ''
    write_entries(f, entries)
    return f.getvalue()


def render_po(code, header, entries, translations):
    import io
    f = io.StringIO()
    f.write('# SPDX-License-Identifier: MIT\n')
    f.write(f'# MEVR in {LANGUAGE_NAMES.get(code, code)}. Kept in line with mevr.pot by tools/i18n.py update; translate the msgstr lines.\n')
    if not header:
        header = (f'Language: {code}\nContent-Type: text/plain; charset=UTF-8\nPlural-Forms: {PLURAL_FORMS.get(code, "nplurals=2; plural=(n != 1);")}\n')
    f.write('msgid ""\nmsgstr ""\n')
    for line in header.split('\n'):
        if line:
            f.write('"' + line.replace('"', '\\"') + '\\n"\n')
    LANG_CURRENT[0] = code
    write_entries(f, entries, translations)
    return f.getvalue()


def catalogs():
    return sorted(n[:-3] for n in os.listdir(LANG_DIR) if n.endswith('.po')) if os.path.isdir(LANG_DIR) else []


# ---------------------------------------------------------------------------------------------------- checks

PLACEHOLDER = re.compile(r'\{\{.*?\}\}|\{\d+(?::[^}]*)?\}')
TAG = re.compile(r'</?([a-zA-Z]+)[^>]*>')


def problems(e, t):
    out = []
    for s in t.strs:
        if not s:
            continue
        src = e.plural + ' ' + e.msgid if e.plural else e.msgid
        want = sorted(set(PLACEHOLDER.findall(src)))
        got = sorted(set(PLACEHOLDER.findall(s)))
        if want != got and not (e.plural and set(got) <= set(want)):
            out.append(f'placeholders {want} became {got}')
        if sorted(TAG.findall(e.msgid)) != sorted(TAG.findall(s)):
            out.append('inline tags differ')
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('command', choices=('extract', 'update', 'check', 'stats', 'todo', 'fill'))
    ap.add_argument('rest', nargs='*')
    ap.add_argument('--limit', type=int, default=0)
    ap.add_argument('--offset', type=int, default=0)
    args = ap.parse_args()

    if args.command in ('todo', 'fill'):
        import json
        if not args.rest:
            ap.error('give the catalog code')
        code = args.rest[0]
        path = os.path.join(LANG_DIR, code + '.po')
        header, old = read_po(path)
        if args.command == 'todo':
            todo = [t for t in old if not any(t.strs) and not t.context]
            todo = todo[args.offset:args.offset + args.limit] if args.limit else todo[args.offset:]
            sys.stdout.reconfigure(encoding='utf-8')
            print(json.dumps({t.msgid: ([''] * PLURAL_HEADER_N.get(code, 2) if t.plural else '') for t in todo},
                             ensure_ascii=False, indent=1))
            return 0
        by_id = {t.msgid: t for t in old if not t.context}
        filled = 0
        for name in args.rest[1:]:
            for msgid, value in json.load(open(name, encoding='utf-8')).items():
                t = by_id.get(msgid)
                if t is None:
                    print(f'not in {code}.po: {msgid[:80]!r}')
                    continue
                t.strs = list(value) if isinstance(value, list) else [value]
                t.fuzzy = False
                filled += 1
        entries = extract()
        translations = {t.key: t for t in old}
        with open(path, 'w', encoding='utf-8', newline='\n') as f:
            f.write(render_po(code, header, entries, translations))
        print(f'{code}.po: {filled} filled')
        return 0

    entries = extract()
    pot_text = render_pot(entries)
    if args.command in ('extract', 'update'):
        os.makedirs(LANG_DIR, exist_ok=True)
        with open(POT, 'w', encoding='utf-8', newline='\n') as f:
            f.write(pot_text)
        print(f'{os.path.relpath(POT, ROOT)}: {len(entries)} strings')
    if args.command == 'update':
        keys = {e.key for e in entries}
        for code in catalogs():
            path = os.path.join(LANG_DIR, code + '.po')
            header, old = read_po(path)
            translations = {t.key: t for t in old}
            gone = [t for t in old if t.key not in keys and any(t.strs)]
            new = sum(1 for e in entries if e.key not in translations)
            with open(path, 'w', encoding='utf-8', newline='\n') as f:
                f.write(render_po(code, header, entries, translations))
            print(f'{code}.po: {new} new, {len(gone)} dropped')
            for t in gone:
                print(f'  dropped: {t.msgid[:80]!r}')
    if args.command in ('check', 'stats'):
        failed = False
        if args.command == 'check':
            if not os.path.exists(POT) or open(POT, encoding='utf-8').read() != pot_text:
                print('mevr.pot is stale: run python tools/i18n.py update')
                failed = True
        keys = {e.key: e for e in entries}
        for code in catalogs():
            _, old = read_po(os.path.join(LANG_DIR, code + '.po'))
            have = {t.key: t for t in old}
            missing = [k for k in keys if k not in have]
            extra = [k for k in have if k not in keys]
            done = sum(1 for k, t in have.items() if k in keys and any(t.strs) and not t.fuzzy)
            if args.command == 'stats':
                print(f'{code}: {done}/{len(keys)} translated')
                continue
            if missing or extra:
                print(f'{code}.po: {len(missing)} strings missing, {len(extra)} gone: run python tools/i18n.py update')
                failed = True
            for k, t in have.items():
                if k in keys:
                    for p in problems(keys[k], t):
                        print(f'{code}.po: {k[1][:60]!r}: {p}')
                        failed = True
        if args.command == 'check':
            print('i18n: FAILED' if failed else f'i18n: ok ({len(entries)} strings, catalogs {", ".join(catalogs()) or "none"})')
        return 1 if failed else 0
    return 0


if __name__ == '__main__':
    sys.exit(main())
