import base64
import gzip
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent

with open(BASE_DIR / "mCanvas.png", "rb") as f:
    b64 = base64.b64encode(f.read()).decode("utf-8")

svg = f'''<svg viewBox="0 0 1024 1024" xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink">
<image href="data:image/png;base64,{b64}" width="1024" height="1024"/>
</svg>'''

with open(BASE_DIR / "sc-apps-krita.svg", "w") as f:
    f.write(svg)

with gzip.open(BASE_DIR / "sc-apps-krita.svgz", "wt") as f:
    f.write(svg)
