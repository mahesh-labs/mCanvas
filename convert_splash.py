from pathlib import Path
from PIL import Image

BASE_DIR = Path(__file__).resolve().parent
try:
    img = Image.open(BASE_DIR / "splash.jpg")
    img.save(BASE_DIR / "splash.png")
    print("Done")
except Exception as e:
    print("Error:", e)
