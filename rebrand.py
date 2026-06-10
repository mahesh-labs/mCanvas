import os
files = [
    'D:/Others/Krita/krita/libs/ui/KisMainWindow.cpp',
    'D:/Others/Krita/krita/libs/ui/KisDocument.cpp',
    'D:/Others/Krita/krita/libs/ui/dialogs/KisAboutApplication.cpp',
    'D:/Others/Krita/krita/libs/ui/KisPart.cpp',
    'D:/Others/Krita/krita/libs/ui/KisViewManager.cpp'
]
for f in files:
    if os.path.exists(f):
        with open(f, 'r', encoding='utf-8') as file:
            text = file.read()
        
        text = text.replace('i18nc("@title:window", "Krita")', 'i18nc("@title:window", "mCanvas")')
        text = text.replace('i18n("Krita")', 'i18n("mCanvas")')
        text = text.replace('i18n("About Krita")', 'i18n("About mCanvas")')
        text = text.replace('i18n("Krita - ")', 'i18n("mCanvas - ")')
        
        with open(f, 'w', encoding='utf-8') as file:
            file.write(text)
print("Done")
