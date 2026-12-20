# Compose les fanarts 1280x720 des jeux Neo-Geo (vignettes libretro-thumbnails/SNK_-_Neo_Geo, retrouvées par la description du DAT de neogecomp)
import os,re,sys,urllib.request,urllib.parse,json,difflib
from PIL import Image,ImageFilter,ImageEnhance
H=os.path.expanduser('~'); OUT=H+'/Emulation/tools/downloaded_media/typex2-recomp/fanart/'; CACHE=H+'/Downloads/neogeo-natif/art/cache/'; os.makedirs(CACHE,exist_ok=True)
dat=open(H+'/Downloads/neogeo-natif/app/Neogecomp/neogecomp.dat').read()
desc=dict(re.findall(r'<game name="(\w+)"[^>]*>\s*<description>([^<]*)</description>',dat))
ids=re.findall(r'\| (.+?) \| `(\w+)` \|',open(H+'/Downloads/neogeo-natif/ids.md').read())
def get(url):
    try:
        with urllib.request.urlopen(urllib.request.Request(url,headers={'User-Agent':'artwork-fetch'}),timeout=30) as r: return r.read()
    except Exception: return None
names={}
for kind in ('Named_Titles','Named_Snaps','Named_Boxarts'):
    d=json.loads(get(f'https://api.github.com/repos/libretro-thumbnails/SNK_-_Neo_Geo/contents/{kind}') or b'[]')
    names[kind]=[x['name'][:-4] for x in d]
def norm(s): return re.sub(r'[^a-z0-9]+',' ',s.lower()).strip()
def find(kind,title,description):
    cand=names[kind]; 
    safe=re.sub(r'[&*/:`<>?\\|"]','_',description)
    for c in cand:
        if c==safe: return c
    nt=norm(re.sub(r'\(.*','',description)); 
    best=[c for c in cand if norm(re.sub(r'\(.*','',c))==nt]
    if best: return best[0]
    m=difflib.get_close_matches(norm(title),[norm(re.sub(r'\(.*','',c)) for c in cand],1,0.82)
    if m:
        for c in cand:
            if norm(re.sub(r'\(.*','',c))==m[0]: return c
def fetch(kind,n):
    p=CACHE+kind+'_'+re.sub(r'\W','_',n)+'.png'
    if not os.path.exists(p):
        b=get('https://raw.githubusercontent.com/libretro-thumbnails/SNK_-_Neo_Geo/master/'+kind+'/'+urllib.parse.quote(n)+'.png')
        if not b: return None
        open(p,'wb').write(b)
    return Image.open(p).convert('RGB')
def compose(img,snap):
    W,Hh=1280,720
    bg=(snap or img).resize((W,Hh),Image.LANCZOS).filter(ImageFilter.GaussianBlur(28)); bg=ImageEnhance.Brightness(bg).enhance(0.55)
    fg=img; h=int(Hh*0.78); w=int(h*fg.width/fg.height)
    if w>760: w=760; h=int(w*fg.height/fg.width)
    fg=fg.resize((w,h),Image.NEAREST if fg.height<400 else Image.LANCZOS)
    x=W-w-70; y=(Hh-h)//2
    sh=Image.new('RGB',(w+40,h+40),(0,0,0)).filter(ImageFilter.GaussianBlur(14)); bg.paste(sh,(x-20,y-10))
    bg.paste(fg,(x,y)); return bg
ok=0; miss=[]
ALIAS={'ssideki3':'Super Sidekicks 3 - The Next Glory / Tokuten Ou 3 - eikou e no michi','kof94te':desc.get('kof94')}
for title,i in ids:
    folder=title.replace(':','')
    if i in ALIAS: desc[i]=ALIAS[i]
    t=find('Named_Titles',title,desc.get(i,title)); s=find('Named_Snaps',title,desc.get(i,title))
    img=fetch('Named_Titles',t) if t else None; snap=fetch('Named_Snaps',s) if s else None
    if not img: img=snap
    if not img:
        b=find('Named_Boxarts',title,desc.get(i,title)); img=fetch('Named_Boxarts',b) if b else None
    if not img: miss.append(i); continue
    compose(img,snap).save(OUT+folder+'.jpg',quality=90); ok+=1
print(ok,'faits ; sans image :',miss)
