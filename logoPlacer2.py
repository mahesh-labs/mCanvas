import os
import shutil
from pathlib import Path
from PIL import Image

# --- CONFIGURATION ---
# Export your logo as a high-res PNG (e.g., 1024x1024) for perfect scaling
MASTER_PNG = r"D:\krita\mCanvas.png" 
BASE_DIR = Path(r"D:\krita")

# The exact directories from your PowerShell output
TARGET_DIRECTORIES = [
    r"b_krita\krita",
    r"krita\krita\pics\branding\Beta",
    r"krita\krita\pics\branding\default",
    r"krita\krita\pics\branding\Next",
    r"krita\krita\pics\branding\Plus",
    r"krita\krita\pics\branding",
    r"krita\libs\flake\tests\data",
    r"packaging\windows\msix\pkg\Assets", # Note: adjusted to be relative to BASE_DIR if needed, check your paths
    r"krita\packaging\windows\msix\pkg\Assets",
    r"_install\doc\global\template\images",
    r"_install\mkspecs\common\winrt_winphone\assets",
    r"_install\Strawberry\perl\vendor\lib\Mojolicious\resources\public\mojo",
    r"_install_app\installer",
    r"_install_app\krita-msix\pkg\Assets"
]

def is_target_file(filename):
    """Matches exactly what your PowerShell script searched for"""
    name = filename.lower()
    return name == "krita.ico" or ("logo" in name and name.endswith(".png"))

def update_assets():
    if not os.path.exists(MASTER_PNG):
        print(f"Error: Master PNG not found at {MASTER_PNG}")
        print("Please export your SVG to a large PNG and place it there.")
        return

    print("Starting targeted replacement process...")
    master_img = Image.open(MASTER_PNG)

    for rel_dir in TARGET_DIRECTORIES:
        target_dir = BASE_DIR / rel_dir
        
        if not target_dir.exists():
            continue
            
        for file_path in target_dir.iterdir():
            if not file_path.is_file():
                continue
                
            if "_backup" in file_path.name:
                continue

            if is_target_file(file_path.name):
                try:
                    # 1. Create backup safely
                    backup_path = file_path.with_name(f"{file_path.stem}_backup{file_path.suffix}")
                    if not backup_path.exists():
                        shutil.copy2(file_path, backup_path)
                    
                    # 2. Get exact original size from the backup
                    # This guarantees the new file is identical in dimensions
                    with Image.open(backup_path) as orig:
                        width, height = orig.size

                    # 3. Resize master PNG using high-quality downsampling
                    resized_img = master_img.resize((width, height), Image.Resampling.LANCZOS)

                    # 4. Save to correct format
                    if file_path.suffix.lower() == '.ico':
                        # Windows ICOs need bundled standard sizes to look good in the taskbar
                        standard_sizes = [(16,16), (24,24), (32,32), (48,48), (64,64), (128,128), (256,256)]
                        # Only include sizes smaller or equal to the target width
                        valid_sizes = [s for s in standard_sizes if s[0] <= width]
                        if not valid_sizes:
                            valid_sizes = [(width, height)]
                            
                        resized_img.save(file_path, format='ICO', sizes=valid_sizes)
                    else:
                        resized_img.save(file_path, "PNG")

                    print(f"Successfully updated: {file_path.name} ({width}x{height}) in {rel_dir}")

                except Exception as e:
                    print(f"Failed to process {file_path.name} in {rel_dir}: {e}")

if __name__ == "__main__":
    update_assets()