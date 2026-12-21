# Draws the three icons (python make.py). The .ico files are kept in the repo; run this only to change them.
from pathlib import Path
from PIL import Image, ImageDraw

N = 1024
here = Path(__file__).parent


def tile(top, bottom):
    """A rounded square, shaded top to bottom, on a clear canvas."""
    shade = Image.new('RGBA', (1, N))
    for y in range(N):
        k = y / (N - 1)
        shade.putpixel((0, y), tuple(int(a + (b - a) * k) for a, b in zip(top, bottom)) + (255,))
    mask = Image.new('L', (N, N), 0)
    ImageDraw.Draw(mask).rounded_rectangle((40, 40, N - 41, N - 41), 225, fill=255)
    out = Image.new('RGBA', (N, N))
    out.paste(shade.resize((N, N)), (0, 0), mask)
    return out


def save(img, name):
    img.resize((256, 256), Image.LANCZOS).save(here / f'{name}.ico', sizes=[(s, s) for s in (16, 20, 24, 32, 40, 48, 64, 128, 256)])
    img.resize((256, 256), Image.LANCZOS).save(here / f'{name}.png')


# UtilMax: two switches, one on and one off
i = tile((58, 63, 78), (24, 26, 33)); d = ImageDraw.Draw(i)
d.rounded_rectangle((212, 262, 812, 482), 110, fill=(48, 209, 88)); d.ellipse((612, 282, 792, 462), fill='white')
d.rounded_rectangle((212, 542, 812, 762), 110, fill=(112, 118, 134)); d.ellipse((232, 562, 412, 742), fill='white')
save(i, 'utilmax')

# DockIt: apps on a bar, the middle one lifted
i = tile((92, 128, 255), (44, 58, 176)); d = ImageDraw.Draw(i)
d.rounded_rectangle((152, 560, 872, 800), 84, fill=(20, 24, 60))
d.rounded_rectangle((208, 604, 360, 756), 42, fill=(255, 176, 58)); d.rounded_rectangle((664, 604, 816, 756), 42, fill=(64, 214, 122))
d.rounded_rectangle((398, 408, 626, 636), 60, fill='white'); d.ellipse((490, 700, 534, 744), fill='white')
save(i, 'dockit')

# ColourPicker: a magnifier over four colours
i = tile((250, 250, 253), (214, 219, 230)); d = ImageDraw.Draw(i)
d.line((640, 640, 812, 812), fill=(38, 42, 54), width=104); d.ellipse((760, 760, 864, 864), fill=(38, 42, 54))
box = (196, 196, 716, 716); d.ellipse((152, 152, 760, 760), fill=(38, 42, 54))
for start, colour in ((180, (255, 86, 74)), (270, (255, 190, 48)), (0, (52, 199, 106)), (90, (46, 134, 255))):
    d.pieslice(box, start, start + 90, fill=colour)
d.rounded_rectangle((408, 408, 504, 504), 20, outline='white', width=22)
save(i, 'picker')
print('icons drawn')
