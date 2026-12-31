# Renders printable ASCII into an 8x16 bitmap font header.
from PIL import Image, ImageDraw, ImageFont
import glob
f = ImageFont.truetype(glob.glob('/usr/share/fonts/**/DejaVuSansMono.ttf', recursive=True)[0], 13)
rows = []
for c in range(32, 127):
    im = Image.new('1', (8, 16), 0)
    ImageDraw.Draw(im).text((0, 0), chr(c), font=f, fill=1)
    rows.append('{' + ','.join(str(sum(1 << x for x in range(8) if im.getpixel((x, y)))) for y in range(16)) + '}')
open('src/font.h', 'w').write('// Generated from DejaVu Sans Mono (see docs/LICENSES.md).\nstatic const unsigned char FONT[95][16] = {\n' + ',\n'.join(rows) + '\n};\n')
# Large anti-aliased glyphs (32x64, 8-bit coverage) for sized text.
big = ImageFont.truetype(glob.glob('/usr/share/fonts/**/DejaVuSansMono.ttf', recursive=True)[0], 52)
out = []
for c in range(32, 127):
    im = Image.new('L', (32, 64), 0)
    ImageDraw.Draw(im).text((0, 0), chr(c), font=big, fill=255)
    out.append('{' + ','.join(map(str, im.tobytes())) + '}')
open('src/bigfont.h', 'w').write('// Generated from DejaVu Sans Mono (see docs/LICENSES.md).\nstatic const unsigned char BIGFONT[95][2048] = {\n' + ',\n'.join(out) + '\n};\n')
