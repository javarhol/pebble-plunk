# Draws the hour digits and writes them to src/c/glyphs.h as 1-bit pictures.
# Needs: pip install playwright && playwright install chromium
import os
from playwright.sync_api import sync_playwright
JS = r'''()=>{
const G={0:[60,'M0 30A30 30 0 0 1 60 30V70A30 30 0 0 1 0 70Z'],1:[26,'M0 20L26 0V100'],2:[60,'M0 30A30 30 0 0 1 60 30C60 56 0 72 0 100H62'],3:[58,'M3 14A27 25 0 1 1 28 47A30 27 0 1 1 0 84'],4:[66,'M48 100V0L0 70H68'],5:[60,'M56 0H8L4 46A31 31 0 1 1 0 84'],6:[60,'M46 0C20 18 0 45 0 70A30 30 0 1 0 60 70A30 30 0 1 0 0 70'],7:[60,'M0 0H60L22 100'],8:[60,'M30 0A25 23 0 1 1 29.9 0ZM30 46A30 27 0 1 1 29.9 46Z'],9:[60,'M14 100C40 82 60 55 60 30A30 30 0 1 0 0 30A30 30 0 1 0 60 30']};
const out=[];
for(const [sw,sx,h] of [[21,.9,80],[16,.56,76]]) for(let n=0;n<10;n++){
 const w=Math.round(G[n][0]*sx+sw)+2*PAD,H=h+sw+2*PAD,c=document.createElement('canvas');c.width=w;c.height=H;
 const x=c.getContext('2d');x.lineCap=x.lineJoin='round';x.lineWidth=sw;
 const p=new Path2D();p.addPath(new Path2D(G[n][1]),new DOMMatrix([sx,0,0,h/100,sw/2+PAD,sw/2+PAD]));x.stroke(p);
 const d=x.getImageData(0,0,w,H).data,b=[];
 for(let r=0;r<H;r++)for(let q=0;q<w;q+=8){let v=0;for(let k=0;k<8&&q+k<w;k++)if(d[(r*w+q+k)*4+3]>127)v|=1<<k;b.push(v)}
 out.push([w,H,b])}
return out}'''.replace('PAD', '3')
with sync_playwright() as p:
    page = p.chromium.launch().new_page()
    glyphs = page.evaluate(JS)
here = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(here, '../src/c/glyphs.h'), 'w') as f:
    f.write('// Made by tools/make_glyphs.py. Do not edit by hand.\n#pragma once\n#include <stdint.h>\n\n'
            '#define GLYPH_PAD 3\ntypedef struct { uint8_t w, h; const uint8_t *bits; } Glyph;\n\n')
    for i, (w, h, b) in enumerate(glyphs):
        f.write('static const uint8_t B%d[] = {%s};\n' % (i, ','.join(map(str, b))))
    f.write('\n// [0]: a digit on its own. [1]: narrower, for pairs.\nstatic const Glyph GLYPHS[2][10] = {\n')
    for s in (0, 1):
        f.write('  {%s},\n' % ', '.join('{%d, %d, B%d}' % (*glyphs[s*10+n][:2], s*10+n) for n in range(10)))
    f.write('};\n')
