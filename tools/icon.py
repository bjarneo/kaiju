#!/usr/bin/env python3
"""Write src/icon_data.blood, the app icon for the icon sets of Omarchy: python3 tools/icon.py

Omarchy fills in the colors of the theme at each {{ icon_... }}. Each set has its own style:
papercraft is a tile with a shadow, arcade has 16 by 16 pixels, and cutout is paper that somebody cut by hand.
"""
import math
import os
import random
import re

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
PLAIN = open(os.path.join(ROOT, 'assets/org.omarchy.kaiju.svg')).read()
BODY, *EYES = (p + 'Z' for p in re.search(r' d="([^"]+)"', PLAIN)[1].split('Z') if p)
EYES = ''.join(EYES)
NOTE = 'Kaiju writes this file. To keep a drawing of your own, remove this line.'


def svg(box, desc, parts):
    return f"<svg xmlns='http://www.w3.org/2000/svg' width='512' height='512' viewBox='{box}'>\n  <!-- {NOTE} -->\n  <title>Kaiju</title>\n  <desc>{desc}</desc>\n{parts}</svg>\n"


def path(color, d, more=''):
    fill = color if color.startswith('url') else '{{ icon_%s }}' % color
    return f"<path fill='{fill}' {more}d='{d}'/>\n"


def corners(d):
    """The corners of each part of a path of M, H and V steps."""
    parts, x, y = [], 0, 0
    for step, numbers in re.findall(r'([MHV])([\d ]+)', d):
        if step == 'M':
            x, y = map(int, numbers.split())
            parts.append([])
        elif step == 'H':
            x = int(numbers)
        else:
            y = int(numbers)
        parts[-1].append((x, y))
    return parts


def papercraft():
    shadow = path('shadow', BODY, "stroke='{{ icon_shadow }}' transform='translate(0 7)' ")
    body = path('url(#main)', BODY, "stroke='url(#main)' ")
    return svg('0 0 512 512', 'The monster of Kaiju on a tile, with a hard shadow. Its eyes are a prompt and a cursor.', f"""  <defs>
    <linearGradient id='main' x1='0' y1='0' x2='1' y2='1'>
      <stop stop-color='{{{{ icon_main }}}}'/>
      <stop offset='1' stop-color='{{{{ icon_main_end }}}}'/>
    </linearGradient>
  </defs>
  <g transform='translate(256 256) scale(1.2) translate(-256 -256)'>
    <rect x='84' y='84' width='344' height='344' rx='26' fill='{{{{ icon_shadow }}}}' transform='translate(0 8)'/>
    <rect x='84' y='84' width='344' height='344' rx='26' fill='{{{{ icon_body }}}}' stroke='{{{{ icon_edge }}}}' stroke-width='3'/>
    <g transform='translate(256 254) scale(1.2) translate(-128 -128)' stroke-width='3' stroke-linejoin='round'>
      {shadow}      {body}      {path('mark', EYES)}    </g>
  </g>
""")


def arcade():
    def pixels(d):
        out, parts = '', corners(d)
        for row in range(16):
            y, x = row * 16 + 8, 0
            inside = [sum((a[0] > column * 16 + 8) and min(a[1], b[1]) < y < max(a[1], b[1]) for p in parts for a, b in zip(p, p[1:] + p[:1])) % 2 for column in range(17)]
            while x < 16:
                end = x
                while inside[end]:
                    end += 1
                if end > x:
                    out += f'M{32 + 28 * x} {32 + 28 * row}h{28 * (end - x)}v28h-{28 * (end - x)}z'
                x = end + 1
        return out
    parts = ''.join('  ' + path(color, pixels(d), "stroke='{{ icon_%s }}' shape-rendering='crispEdges' " % color) for color, d in (('main', BODY + EYES), ('mark', EYES)))
    return svg('0 0 512 512', 'The monster of Kaiju in pixels. Its eyes are a prompt and a cursor.', parts)


def cutout():
    rand = random.Random(7)

    def rough(points, step, amount):
        out, drift = [], (0.0, 0.0)
        for (x, y), (u, v) in zip(points, points[1:] + points[:1]):
            count = max(1, round(math.hypot(u - x, v - y) / step))
            for i in range(count):
                drift = tuple(.55 * d + rand.uniform(-amount, amount) for d in drift)
                out.append((round(x + (u - x) * i / count + drift[0]), round(y + (v - y) * i / count + drift[1])))
        return 'M' + 'L'.join(f'{x} {y}' for x, y in out) + 'z'

    def tile(a, b, r):
        turns = ((b - r, a + r, -90), (b - r, b - r, 0), (a + r, b - r, 90), (a + r, a + r, 180))
        return [(x + r * math.cos(math.radians(q + k)), y + r * math.sin(math.radians(q + k))) for x, y, q in turns for k in range(0, 91, 15)]

    def cut(x, y, u, v, width):
        """A cut of the knife, with 2 thin ends."""
        length, one, two = math.hypot(u - x, v - y), [], []
        nx, ny = -(v - y) / length, (u - x) / length
        for i in range(9):
            wide = width * math.sin(math.pi * i / 8) ** .8 * rand.uniform(.7, 1.1)
            bend = 14 * math.sin(math.pi * i / 8)
            px, py = x + (u - x) * i / 8 + nx * bend, y + (v - y) * i / 8 + ny * bend
            one.append((round(px + nx * wide), round(py + ny * wide)))
            two.append((round(px - nx * wide), round(py - ny * wide)))
        return 'M' + 'L'.join(f'{x} {y}' for x, y in one + two[::-1]) + 'z'

    def smaller(points, by):
        """Move each corner to the inside."""
        out, turn = [], 1 if sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(points, points[1:] + points[:1])) > 0 else -1
        for i, (x, y) in enumerate(points):
            (a, b), (u, v) = points[i - 1], points[(i + 1) % len(points)]
            one, two = math.hypot(x - a, y - b), math.hypot(u - x, v - y)
            out.append((x - turn * ((y - b) / one + (v - y) / two) * by, y + turn * ((x - a) / one + (u - x) / two) * by))
        return out

    place = lambda part: [(312 + (x - 128) * 1.86, 312 + (y - 126) * 1.86) for x, y in part]
    top = ((52, 168, 150, 58, 5), (64, 186, 196, 54, 7), (84, 186, 214, 66, 4), (66, 140, 118, 70, 3))
    low = ((452, 588, 574, 486, 7), (486, 586, 578, 512, 5), (428, 580, 520, 524, 4), (470, 556, 566, 452, 3))
    body, eyes = place(corners(BODY)[0]), [place(e) for e in corners(EYES)]
    layers = (
        ('paper', rough(tile(8, 616, 70), 16, 3.2)),
        ('contrast', rough(tile(34, 590, 50), 15, 3.0)),
        ('paper', ''.join(cut(*c) for c in top)),
        ('main', ''.join(cut(*c) for c in low) + rough(body, 13, 1.6)),
        ('contrast', ''.join(rough(e, 13, 1.4) for e in eyes)),
        ('mark', ''.join(rough(smaller(e, 7), 12, 1.2) for e in eyes)),
    )
    return svg('-56 -56 736 736', 'The monster of Kaiju, cut from paper by hand. Its eyes are a prompt and a cursor.', ''.join('  ' + path(*layer) for layer in layers))


with open(os.path.join(ROOT, 'src/icon_data.blood'), 'w') as f:
    f.write('/// The app icon, and its templates for the icon sets of Omarchy. `tools/icon.py` writes this file.\nnamespace kaiju\n')
    f.write(f'\npub const ICON_NOTE: str = "{NOTE}"\n')
    for name, text in ('PLAIN', PLAIN), ('PAPERCRAFT', papercraft()), ('ARCADE', arcade()), ('CUTOUT', cutout()):
        f.write('\npub const ICON_%s: str = "%s"\n' % (name, text.replace('"', '\\"')))
