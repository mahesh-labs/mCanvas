import os
import shutil
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent
src_png = BASE_DIR / "mCanvas.png"
branding_dir = BASE_DIR / "krita" / "krita" / "pics" / "branding"

for root, dirs, files in os.walk(branding_dir):
    for file in files:
        if file == 'branding.qrc':
            qrc_path = os.path.join(root, file)
            # copy the png
            dest_png = os.path.join(root, 'krita-branding.png')
            shutil.copy2(src_png, dest_png)
            
            # replace the QRC content
            with open(qrc_path, 'r', encoding='utf-8') as f:
                content = f.read()
            
            content = content.replace(
                '<file alias="krita-branding.svgz">sc-apps-krita.svgz</file>',
                '<file alias="krita-branding.png">krita-branding.png</file>'
            )
            
            # ensure rcc runs by modifying the qrc timestamp
            with open(qrc_path, 'w', encoding='utf-8') as f:
                f.write(content)
            
            print(f"Updated {qrc_path}")
