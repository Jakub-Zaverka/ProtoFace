#include "graphics.h"
#include "fonts.h"
#include "panels.h"
#include <algorithm>
#include <cstring>
#include <cmath>
namespace proto {
namespace {
bool readExact(File& f,void* out,size_t n){return f.read(static_cast<uint8_t*>(out),n)==n;}
uint16_t u16(const uint8_t* p){return p[0]|(uint16_t(p[1])<<8);}
uint32_t u32(const uint8_t* p){return u16(p)|(uint32_t(u16(p+2))<<16);}
void glyph(GFXcanvas16& c,uint8_t ch,int x,int y,int scale,uint16_t color){
  auto rows=faceGlyph(ch);for(int yy=0;yy<7;yy++)for(int xx=0;xx<5;xx++)
    if(rows[yy]&(1<<(4-xx)))c.fillRect(x+xx*scale,y+yy*scale,scale,scale,color);
}
void symbol(GFXcanvas16& c,int s,int x,int y,uint16_t col){
  auto line=[&](int a,int b,int d,int e){c.drawLine(x+a,y+b,x+d,y+e,col);};
  switch(s){
    case 0:line(-4,-5,4,-5);line(4,-5,-1,5);break;
    case 1:{
      c.drawRect(x-7,y-5,15,11,col);
      static const uint8_t letters[3][5]={{6,5,6,5,6},{2,5,7,5,5},{6,5,6,5,5}};
      for(int ch=0;ch<3;ch++)for(int yy=0;yy<5;yy++)for(int xx=0;xx<3;xx++)
        if(letters[ch][yy]&(1<<(2-xx)))c.drawPixel(x-5+ch*4+xx,y-2+yy,col);
      break;}
    case 2:c.fillCircle(x-3,y+2,3,col);c.fillCircle(x+3,y+3,3,col);line(-3,-1,1,-6);line(3,0,1,-6);line(1,-6,5,-4);break;
    case 3:c.fillRoundRect(x-4,y-4,9,9,3,col);c.drawFastHLine(x-6,y+5,13,col);c.fillCircle(x,y-6,1,col);c.drawPixel(x,y+7,col);break;
    case 4:c.fillTriangle(x,y-6,x-5,y,x+5,y,col);c.fillTriangle(x-5,y,x+5,y,x,y+6,col);line(-2,-1,0,-4);break;
    default:line(0,-6,4,5);line(4,5,-6,-2);line(-6,-2,6,-2);line(6,-2,-4,5);line(-4,5,0,-6);break;
  }
}
}
std::shared_ptr<Image> AssetStore::image(Asset a){
  auto it=images.find(int(a));if(it!=images.end())return it->second;
  const char* name=assetName(a);if(!*name)return {};
  String path=String("/faces/")+name+".bmp";
  File f=fs.open(path,"r");uint8_t h[54];
  if(!f||!readExact(f,h,54)||h[0]!='B'||h[1]!='M'){error="Invalid/missing BMP: "+path;return {};}
  int32_t w=int32_t(u32(h+18)),height=int32_t(u32(h+22));
  uint16_t depth=u16(h+28);uint32_t compression=u32(h+30),offset=u32(h+10),dib=u32(h+14);
  if(w<=0||w>128||height==0||std::abs(height)>64||compression||
     (depth!=24&&depth!=32&&depth!=8&&depth!=4&&depth!=1)){
    error="Unsupported BMP: "+path;return {};
  }
  std::vector<uint16_t> palette;
  if(depth<=8){size_t count=u32(h+46);if(!count)count=1u<<depth;
    if(count>256||!f.seek(14+dib)){error="Bad BMP palette";return {};}
    palette.resize(count);for(auto& color:palette){uint8_t b[4];if(!readExact(f,b,4)){error="Truncated BMP palette";return {};}
      color=panelColor(b[2],b[1],b[0],brightness);}
  }
  auto img=std::make_shared<Image>();img->width=w;img->height=std::abs(height);
  img->pixels.resize(w*img->height);
  size_t stride=((w*depth+31)/32)*4;std::vector<uint8_t> row(stride);
  if(!f.seek(offset)){error="Bad BMP offset";return {};}
  for(int fileY=0;fileY<img->height;fileY++){
    if(!readExact(f,row.data(),stride)){error="Truncated BMP pixels";return {};}
    int y=height>0?img->height-1-fileY:fileY;
    for(int x=0;x<w;x++){
      uint16_t color=0;
      if(depth>=24){auto p=&row[x*(depth/8)];color=panelColor(p[2],p[1],p[0],brightness);}
      else {int idx=depth==8?row[x]:depth==4?(row[x/2]>>((1-x%2)*4))&15:(row[x/8]>>(7-x%8))&1;
        if(size_t(idx)>=palette.size()){error="Bad BMP index";return {};}
        color=palette[idx];}
      img->pixels[y*w+x]=facePaletteColor(color);
    }
  }
  images[int(a)]=img;return img;
}
MorphRef AssetStore::morph(Asset a,Asset b,int width,int height){
  std::string first=assetName(a),second=assetName(b);if(first.empty()||second.empty()||first==second)return {};
  bool rev=first>second;if(rev)std::swap(first,second);
  std::string key=first+"--"+second+":"+std::to_string(width)+":"+std::to_string(height);
  auto hit=morphs.find(key);if(hit!=morphs.end())return {hit->second,rev};
  File f=fs.open(("/transitions/"+first+"--"+second+".mph").c_str(),"r");if(!f)return {};
  uint8_t h[7];if(!readExact(f,h,7)||std::memcmp(h,"MPH1",4)||h[4]!=width||h[5]!=height||h[6]<2){error="Invalid morph header";return {};}
  auto result=std::make_shared<Morph>();result->width=width;result->height=height;
  for(int i=0;i<h[6];i++){
    uint8_t count[2];if(!readExact(f,count,2)){error="Truncated morph count";return {};}
    std::vector<SparsePixel> frame;frame.reserve(u16(count));
    for(int j=0;j<u16(count);j++){
      uint8_t p[4];if(!readExact(f,p,4)||p[0]>=width||p[1]>=height){error="Invalid morph frame";return {};}
      frame.push_back({p[0],p[1],facePaletteColor(canonicalColor(u16(p+2),brightness))});
    }
    result->frames.push_back(std::move(frame));
  }
  if(morphs.size()>=6)morphs.clear();morphs[key]=result;return {result,rev};
}
bool Graphics::begin(const Settings& s){
  // Cache full-intensity pixels; runtime brightness is applied to the final frame.
  // Reinitializing Protomatter on S3 leaks its DMA channel.
  (void)s;end();assets.brightness=1.f;
  // MatrixPortal S3 rev B/C pin map from Adafruit's official simple example.
  static uint8_t rgb[]={42,41,40,38,39,37},addr[]={45,36,48,35};
  matrix.reset(new Adafruit_Protomatter(128,2,1,rgb,4,addr,2,47,14,true));
  auto status=matrix->begin();if(status!=PROTOMATTER_OK){assets.error="Protomatter begin failed: "+String(int(status));matrix.reset();return false;}
  dynamicCanvas.reset(new GFXcanvas16(64,32));reelCanvas.reset(new GFXcanvas16(17,22));
  if(!dynamicCanvas->getBuffer()||!reelCanvas->getBuffer()){assets.error="Cannot allocate dynamic canvases";matrix.reset();return false;}
  for(int a=1;a<=int(Asset::UwuFull);a++)if(!assets.image(Asset(a))){matrix.reset();return false;}
  for(int i=0;i<256;i++){int p=i,r,g,b;
    if(p<85){r=255-p*3;g=p*3;b=0;}else if(p<170){p-=85;r=0;g=255-p*3;b=p*3;}
    else{p-=170;r=p*3;g=0;b=255-p*3;}wheel[i]=panelColor(r,g,b,assets.brightness);
  }
  for(int i=0;i<4;i++){layers[i]=Layer{};layers[i].bitmap.width=i==0||i==1?32:64;
    layers[i].bitmap.height=i==3?32:16;layers[i].bitmap.pixels.resize(layers[i].bitmap.width*layers[i].bitmap.height);}
  x={{1,32,0,0}};y={{0,0,16,0}};phase=cadence=0;menuTransition={};menuMoves.clear();force=true;return true;
}
void Graphics::end(){if(matrix){matrix->fillScreen(0);matrix->show();matrix.reset();}dynamicCanvas.reset();reelCanvas.reset();for(auto& l:layers)l=Layer{};assets.clear();}
void Graphics::motion(const Sample& v,bool enabled,bool fullscreen){
  if(!enabled||fullscreen||!v.motionValid)return;
  if(std::abs(v.dx)>1||std::abs(v.dy)>1||std::abs(v.dz)>1){
    for(int i=0;i<4;i++){// Saturation prevents undefined signed overflow on sustained tilt.
      x[i]=std::max(-4096,std::min(4096,x[i]-int(v.dx)));y[i]=std::max(-4096,std::min(4096,y[i]+int(v.dy)));}
  }else{x={{1,32,0,0}};y={{0,0,16,0}};}
}
void Graphics::sparse(Layer& l,const MorphRef& ref,int step){
  auto& frames=ref.morph->frames;if(ref.reverse)step=frames.size()-1-step;
  std::fill(l.bitmap.pixels.begin(),l.bitmap.pixels.end(),0);
  for(auto p:frames[step])l.bitmap.pixels[p.y*l.bitmap.width+p.x]=p.color;
}
bool Graphics::updateLayer(int i,Asset a,bool red,bool smooth,uint32_t now){
  auto& l=layers[i];bool changed=l.shown!=a||l.red!=red;
  if(changed){
    l.morph=smooth?assets.morph(l.shown,a,l.bitmap.width,l.bitmap.height):MorphRef{};
    l.start=now;l.lastFrame=-1;l.shown=a;l.red=red;
    if(!l.morph.morph){
      std::fill(l.bitmap.pixels.begin(),l.bitmap.pixels.end(),0);
      auto img=assets.image(a);if(img)for(int yy=0;yy<std::min(img->height,l.bitmap.height);yy++)
        for(int xx=0;xx<std::min(img->width,l.bitmap.width);xx++)l.bitmap.pixels[yy*l.bitmap.width+xx]=img->pixels[yy*img->width+xx];
    }
  }
  if(l.morph.morph){int step=transitionStep(now-l.start,l.morph.morph->frames.size());
    if(step!=l.lastFrame){sparse(l,l.morph,step);l.lastFrame=step;changed=true;}
    if(now-l.start>=200)l.morph={};
  }
  return changed;
}
void Graphics::dynamic(Layer& l,Asset a,const Face& face,const String& clock,uint32_t now,const Settings& settings){
  GFXcanvas16& c=*dynamicCanvas;c.fillScreen(0);uint16_t white=panelColor(255,255,255,assets.brightness);
  if(a==Asset::Clock){for(int i=0;i<5&&i<int(clock.length());i++)glyph(c,clock[i],3+i*12,9,2,white);}
  else if(a==Asset::Nose){
    auto image=assets.image(Asset::Nose);
    if(image){
      float scale=settings.get(NoseBreathing)?noseBreathScale(now):1.f;
      // The left island is the nose. Scale about its own center only.
      for(int y=0;y<16;y++)for(int x=0;x<12;x++){
        int sx=int(std::round(6.f+(x-6.f)/scale));
        int sy=int(std::round(6.f+(y-6.f)/scale));
        if(sx>=0&&sx<11&&sx<image->width&&sy>=0&&sy<image->height)
          c.drawPixel(x,y,image->pixels[sy*image->width+sx]);
      }
      // Three whiskers occupy the right island; roots stay fixed, tips sway.
      for(int y=0;y<std::min(16,image->height);y++)for(int x=12;x<std::min(32,image->width);x++){
        uint16_t color=image->pixels[y*image->width+x];if(!color)continue;
        int destY=y+(settings.get(WhiskerWind)?whiskerOffset(x,std::min(2,y/5),now):0);
        if(destY>=0&&destY<16)c.drawPixel(x,destY,color);
      }
    }
  }
  else if(a==Asset::SadEye){
    auto eye=assets.image(Asset::SadEye);
    // Original eye occupies rows 0..7; the baked tear below is replaced.
    if(eye)for(int y=0;y<std::min(8,eye->height);y++)
      for(int x=0;x<std::min(32,eye->width);x++)c.drawPixel(x,y,eye->pixels[y*eye->width+x]);
    uint16_t blue=panelColor(80,235,255,assets.brightness);
    for(int tear=0;tear<2;tear++){
      int y=sadTearY(uint32_t(now-l.start),tear);if(y<0)continue;
      int x=tear?16:26;
      // Pointed leading neck and rounded lower droplet; clipped at eye boundary.
      for(int row=0;row<6;row++){
        int width=row==0||row==5?1:row==1?3:5;
        int yy=y+row;if(yy>=16)continue;
        c.drawFastHLine(x-width/2,yy,width,blue);
      }
    }
  }
  else if(a==Asset::QuestionFull){
    uint16_t blue=panelColor(80,235,255,assets.brightness);
    // A standalone symbol fills the panel height, with no facial features.
    static const uint8_t questionRows[]={14,17,1,2,4,0,4};
    for(int y=0;y<7;y++)for(int x=0;x<5;x++)
      if(questionRows[y]&(1<<(4-x)))c.fillRect(22+x*4,2+y*4,4,4,blue);
  }
  else if(a==Asset::Angry||a==Asset::Annoyed){
    uint16_t color=a==Asset::Annoyed?panelColor(80,235,255,assets.brightness):white;
    if(a==Asset::Angry){
      // Comic anger hash above the eye, replacing the eyebrow.
      c.drawLine(22,0,20,7,color);c.drawLine(23,0,21,7,color);
      c.drawLine(28,0,26,7,color);c.drawLine(29,0,27,7,color);
      c.fillRect(18,2,13,2,color);c.fillRect(17,5,13,2,color);
    }else{
      // Annoyed keeps its blue V brow.
      c.fillTriangle(2,0,8,0,29,10,color);
      c.fillTriangle(2,0,29,10,4,4,color);
    }
    // Leave a dark separation between brow and narrowed eye.
    c.fillTriangle(4,8,25,13,6,15,color);
    c.fillTriangle(6,15,25,13,23,15,color);
  }
  else if(a==Asset::Danger){
    uint16_t red=panelColor(255,0,0,assets.brightness);
    // Standard RGB: red + green produces yellow. No G/B swap.
    uint16_t yellow=panelColor(255,255,0,assets.brightness);
    c.fillTriangle(31,0,9,30,54,30,red);
    c.fillTriangle(31,6,15,27,48,27,0);
    c.fillRect(29,11,5,10,yellow);
    c.fillRect(29,24,5,3,yellow);
  }
  else if(a==Asset::Night){
    c.fillCircle(19,15,11,panelColor(255,220,100,assets.brightness));
    c.fillCircle(24,11,10,0);
    static const uint8_t stars[][2]={{38,5},{54,10},{43,19},{57,26},{7,27}};
    for(int i=0;i<5;i++){
      // A dark pause between gentle fade-in/out cycles, staggered per star.
      uint32_t t=(now+uint32_t(i)*937)%4800;
      float glow=t<1600?t/1600.f:t<3200?(3200-t)/1600.f:0.f;
      uint16_t color=panelColor(255,255,255,assets.brightness*glow);
      int x=stars[i][0],y=stars[i][1];
      c.drawPixel(x,y,color);
      if(i%2==0){c.drawFastHLine(x-1,y,3,color);c.drawFastVLine(x,y-1,3,color);}
    }
  }
  else if(a==Asset::Name){const uint8_t text[]={'Z','T','R','A','C','E','N',221};for(int i=0;i<8;i++)glyph(c,text[i],5+i*7,12,1,white);}
  else{
    const auto& machine=face.slots;
    const uint32_t palette[]={0xff3030,0xffffff,0xff3048,0xffd030,0x30dfff,0xff60ff};uint16_t p[6];
    for(int i=0;i<6;i++)p[i]=panelColor(palette[i]>>16,palette[i]>>8,palette[i],assets.brightness);
    uint16_t gold=panelColor(255,180,20,assets.brightness),dim=panelColor(60,32,8,assets.brightness);
    bool flash=machine.celebrating(now)&&((now-machine.finishedAt)/150)%2==0;
    uint16_t border=flash?panelColor(60,255,80,assets.brightness):gold;
    c.drawRect(0,0,64,32,border);
    for(int x=2;x<63;x+=4){uint16_t lamp=machine.status.spinning?(((x/4+now/80)%3)==0?white:dim):border;
      c.drawFastHLine(x,1,2,lamp);c.drawFastHLine(x,30,2,lamp);}
    for(int reel=0;reel<3;reel++){
      auto& window=*reelCanvas;window.fillScreen(panelColor(6,12,24,assets.brightness));
      float position=machine.position[reel];int base=int(position);float fraction=position-base;
      int offset=int(fraction*18+.5f);
      // Three adjacent symbols share one clipped reel viewport, moving downward.
      for(int k=-1;k<=1;k++){
        int which=(base+k+6)%6;int cy=11+offset-k*18;
        symbol(window,which,8,cy,p[which]);
      }
      c.drawRect(3+20*reel,3,19,26,border);
      c.drawRGBBitmap(4+20*reel,5,window.getBuffer(),17,22);
      // Rim shading makes the strip look like a cylindrical reel.
      c.drawFastHLine(4+20*reel,4,17,dim);c.drawFastHLine(4+20*reel,27,17,dim);
    }
    // Payline markers remain outside the reels, so symbols stay readable.
    c.drawPixel(1,15,white);c.drawFastVLine(2,14,3,white);
    c.drawPixel(62,15,white);c.drawFastVLine(61,14,3,white);
  }
  for(int y=0;y<l.bitmap.height;y++)
    std::copy_n(c.getBuffer()+y*64,l.bitmap.width,l.bitmap.pixels.begin()+y*l.bitmap.width);
}
void Graphics::render(const Face& face,const Settings& settings,uint32_t now,const String& clock,bool logicalTick){
  if(!matrix)return;
  // Snapshot the actual displayed pixels, also when interrupting a transition.
  bool menuChanged=menuTransition.select(face.menuEmote,settings.get(SmoothTransitions),now);
  if(menuChanged){
    // Build the target from complete artwork, not a partial regional MPH frame.
    for(auto& layer:layers){layer.morph={};layer.shown=Asset::None;}
  }
  bool boopRainbow=settings.get(BoopRainbow)&&face.boopActive()&&!face.regions[3].active;
  bool rainbow=settings.get(RainbowOverride)||boopRainbow;
  if(rainbow&&!lastRainbow)phase=cadence=0;
  if(rainbow&&logicalTick&&++cadence>=(boopRainbow?1:3)){cadence=0;++phase;}lastRainbow=rainbow;
  for(int i=0;i<4;i++){
    Asset a=face.regions[i].shown();bool red=face.regions[i].red;
    bool changed=updateLayer(i,a,red,!menuTransition.active&&(settings.get(SmoothTransitions)||(i==2&&settings.get(SmoothSpeak)&&
      (a==Asset::Speak||layers[i].shown==Asset::Speak))),now);
    if(a==Asset::Clock&&(changed||lastClock!=clock.c_str())){
      dynamic(layers[i],a,face,clock,now,settings);lastClock=clock.c_str();
    }
    if(a==Asset::Nose)dynamic(layers[i],a,face,clock,now,settings);
    if(a==Asset::SadEye)dynamic(layers[i],a,face,clock,now,settings);
    if(((a==Asset::Angry||a==Asset::Annoyed)&&changed)||a==Asset::Night)dynamic(layers[i],a,face,clock,now,settings);
    if((a==Asset::QuestionFull||a==Asset::Danger)&&changed)dynamic(layers[i],a,face,clock,now,settings);
    if(a==Asset::Name&&changed)dynamic(layers[i],a,face,clock,now,settings);
    if(a==Asset::Slots&&(changed||face.slots.status.spinning||face.slots.celebrating(now)||
       lastCelebrating!=face.slots.celebrating(now)||lastSymbols!=face.slots.status.symbols||lastSpinning!=face.slots.status.spinning)){
      dynamic(layers[i],a,face,clock,now,settings);lastSymbols=face.slots.status.symbols;lastSpinning=face.slots.status.spinning;
      lastCelebrating=face.slots.celebrating(now);
    }
  }
  frame.fill(0);
  // TileGroups are opaque, including black. Copy nose, eye, mouth, then whole.
  const int order[]={1,0,2,3};bool whole=face.regions[3].active;
  for(int side=0;side<PanelCount;side++)for(int idx:order){
    if((whole&&idx!=3)||(!whole&&idx==3))continue;
    auto& l=layers[idx];int w=l.bitmap.width,h=l.bitmap.height;
    const auto& panel=Panels[side];
    int sourceX=idx==0?31:0;int baseX=whole?0:x[idx],baseY=whole?0:y[idx];
    if(!whole&&!panel.mirrorFaceX)baseX=sourceX+x[idx]-(PanelWidth-sourceX-w);
    int top=0,bottom=h-1,growth=0;
    if(idx==2&&!whole&&face.speakLevel>0){
      top=h;bottom=-1;
      for(int row=0;row<h;row++)for(int col=0;col<w;col++)if(l.bitmap.pixels[row*w+col]){
        top=std::min(top,row);bottom=std::max(bottom,row);
      }
      if(bottom>=top)growth=std::min(int(settings.speak[SpeakStretch]),int(face.speakLevel*settings.speak[SpeakStretch]+.5f));
      else{top=0;bottom=h-1;}
    }
    for(int yy=-growth;yy<h;yy++)for(int xx=0;xx<w;xx++){
      int sourceY=stretchedMouthRow(yy,top,bottom,growth);
      if(sourceY<0||sourceY>=h)continue;
      int localX=panel.pixelX(xx,w,whole);
      int destX=panel.offsetX+baseX+localX,destY=baseY+yy;
      // Independent physical viewports: motion must not spill onto the other side.
      if(!panel.contains(destX,destY))continue;
      uint16_t color=l.bitmap.pixels[sourceY*w+xx];
      if(idx==2&&yy<0&&!color)continue;
      if(color){if(l.red)color=panelColor(255,0,0,assets.brightness);
        else if(rainbow&&l.shown!=Asset::Danger)color=wheel[(localX*10+yy*16+phase*8)&255];}
      frame[destY*128+destX]=scalePanelColor(color,Brightness[settings.brightness]);
    }
  }
  if(menuChanged)menuMoves=buildPixelMoves(previous.data(),frame.data(),128,32,PanelWidth);
  if(menuTransition.active){
    uint32_t elapsed=menuTransition.elapsed(now);
    if(menuTransition.active)renderPixelMoves(menuMoves,frame.data(),128,32,elapsed);
    else menuMoves.clear();
  }
  if(force||frame!=previous){std::copy(frame.begin(),frame.end(),matrix->getBuffer());matrix->show();previous=frame;force=false;}
}
}
