#!/usr/bin/env python3
"""
The website's "What's new" page (docs/changelog.md) is drawn from one data
file, docs/.vitepress/theme/changelog.json. This script is the only thing that
should write that file besides a person editing an entry's wording.

    python scripts/changelog.py add new "Pinned favourites." "Star up to six ..."
    python scripts/changelog.py add fix "Cover art." "A cover skipped ..." --title "Headline for the release"
    python scripts/changelog.py release 2.7.0
    python scripts/changelog.py check

How a release gets onto the page, with nobody having to remember it:

  * While work lands, each change a person holding the panel would notice is
    added with `add`. It goes into the one entry whose version is null, shown
    on the page as "Next release - In testing".
  * `scripts/bump_version.py` calls release() on every stable bump. That gives
    the null entry the new version and today's date. If there is no null entry
    it writes one from the commit subjects since the last release, so a release
    is never missing from the page; reword that entry afterwards.
  * `check` runs in CI (code-quality.yml on every pull request, and
    auto-release.yml before anything is published). It fails when the version
    in version.json has no entry, so a hand-edited version cannot ship without
    one either.

Tags: new (a feature that was not there), better (something that works better
than before), fix (something that was wrong).
"""

import datetime
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DATA = ROOT / 'docs' / '.vitepress' / 'theme' / 'changelog.json'
VERSION_JSON = ROOT / 'version.json'
TAGS = ('new', 'better', 'fix')
STABLE = re.compile(r'^\d+\.\d+\.\d+$')

# Commit subjects that never describe something a user sees on the panel.
SKIP_SUBJECT = re.compile(
    r'^(merge\b|docs?\b|ci\b|chore\b|test\b|build\b|website\b|site\b|stale bot\b|release\b|v\d+\.\d+\.\d+)',
    re.IGNORECASE)
FIX_WORDS = re.compile(
    r'\b(fix|fixed|fixes|no longer|crash|crashed|hang|hung|froze|frozen|wrong|never|could not|did not|stuck|leak)\b',
    re.IGNORECASE)
NEW_WORDS = re.compile(r'\b(add|adds|added|new|introduce|introduces)\b', re.IGNORECASE)


def load():
    with open(DATA, 'r', encoding='utf-8') as f:
        return json.load(f)


def save(releases):
    # ensure_ascii=False keeps arrows and accents readable in the file; the
    # trailing newline keeps git from flagging the last line.
    with open(DATA, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(releases, f, indent=2, ensure_ascii=False)
        f.write('\n')


def version_key(v):
    return tuple(int(p) for p in v.split('.'))


def problems(releases):
    """Everything wrong with the file's structure, as a list of sentences."""
    out = []
    if not isinstance(releases, list) or not releases:
        return ['the file must be a non-empty list of releases']
    seen = set()
    last = None
    for n, r in enumerate(releases):
        where = f"entry {n + 1} ({r.get('version') if isinstance(r, dict) else '?'})"
        if not isinstance(r, dict):
            out.append(f'{where}: not an object')
            continue
        v = r.get('version')
        if v is None:
            if n != 0:
                out.append(f'{where}: the unreleased entry (version null) must be first')
        elif not isinstance(v, str) or not STABLE.match(v):
            out.append(f'{where}: version must be X.Y.Z or null')
        else:
            if v in seen:
                out.append(f'{where}: version listed twice')
            seen.add(v)
            if last is not None and version_key(v) >= version_key(last):
                out.append(f'{where}: releases must be newest first ({v} comes after {last})')
            last = v
            try:
                datetime.date.fromisoformat(r.get('date', ''))
            except (TypeError, ValueError):
                out.append(f'{where}: date must be YYYY-MM-DD')
        if not isinstance(r.get('title'), str) or not r['title'].strip():
            out.append(f'{where}: needs a title')
        if 'note' in r and (not isinstance(r['note'], str) or not r['note'].strip()):
            out.append(f'{where}: note must be text, or left out')
        items = r.get('items')
        if not isinstance(items, list) or not items:
            out.append(f'{where}: needs at least one item')
            continue
        for k, it in enumerate(items):
            if not isinstance(it, dict) or it.get('tag') not in TAGS:
                out.append(f'{where}, item {k + 1}: tag must be one of {", ".join(TAGS)}')
                continue
            for field in ('lead', 'text'):
                if not isinstance(it.get(field), str) or not it[field].strip():
                    out.append(f'{where}, item {k + 1}: needs {field}')
    return out


def current_version():
    with open(VERSION_JSON, 'r', encoding='utf-8') as f:
        return json.load(f)['version']


def git(*args):
    r = subprocess.run(['git', *args], cwd=ROOT, capture_output=True, text=True, encoding='utf-8')
    return r.stdout.strip() if r.returncode == 0 else ''


def items_from_commits():
    """One item per commit since version.json last changed, for a release that
    reaches the bump with no entry written. Better than a missing release, and
    the commit subjects in this repo are written as sentences; still, reword it."""
    since = git('log', '-1', '--format=%H', '--', 'version.json')
    rng = f'{since}..HEAD' if since else 'HEAD'
    subjects = git('log', '--no-merges', '--reverse', '--format=%s', rng).splitlines()
    items = []
    for s in subjects:
        s = s.strip()
        if not s or SKIP_SUBJECT.match(s):
            continue
        lead, sep, rest = s.partition(': ')
        if not sep or len(lead) > 40:
            lead, rest = 'Change', s
        rest = rest[:1].upper() + rest[1:]
        if not rest.endswith(('.', '!', '?')):
            rest += '.'
        tag = 'fix' if FIX_WORDS.search(s) else 'new' if NEW_WORDS.search(s) else 'better'
        items.append({'tag': tag, 'lead': lead.rstrip('.') + '.', 'text': rest})
    return items


def release(version, date=None):
    """Make sure `version` has an entry. Returns a one-line description of what
    was done. Called by bump_version.py on every stable bump."""
    if not STABLE.match(version):
        raise ValueError(f'{version} is not a stable version (X.Y.Z)')
    date = date or datetime.date.today().isoformat()
    releases = load()
    bad = problems(releases)
    if bad:
        raise ValueError('changelog.json is not valid:\n  ' + '\n  '.join(bad))

    if any(r['version'] == version for r in releases):
        return f'{version} is already on the What\'s new page'

    newest = next((r['version'] for r in releases if r['version'] is not None), None)
    if newest is not None and version_key(version) <= version_key(newest):
        raise ValueError(f'{version} is not newer than {newest}, the latest release on the page')

    if releases[0]['version'] is None:
        releases[0]['version'] = version
        releases[0]['date'] = date
        save(releases)
        return f'the "Next release" entry ({len(releases[0]["items"])} changes) is now {version}, dated {date}'

    items = items_from_commits()
    if not items:
        items = [{'tag': 'better', 'lead': 'Maintenance.', 'text': 'Small fixes and internal improvements.'}]
    releases.insert(0, {'version': version, 'date': date, 'title': f'Version {version}', 'items': items})
    save(releases)
    return (f'no "Next release" entry was written, so {version} got {len(items)} item(s) from the commit '
            f'subjects. REWORD the title and items in {DATA.relative_to(ROOT).as_posix()} before pushing')


def add(tag, lead, text, title=None):
    """Add one change to the unreleased entry, creating that entry if needed."""
    if tag not in TAGS:
        raise ValueError(f'tag must be one of {", ".join(TAGS)}')
    lead, text = lead.strip(), text.strip()
    if not lead or not text:
        raise ValueError('lead and text must not be empty')
    if not lead.endswith(('.', '!', '?')):
        lead += '.'
    releases = load()
    if releases[0]['version'] is not None:
        if not title:
            raise ValueError('there is no "Next release" entry yet: pass --title with a headline to start one')
        releases.insert(0, {'version': None, 'date': '', 'title': title, 'items': []})
    elif title:
        releases[0]['title'] = title
    entry = releases[0]
    if any(i['lead'] == lead for i in entry['items']):
        raise ValueError(f'the "Next release" entry already has an item named "{lead}"')
    # Keep the page's order: new, then better, then fixes.
    entry['items'].append({'tag': tag, 'lead': lead, 'text': text})
    entry['items'].sort(key=lambda i: TAGS.index(i['tag']))
    save(releases)
    return f'added to "Next release": [{tag}] {lead}'


def check():
    releases = load()
    bad = problems(releases)
    version = current_version()
    base = version.split('-')[0]
    if STABLE.match(version) and not any(isinstance(r, dict) and r.get('version') == version for r in releases):
        bad.append(
            f'version.json says {version}, but the What\'s new page has no entry for it. '
            f'Run: python scripts/changelog.py release {version}')
    if bad:
        print(f'[FAIL] {DATA.relative_to(ROOT).as_posix()}')
        for b in bad:
            print(f'  - {b}')
        return 1
    count = sum(len(r['items']) for r in releases)
    pending = len(releases[0]['items']) if releases[0]['version'] is None else 0
    print(f'[OK] What\'s new: {len(releases)} entries, {count} changes; version.json {version}'
          + (f'; {pending} change(s) waiting in "Next release"' if pending else '')
          + ('' if STABLE.match(version) else f' (nightly of {base}: no entry needed)'))
    return 0


def main(argv):
    # A Windows console is cp1252 by default and item text has arrows in it.
    # Only a real text stream can be switched; a stand-in for stdout (a test's
    # StringIO, for one) has no reconfigure() and needs none.
    reconfigure = getattr(sys.stdout, 'reconfigure', None)
    if callable(reconfigure):
        reconfigure(encoding='utf-8', errors='replace')
    if len(argv) >= 1 and argv[0] == 'check':
        return check()
    try:
        if len(argv) >= 2 and argv[0] == 'release':
            date = None
            if '--date' in argv:
                date = argv[argv.index('--date') + 1]
                datetime.date.fromisoformat(date)
            print('[OK] ' + release(argv[1], date))
            return 0
        if len(argv) >= 4 and argv[0] == 'add':
            title = argv[argv.index('--title') + 1] if '--title' in argv else None
            print('[OK] ' + add(argv[1], argv[2], argv[3], title))
            return 0
    except (ValueError, IndexError) as e:
        print(f'[FAIL] {e}')
        return 1
    print(__doc__)
    return 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
