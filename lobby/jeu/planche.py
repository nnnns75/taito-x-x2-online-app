# planche.py <dossier> [cols] [largeur] [de] [à] : planche des captures shot-<image>.png
import sys,glob,re
from PIL import Image, ImageDraw
o=sys.argv[1]; cols=int(sys.argv[2]) if len(sys.argv)>2 else 8; tw=int(sys.argv[3]) if len(sys.argv)>3 else 240
lo=int(sys.argv[4]) if len(sys.argv)>4 else 0; hi=int(sys.argv[5]) if len(sys.argv)>5 else 10**9
num=lambda f:int(re.findall(r'shot-(\d+)\.png',f)[0])
fs=sorted([f for f in glob.glob(o+'/shot-*.png') if lo<=num(f)<=hi],key=num)
w,h=Image.open(fs[0]).size; th=int(h*tw/w); rows=(len(fs)+cols-1)//cols
sheet=Image.new('RGB',(cols*tw,rows*(th+14)),'black'); d=ImageDraw.Draw(sheet)
for i,f in enumerate(fs):
    x=(i%cols)*tw; y=(i//cols)*(th+14)
    sheet.paste(Image.open(f).convert('RGB').resize((tw,th)),(x,y+14)); d.text((x+2,y),str(num(f)),fill='yellow')
sheet.save(o+'/planche.png'); print(len(fs),sheet.size)
