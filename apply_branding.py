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

    # ===== Android APK Adaptive & Legacy Launcher Icons =====
    apk_dir = KRITA_DIR / "packaging" / "android" / "apk"
    if apk_dir.is_dir():
        res_dir = apk_dir / "res"
        bg_color = (14, 14, 17, 255)  # Obsidian Dark #0E0E11

        def make_padded_icon(sz: int, pad_ratio: float = 0.16) -> Image.Image:
            canvas = Image.new("RGBA", (sz, sz), bg_color)
            inner = max(1, int(sz * (1.0 - 2.0 * pad_ratio)))
            fg = master_img.resize((inner, inner), Image.Resampling.LANCZOS)
            offset = (sz - inner) // 2
            canvas.alpha_composite(fg, (offset, offset))
            return canvas

        # Play Store 512x512 icons
        ps_icon = make_padded_icon(512, 0.18)
        for name in ("ic_launcher-playstore.png", "ic_launcher_next-playstore.png"):
            ps_icon.save(apk_dir / name, format="PNG")

        # Adaptive icon foreground (432x432 with safe-zone padding) + Obsidian background
        nodpi_dir = res_dir / "drawable-nodpi"
        nodpi_dir.mkdir(parents=True, exist_ok=True)
        fg_canvas = Image.new("RGBA", (432, 432), (0, 0, 0, 0))
        fg_mark = master_img.resize((224, 224), Image.Resampling.LANCZOS)
        fg_canvas.alpha_composite(fg_mark, (104, 104))
        fg_canvas.save(nodpi_dir / "mcanvas_launcher_fg.png", format="PNG")

        for xml_name in ("ic_launcher.xml", "ic_launcher_round.xml", "ic_launcher_next.xml", "ic_launcher_next_round.xml"):
            xml_path = res_dir / "mipmap-anydpi-v26" / xml_name
            if xml_path.parent.is_dir():
                xml_path.write_text(
                    '<?xml version="1.0" encoding="utf-8"?>\n'
                    '<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
                    '    <background android:drawable="@color/ic_launcher_background"/>\n'
                    '    <foreground android:drawable="@drawable/mcanvas_launcher_fg"/>\n'
                    '</adaptive-icon>\n',
                    encoding="utf-8",
                )

        for bg_xml in ("ic_launcher_background.xml", "ic_launcher_next_background.xml"):
            bg_path = res_dir / "values" / bg_xml
            if bg_path.parent.is_dir():
                bg_path.write_text(
                    '<?xml version="1.0" encoding="utf-8"?>\n'
                    '<resources>\n'
                    f'    <color name="{bg_path.stem}">#0E0E11</color>\n'
                    '</resources>\n',
                    encoding="utf-8",
                )

        android_densities = {
            "mipmap-mdpi": 48,
            "mipmap-hdpi": 72,
            "mipmap-xhdpi": 96,
            "mipmap-xxhdpi": 144,
            "mipmap-xxxhdpi": 192,
        }
        for folder, sz in android_densities.items():
            d = res_dir / folder
            if not d.is_dir():
                continue
            icon_img = make_padded_icon(sz, 0.16)
            for fname in ("ic_launcher.webp", "ic_launcher_round.webp", "ic_launcher_next.webp", "ic_launcher_next_round.webp"):
                icon_img.save(d / fname, format="WEBP", quality=95)

        print(f"Updated Android launcher icons in {apk_dir.relative_to(BASE_DIR)}")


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
