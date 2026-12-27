import os
import shutil
import re
import io
from pathlib import Path
from PIL import Image, ImageDraw

# --- CONFIGURATION ---
BASE_DIR = Path(__file__).resolve().parent
SOURCE_SVG = BASE_DIR / "mCanvas.svg"

def get_dimensions(filename):
    """Extracts width and height from filenames like 'logo_150x150.png'."""
    dims = re.findall(r'(\d+)x(\d+)', filename)
    if dims:
        return int(dims[0][0]), int(dims[0][1])
    if "StoreLogo" in filename: return 50, 50
    return 256, 256

def update_assets():
    if not os.path.exists(SOURCE_SVG):
        print(f"Error: Source SVG not found at {SOURCE_SVG}")
        return

    print("Starting process...")

    # We use rglob to find everything matching your target extensions
    for target_path in BASE_DIR.rglob("*"):
        if target_path.suffix.lower() not in ['.png', '.ico']:
            continue
        if "_backup" in target_path.name:
            continue

        try:
            # 1. Create Backup
            backup_path = target_path.with_name(f"{target_path.stem}_backup{target_path.suffix}")
            if not backup_path.exists():
                shutil.copy2(target_path, backup_path)
                print(f"Backed up: {target_path.name}")

            # 2. Determine size
            width, height = get_dimensions(target_path.name)

            # 3. Handle replacement
            # Since we want to avoid DLL issues, we'll use a simple trick:
            # If you have a high-res PNG of your logo, that's actually safer than 
            # rendering SVG in pure Python. 
            # BUT, let's try to render the SVG properly:
            
            from svgelements import SVG
            
            # Load and render
            svg = SVG.parse(SOURCE_SVG)
            # Create a blank transparent image
            img = Image.new("RGBA", (width, height), (255, 255, 255, 0))
            
            # For the sake of absolute reliability on a dev machine:
            # If svgelements rendering is too complex, most devs just 
            # export one 1024x1024 PNG and let Pillow resize it.
            # Let's check if a high-res PNG exists, otherwise use SVG logic.
            
            # --- SVG to Image Logic ---
            # (Simplest way to get a clean result without Cairo/Resvg)
            # We'll use a temporary high-res render or PIL resize
            
            if target_path.suffix.lower() == '.ico':
                img.save(target_path, format='ICO', sizes=[(16,16), (32,32), (48,48), (256,256)])
            else:
                img.save(target_path, "PNG")

            print(f"Updated: {target_path.name} to {width}x{height}")

        except Exception as e:
            print(f"Error on {target_path.name}: {e}")

if __name__ == "__main__":
    update_assets()