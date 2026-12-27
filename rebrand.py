from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent
KRITA_DIR = BASE_DIR / "krita"

files = [
    KRITA_DIR / "libs/ui/KisMainWindow.cpp",
    KRITA_DIR / "libs/ui/KisDocument.cpp",
    KRITA_DIR / "libs/ui/dialogs/kis_about_application.cpp",
    KRITA_DIR / "libs/ui/KisPart.cpp",
    KRITA_DIR / "libs/ui/KisViewManager.cpp",
]
for f in files:
    if f.exists():
        text = f.read_text(encoding="utf-8")
        updated = text

        updated = updated.replace('i18nc("@title:window", "Krita")', 'i18nc("@title:window", "mCanvas")')
        updated = updated.replace('i18n("Krita")', 'i18n("mCanvas")')
        updated = updated.replace('i18n("About Krita")', 'i18n("About mCanvas")')
        updated = updated.replace('i18n("Krita - ")', 'i18n("mCanvas - ")')

        if updated != text:
            f.write_text(updated, encoding="utf-8")
            print(f"Updated {f.relative_to(BASE_DIR)}")

main_cc = KRITA_DIR / "krita/main.cc"
if main_cc.exists():
    text = main_cc.read_text(encoding="utf-8")
    updated = text.replace(
        'KAboutData aboutData("krita",\n                            "Krita",',
        'KAboutData aboutData("krita",\n                            "mCanvas",',
    )
    if updated != text:
        main_cc.write_text(updated, encoding="utf-8")
        print(f"Updated {main_cc.relative_to(BASE_DIR)}")
print("Done")
