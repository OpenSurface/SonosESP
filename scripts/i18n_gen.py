"""Turns translations/*.json into src/i18n_table.inc, which src/i18n.cpp includes.

Runs before every build (extra_scripts in platformio.ini). By hand:

    python scripts/i18n_gen.py

A language is one file, translations/<code>.json. Adding the file is enough:
the panel lists it in Settings > System > Language. en.json holds every text
and is the one to copy. A text that is missing, empty or still the English
shows in English. tools/i18n_check.py does the full check; this only refuses
what would break the build or crash the panel (a %d that became a %s).
"""
import io
import json
import os
import re
import sys

FOLDER = 'translations'
OUT = 'src/i18n_table.inc'


class TranslationError(Exception):
    pass


def _pairs(path):
    def hook(pairs):
        seen = set()
        for k, _ in pairs:
            if k in seen:
                raise TranslationError('%s: "%s" is in there twice' % (path, k))
            seen.add(k)
        return dict(pairs)
    return hook


def shown(key):
    """The English on the screen: the key without its "context|"."""
    return key.split('|', 1)[-1]


def placeholders(s):
    return re.findall(r'%[-0-9.]*l*[a-zA-Z%]', s)


def load(root):
    """[(code, name, {key: text}, path)], English first, then by name."""
    langs = []
    for f in sorted(os.listdir(os.path.join(root, FOLDER))):
        if not f.endswith('.json'):
            continue
        path = FOLDER + '/' + f
        code = f[:-5]
        if not re.fullmatch(r'[a-z]{2,3}(-[a-z]{2,4})?', code):
            raise TranslationError('%s: name the file after the language code, such as sv.json' % path)
        try:
            with io.open(os.path.join(root, path), encoding='utf-8-sig') as fh:
                data = json.load(fh, object_pairs_hook=_pairs(path))
        except ValueError as e:
            raise TranslationError('%s: not valid JSON, often a missing comma or quote: %s' % (path, e))
        if not isinstance(data, dict):
            raise TranslationError('%s: must start with { like en.json' % path)
        name = data.pop('language', '')
        if not isinstance(name, str) or not name.strip():
            raise TranslationError('%s: "language" must be the language\'s own name, such as "Svenska"' % path)
        texts = {}
        for group, part in data.items():
            if not isinstance(part, dict):
                raise TranslationError('%s: "%s" must be a group of texts, as in en.json' % (path, group))
            for k, v in part.items():
                if not isinstance(v, str):
                    raise TranslationError('%s: "%s" must have a text in quotes' % (path, k))
                if k in texts:
                    raise TranslationError('%s: "%s" is in there twice' % (path, k))
                if v and placeholders(v) != placeholders(k):
                    raise TranslationError('%s: "%s" must keep %s, in the same order' % (
                        path, k, ' '.join(placeholders(k)) or 'no % signs'))
                texts[k] = v
        langs.append((code, name, texts, path))
    if not any(x[0] == 'en' for x in langs):
        raise TranslationError('%s/en.json is missing' % FOLDER)
    return sorted(langs, key=lambda x: (x[0] != 'en', x[1].casefold()))


def c_string(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


def generate(root):
    langs = load(root)
    lines = ['// Made by scripts/i18n_gen.py from translations/*.json. Do not edit.',
             '#define UI_LANG_COUNT %d' % len(langs),
             'static const char* const CODES[UI_LANG_COUNT] = { %s };' % ', '.join(c_string(x[0]) for x in langs),
             'static const char* const NAMES[UI_LANG_COUNT] = { %s };' % ', '.join(c_string(x[1]) for x in langs),
             'typedef struct { const char* s[UI_LANG_COUNT]; } I18nRow;',
             'static const I18nRow ROWS[] = {']
    for key in langs[0][2]:
        cols = [key]
        for _, _, texts, _ in langs[1:]:
            t = texts.get(key, '')
            cols.append('' if t == shown(key) else t)
        lines.append('{ { %s } },' % ', '.join(c_string(c) for c in cols))
    lines.append('};')
    new = '\n'.join(lines) + '\n'
    out = os.path.join(root, OUT)
    old = None
    if os.path.exists(out):
        with io.open(out, encoding='utf-8', newline='') as f:
            old = f.read()
    if new != old:      # untouched when nothing changed, so nothing recompiles
        with io.open(out, 'w', encoding='utf-8', newline='') as f:
            f.write(new)
    return langs


try:
    Import('env')       # noqa: F821  (PlatformIO)
except NameError:
    env = None

if env is not None:
    try:
        _langs = generate(env.subst('$PROJECT_DIR'))
        print('[i18n] languages: ' + ' '.join(x[0] for x in _langs))
    except TranslationError as e:
        sys.stderr.write('[i18n] %s\n' % str(e).encode('ascii', 'backslashreplace').decode())
        env.Exit(1)
elif __name__ == '__main__':
    try:
        print('languages: ' + ' '.join(x[0] for x in generate(
            os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))))
    except TranslationError as e:
        sys.exit(str(e).encode('ascii', 'backslashreplace').decode())
