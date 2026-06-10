from PIL import Image
try:
    img = Image.open('D:/Others/Krita/splash.jpg')
    img.save('D:/Others/Krita/splash.png')
    print('Done')
except Exception as e:
    print('Error:', e)
