#!/usr/bin/env python3
"""Draw gen/font.h, gen/emoji.h and the three icons. Needs Pillow with Raqm, and:

    gen_art.py Baloo2[wght].ttf NotoColorEmoji.ttf

Only needed after a change to the look or to a deck's emoji; the results are committed.

Fonts are 4-bit coverage, run-length packed: a byte is level << 4 | run - 1.
An emoji is 15 colours and 40 x 40 4-bit pixels, already blended onto its deck's colour (index 0)."""
import os, sys
from PIL import Image, ImageDraw, ImageFont
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_decks import parse

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
ASCII = [chr(c) for c in range(32, 127)]
VIET = 'ăâđêôơưĂÂĐÊÔƠƯ' + ''.join(chr(c) for c in range(0x1ea0, 0x1efa))
LATIN = ASCII + [chr(c) for c in range(0xa1, 0x17f) if c != 0xad] + list('ơưƠƯșțȘȚ') + \
    [chr(c) for c in range(0x1ea0, 0x1efa)] + list('–—‘’“”…€')
SIZES = [(74, ASCII), (54, LATIN), (40, LATIN), (34, LATIN), (28, LATIN), (20, LATIN), (16, LATIN)]
EMOJI = 40


def font(path, px, weight):
    f = ImageFont.truetype(path, px)
    f.set_variation_by_axes([weight])
    return f


def rle(levels):
    out = bytearray()
    i = 0
    while i < len(levels):
        n = 1
        while n < 16 and i + n < len(levels) and levels[i + n] == levels[i]:
            n += 1
        out.append(levels[i] << 4 | n - 1)
        i += n
    return out


def c_bytes(data):
    return '\n'.join('    ' + ','.join(map(str, data[i:i + 32])) + ',' for i in range(0, len(data), 32))


def fonts(path):
    out = ['/* Baloo 2 (SIL Open Font License 1.1), drawn by tools/gen_art.py. */',
           'struct glyph { unsigned short code; unsigned char w, h; signed char left, top; unsigned char advance; unsigned at; };']
    table, blob = [], bytearray()
    for px, chars in SIZES:
        f = font(path, px, 700 if px > 20 else 600)
        cap = f.getbbox('H', anchor='ls')
        rows = []
        for ch in sorted(set(chars)):
            if f.getmask(ch).getbbox() is None and ch != ' ':
                continue
            x0, y0, x1, y1 = f.getbbox(ch, anchor='ls')
            im = Image.new('L', (max(1, x1 - x0 + 2), max(1, y1 - y0 + 2)))
            ImageDraw.Draw(im).text((1 - x0, 1 - y0), ch, font=f, fill=255, anchor='ls')
            box = im.getbbox() or (0, 0, 0, 0)
            im = im.crop(box)
            data = rle([min(15, (p + 8) // 17) for p in im.tobytes()]) if box[2] else b''
            rows.append(f'{{{ord(ch)},{box[2] - box[0]},{box[3] - box[1]},{x0 - 1 + box[0] if box[2] else 0},'
                        f'{y0 - 1 + box[1] if box[2] else 0},{round(f.getlength(ch))},{len(blob)}}}')
            blob += data
        out.append(f'static const struct glyph font{px}[] = {{')
        out += ['    ' + ','.join(rows[i:i + 6]) + ',' for i in range(0, len(rows), 6)]
        out.append('};')
        table.append(f'    {{font{px}, {len(rows)}, {px}, {-cap[1]}}},')
    out += [f'static const unsigned char font_data[{len(blob)}] = {{', c_bytes(blob), '};',
            f'enum {{ FONTS = {len(SIZES)} }};',
            '/* largest first; cap: the height of a capital */',
            'static const struct { const struct glyph *glyph; unsigned short count; unsigned char px, cap; } fonts[FONTS] = {',
            *table, '};', '']
    open(os.path.join(ROOT, 'gen/font.h'), 'w').write('\n'.join(out))
    print('font', len(blob))


def picture(path, emoji, px):
    f = ImageFont.truetype(path, 109, layout_engine=ImageFont.Layout.RAQM)
    im = Image.new('RGBA', (180, 180), (0, 0, 0, 0))
    ImageDraw.Draw(im).text((20, 20), emoji, font=f, embedded_color=True)
    box = im.getbbox()
    if not box:
        sys.exit(f'no picture for {emoji}')
    im = im.crop(box)
    side = max(im.size)
    sq = Image.new('RGBA', (side, side), (0, 0, 0, 0))
    sq.alpha_composite(im, ((side - im.width) // 2, (side - im.height) // 2))
    return sq.resize((px, px), Image.LANCZOS)


def emoji(path):
    groups, decks = parse(os.path.join(ROOT, 'decks/decks.txt'))
    items = [(d['emoji'], groups[d['group']][1]) for d in decks]
    items += [('🌟', 0x5b4bb7), ('🎈', 0x5b4bb7), ('🎲', 0x5b4bb7), ('🧩', 0x5b4bb7), ('✏️', 0x44506b)]
    pal, pix = [], bytearray()
    for e, color in items:
        rgb = (color >> 16, color >> 8 & 255, color & 255)
        im = picture(path, e, EMOJI)
        flat = Image.new('RGBA', im.size, rgb + (255,))
        flat.alpha_composite(im)
        flat = flat.convert('RGB')
        q = flat.quantize(15, method=Image.MEDIANCUT, dither=Image.NONE)
        p = (q.getpalette() + [0] * 45)[:45]
        colors = [color] + [p[i] << 16 | p[i + 1] << 8 | p[i + 2] for i in range(0, 45, 3)]
        alpha = im.getchannel('A').tobytes()
        v = [0 if a < 8 else i + 1 for i, a in zip(q.tobytes(), alpha)]
        pal.append(colors)
        pix += bytes(v[i] | v[i + 1] << 4 for i in range(0, len(v), 2))
    out = ['/* Noto Color Emoji (SIL Open Font License 1.1), drawn by tools/gen_art.py:',
           ' * a picture for each deck, then the mixes and an own deck. */',
           f'enum {{ EMOJI = {EMOJI}, PICTURES = {len(items)} }};',
           'static const unsigned emoji_colors[PICTURES][16] = {']
    out += ['    {' + ','.join(map(hex, c)) + '},' for c in pal]
    out += ['};', 'static const unsigned char emoji_pixels[PICTURES][EMOJI * EMOJI / 2] = {']
    n = EMOJI * EMOJI // 2
    out += ['    {\n' + c_bytes(pix[i * n:(i + 1) * n]) + '\n    },' for i in range(len(items))]
    out += ['};', '']
    open(os.path.join(ROOT, 'gen/emoji.h'), 'w').write('\n'.join(out))
    print('emoji', len(pix))


def icons(path):
    """A card held up to a face: the word is hidden from the player."""
    s = 960
    im = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((0, 0, s - 1, s - 1), 210, fill=(232, 80, 91, 255))
    d.ellipse((190, 300, 770, 880), fill=(255, 205, 74, 255))
    for x in (370, 590):
        d.ellipse((x - 38, 590, x + 38, 680), fill=(58, 34, 60, 255))
    d.chord((350, 640, 610, 820), 10, 170, fill=(58, 34, 60, 255))
    card = Image.new('RGBA', (760, 380), (0, 0, 0, 0))
    c = ImageDraw.Draw(card)
    c.rounded_rectangle((0, 0, 759, 379), 70, fill=(255, 255, 255, 255))
    c.text((380, 215), '?', font=font(path, 400, 800), fill=(91, 75, 183, 255), anchor='mm')
    card = card.rotate(6, expand=True, resample=Image.BICUBIC)
    im.alpha_composite(card, ((s - card.width) // 2, 95))
    for name, px in (('icon.png', 52), ('icon-40.png', 40), ('pane.png', 96)):
        im.resize((px, px), Image.LANCZOS).save(os.path.join(ROOT, name), optimize=True)


if __name__ == '__main__':
    fonts(sys.argv[1])
    emoji(sys.argv[2])
    icons(sys.argv[1])
