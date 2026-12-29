#!/usr/bin/env python3
"""Compile decks/decks.txt into a C header. Standard library only.

    gen_decks.py decks/decks.txt out.h

"# Group|rrggbb" starts a group, "= Deck|emoji|k" a deck (k: fit for a family mix), then words
separated by ";". A repeated word within a deck, or one too long for the screen, is an error."""
import re, sys, unicodedata

MAX_CHARS = 40


def parse(path):
    groups, decks = [], []
    for n, line in enumerate(open(path, encoding='utf-8'), 1):
        line = unicodedata.normalize('NFC', line.strip())
        if not line:
            continue
        if line.startswith('#'):
            name, color = line[1:].split('|')
            groups.append((name.strip(), int(color, 16)))
        elif line.startswith('='):
            name, emoji, flag = line[1:].split('|')
            decks.append(dict(name=name.strip(), emoji=emoji, kids=flag == 'k', group=len(groups) - 1, words=[]))
        else:
            for word in (w.strip() for w in line.split(';')):
                deck = decks[-1]
                if not word or len(word) > MAX_CHARS or '|' in word:
                    sys.exit(f'{path}:{n}: bad word {word!r}')
                if word.casefold() in (w.casefold() for w in deck['words']):
                    sys.exit(f'{path}:{n}: {word!r} is twice in {deck["name"]}')
                deck['words'].append(word)
    return groups, decks


def quote(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def main():
    groups, decks = parse(sys.argv[1])
    total = sum(len(d['words']) for d in decks)
    out = ['/* Made by tools/gen_decks.py from decks/decks.txt. */',
           f'enum {{ GROUPS = {len(groups)}, DECKS = {len(decks)}, WORDS = {total} }};',
           'static const struct { const char *name; unsigned color; } group_info[GROUPS] = {']
    out += [f'    {{{quote(n)}, 0x{c:06x}}},' for n, c in groups]
    out += ['};', 'static const struct { const char *name; unsigned short first, count; unsigned char group, kids; }',
            '    deck_info[DECKS] = {']
    first = 0
    for d in decks:
        out.append(f'    {{{quote(d["name"])}, {first}, {len(d["words"])}, {d["group"]}, {int(d["kids"])}}},')
        first += len(d['words'])
    out += ['};', '/* NUL-ended, one after another */', 'static const char deck_text[] =']
    offsets, at = [], 0
    for d in decks:
        for w in d['words']:
            offsets.append(at)
            at += len(w.encode()) + 1
            out.append(f'    {quote(w)} "\\0"')
    out += ['    ;', 'static const unsigned deck_word[WORDS] = {']
    out += ['    ' + ','.join(map(str, offsets[i:i + 16])) + ',' for i in range(0, total, 16)]
    out += ['};', '']
    open(sys.argv[2], 'w', encoding='utf-8').write('\n'.join(out))
    print(f'{len(groups)} groups, {len(decks)} decks, {total} words')


if __name__ == '__main__':
    main()
