# Lays Unreal's pictures (left) beside the web version's stills (right): ./tools/compare.ps1 marees,iris
param([string]$Names = 'bassin,iris,theatre,marees,nocturne,passage', [int]$Width = 960)
$repo = (Resolve-Path "$PSScriptRoot/..").Path
$code = @'
import sys, os
from PIL import Image
names, W = sys.argv[1].split(','), int(sys.argv[2]); H = W * 9 // 16
s = Image.new('RGB', (W * 2, H * len(names)))
for i, n in enumerate(names):
    for k, p in enumerate(['/w/Saved/Tour/%s.png' % n, '/w/.work/capture/reference/%s.jpg' % n]):
        if os.path.exists(p): s.paste(Image.open(p).convert('RGB').resize((W, H)), (W * k, H * i))
s.save('/w/.work/compare.jpg', quality=88)
'@
docker run --rm -v "${repo}:/w" --entrypoint python3 driftverse-unreal/blender:1 -c $code $Names $Width
