#!/usr/bin/env python3
"""Apply mCanvas branding (text, icons, vector SVGZ) to the krita submodule."""

import base64
import gzip
import shutil
import subprocess
from pathlib import Path
from PIL import Image

BASE_DIR = Path(__file__).resolve().parent
KRITA_DIR = BASE_DIR / "krita"
BRANDING_ROOT = KRITA_DIR / "krita" / "pics" / "branding"
SOURCE_SVG = BASE_DIR / "mCanvas.svg"
MASTER_PNG = BASE_DIR / "mCanvas.png"

BRANDING_VARIANTS = ["default", "Beta", "Plus", "Next"]
ICON_SIZES = [16, 22, 24, 32, 48, 64, 128, 256, 512, 1024]
ICO_SIZES = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]


def ensure_master_png() -> None:
    if MASTER_PNG.exists():
        return
    rsvg = shutil.which("rsvg-convert")
    if not rsvg:
        raise RuntimeError("mCanvas.png is missing and rsvg-convert is not installed")
    subprocess.run(
        [rsvg, "-w", "1024", "-h", "1024", str(SOURCE_SVG), "-o", str(MASTER_PNG)],
        check=True,
    )
    print(f"Generated {MASTER_PNG.name} from {SOURCE_SVG.name}")


def build_svgz_bytes() -> bytes:
    """Wrap the rendered 1024x1024 PNG in SVGZ so Qt's strict SVG parser renders it cleanly."""
    b64 = base64.b64encode(MASTER_PNG.read_bytes()).decode("ascii")
    svg_text = (
        '<svg viewBox="0 0 1024 1024" width="1024" height="1024" '
        'xmlns="http://www.w3.org/2000/svg">\n'
        f'<image href="data:image/png;base64,{b64}" width="1024" height="1024"/>\n'
        "</svg>\n"
    )
    return gzip.compress(svg_text.encode("utf-8"), compresslevel=9)


def apply_icons() -> None:
    ensure_master_png()
    master_img = Image.open(MASTER_PNG).convert("RGBA")
    svgz_bytes = build_svgz_bytes()

    root_ico = BRANDING_ROOT / "krita.ico"
    if root_ico.exists():
        master_img.save(root_ico, format="ICO", sizes=ICO_SIZES)
        print(f"Updated {root_ico.relative_to(BASE_DIR)}")

    for variant in BRANDING_VARIANTS:
        variant_dir = BRANDING_ROOT / variant
        if not variant_dir.is_dir():
            continue

        for size in ICON_SIZES:
            target_png = variant_dir / f"{size}-apps-krita.png"
            if target_png.exists():
                resized = master_img.resize((size, size), Image.Resampling.LANCZOS)
                resized.save(target_png, format="PNG")

        ico_path = variant_dir / "krita.ico"
        if ico_path.exists():
            master_img.save(ico_path, format="ICO", sizes=ICO_SIZES)

        svgz_path = variant_dir / "sc-apps-krita.svgz"
        if svgz_path.exists():
            svgz_path.write_bytes(svgz_bytes)

        print(f"Updated branding icons in {variant_dir.relative_to(BASE_DIR)}")


def apply_text_rebranding() -> None:
    subprocess.run(["python3", str(BASE_DIR / "rebrand.py")], check=True)


def main() -> None:
    if not (KRITA_DIR / "CMakeLists.txt").exists():
        raise SystemExit("ERROR: krita/ submodule is not initialized.")
    apply_text_rebranding()
    apply_icons()
    print("mCanvas branding applied successfully.")


if __name__ == "__main__":
    main()
