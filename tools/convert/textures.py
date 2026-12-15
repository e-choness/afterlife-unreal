# WebP pictures to PNG, upside down: the web build uploads them bottom row first and the ported shaders keep its UVs.
# Usage: python3 textures.py <pictures> <export textures> <out>
import sys, os
from concurrent.futures import ProcessPoolExecutor
from PIL import Image
src, raw, out = sys.argv[1:4]
def one(rel):
    im = Image.open(os.path.join(src, rel)); im.load()
    im = im.convert('RGBA' if im.mode in ('RGBA', 'LA', 'P') else 'RGB')
    if im.mode == 'RGBA' and im.getextrema()[3][0] == 255: im = im.convert('RGB')
    name = rel[:-5].replace('/', '_').replace('-', '_') + '.png'
    im.transpose(Image.FLIP_TOP_BOTTOM).save(os.path.join(out, name), compress_level=1)
    return f'{name} {im.size[0]}x{im.size[1]} {im.mode}'
if __name__ == '__main__':
    files = [os.path.relpath(os.path.join(d, f), src) for d, _, fs in os.walk(src) for f in fs if f.endswith('.webp')]
    with ProcessPoolExecutor(12) as pool: lines = sorted(pool.map(one, files, chunksize=4))
    Image.frombytes('RGBA', (512, 512), open(os.path.join(raw, 'noiseMap_11.bin'), 'rb').read()).save(os.path.join(out, 'noise.png'))
    open(os.path.join(out, 'list.txt'), 'w').write('\n'.join(lines)); print(len(lines), 'pictures')
