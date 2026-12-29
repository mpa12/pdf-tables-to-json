"""Check paired Markdown pages, local links and executable examples without network access."""

import argparse
import hashlib
import os
import re
import sys
from collections import Counter
from pathlib import Path
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
DOCS = ROOT / 'docs'
RU = DOCS / 'ru'
FENCE = re.compile(r'^```[^\n]*\n.*?^```[ \t]*$', re.M | re.S)
LINK = re.compile(r'\]\(([^)\s]+)\)')


def pages():
    pairs = {base / 'README.md': base / 'README.ru.md' for base in (ROOT, ROOT / 'tests')}
    for path in DOCS.rglob('*.md'):
        if path.is_relative_to(RU):
            pairs[DOCS / path.relative_to(RU)] = path
        else:
            pairs[path] = RU / path.relative_to(DOCS)
    return pairs


def headings(text):
    # GitHub keeps Unicode letters, digits, hyphens and underscores in heading IDs.
    used = set()
    for title in re.findall(r'^#{1,6} +(.+)$', FENCE.sub('', text), re.M):
        base = re.sub(r'[^\w -]', '', title.strip().lower()).replace(' ', '-')
        anchor = base
        number = 0
        while anchor in used:
            number += 1
            anchor = f'{base}-{number}'
        used.add(anchor)
        yield anchor


def examples(text):
    inline = re.findall(r'`([^`\n]+)`', FENCE.sub('', text))
    return FENCE.findall(text), Counter(inline)


def check(changed):
    pairs = pages()
    errors = []
    texts = {}
    anchors = {}
    for path in [*pairs, *pairs.values()]:
        if not path.is_file():
            errors.append(f'{path.relative_to(ROOT)}: missing documentation page')
            continue
        text = path.read_text(encoding='utf-8')
        texts[path] = text
        anchors[path] = set(headings(text)) | set(re.findall(r'<a id="([^"]+)"', text))
        if len(re.findall(r'^```', text, re.M)) != 2 * len(FENCE.findall(text)):
            errors.append(f'{path.relative_to(ROOT)}: unmatched code fence')

    for en, ru in pairs.items():
        if en not in texts or ru not in texts:
            continue
        if (en in changed) != (ru in changed):
            other = ru if en in changed else en
            print(f'::warning file={other.relative_to(ROOT)}::Only one language changed. Check the translation.')
        if examples(texts[en]) != examples(texts[ru]):
            errors.append(f'{ru.relative_to(ROOT)}: code blocks, commands or options differ from English')
        for path, other in [(en, ru), (ru, en)]:
            rel = path.relative_to(ROOT)
            dest = os.path.relpath(other, path.parent)
            switch = (f'**English** · [Русский]({dest})' if path == en else f'[English]({dest}) · **Русский**')
            text = texts[path]
            if not text.startswith('# ') or text.splitlines()[2:3] != [switch]:
                errors.append(f'{rel}: expected language switch: {switch}')
            for raw in LINK.findall(FENCE.sub('', text)):
                url = urlsplit(raw)
                if url.scheme or url.netloc:
                    continue
                target = (path.parent / unquote(url.path)).resolve() if url.path else path
                if not target.is_relative_to(ROOT) or not target.exists():
                    errors.append(f'{rel}: broken link: {raw}')
                elif url.fragment and unquote(url.fragment) not in anchors.get(target, set()):
                    errors.append(f'{rel}: unknown anchor: {raw}')
                elif target in texts and target != other and (path in pairs) != (target in pairs):
                    errors.append(f'{rel}: link crosses languages: {raw}')

    for directory in (DOCS / 'benchmark', RU / 'benchmark'):
        sums = directory / 'SHA256SUMS'
        files = sorted(p for p in directory.rglob('*') if p.is_file() and p != sums)
        expected = ''.join(f'{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(directory)}\n' for p in files)
        if not sums.is_file() or sums.read_text(encoding='utf-8') != expected:
            errors.append(f'{directory.relative_to(ROOT)}: benchmark checksums do not match')
    if errors:
        raise SystemExit('\n'.join(errors))
    print(f'Checked {len(pairs)} English/Russian page pairs, links, code examples and benchmark checksums.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--changed', action='store_true', help='read NUL-separated changed paths from stdin')
    paths = sys.stdin.buffer.read().split(b'\0') if parser.parse_args().changed else []
    check({ROOT / os.fsdecode(name) for name in paths if name})
