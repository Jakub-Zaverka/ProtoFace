// Offline BMP export using the same Adafruit GFX rasterizer as the firmware.
#include "Adafruit_GFX.h"
#include "core.h"
#include "fonts.h"
#include <fstream>
#include <filesystem>
#include <string>
using namespace proto;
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
void save(const std::string& name,GFXcanvas16& c,int w,int h){
  std::ofstream f(name,std::ios::binary);
  auto put=[&](uint32_t v,int n){for(int i=0;i<n;i++)f.put(char(v>>(8*i)));};
  int stride=(w*3+3)&~3; f.put('B');f.put('M');put(54+stride*h,4);put(0,4);put(54,4);
  put(40,4);put(w,4);put(h,4);put(1,2);put(24,2);put(0,4);put(stride*h,4);
  put(2835,4);put(2835,4);put(0,4);put(0,4);
  for(int y=h-1;y>=0;y--){for(int x=0;x<w;x++){
    uint16_t p=c.getBuffer()[y*c.width()+x];
    put((p&31)*255/31,1);put(((p>>5)&63)*255/63,1);put((p>>11)*255/31,1);
  }for(int x=w*3;x<stride;x++)f.put(0);}
  if(!f)throw std::runtime_error("BMP write failed: "+name);
}
int main(int argc,char** argv){
  if(argc!=2)return 1;std::filesystem::create_directories(argv[1]);
  GFXcanvas16 c(64,32);uint16_t white=panelColor(255,255,255,1);
  auto write=[&](const std::string& n,int w=64,int h=32){save(std::string(argv[1])+"/"+n+".bmp",c,w,h);c.fillScreen(0);};
  // Compact BSOD: all lettering is baked into the editable BMP.
  c.fillScreen(panelColor(0,0,255,1));
  c.setFont(nullptr);c.setTextSize(2);c.setTextColor(white);c.setCursor(3,1);c.print(":(");
  c.setTextSize(1);c.setCursor(2,18);c.print("BOOP ERROR");
  c.setCursor(2,25);c.print("REBOOT...");
  write("bsod");
  c.fillScreen(0);write("blank",32,16);write("clock");
  {
    uint16_t blue=panelColor(80,235,255,1.f);
    // A standalone symbol fills the panel height, with no facial features.
    static const uint8_t questionRows[]={14,17,1,2,4,0,4};
    for(int y=0;y<7;y++)for(int x=0;x<5;x++)
      if(questionRows[y]&(1<<(4-x)))c.fillRect(22+x*4,2+y*4,4,4,blue);
  }
  write("question_full");
  for(Asset a:{Asset::Angry,Asset::Annoyed}){
    uint16_t color=a==Asset::Annoyed?panelColor(80,235,255,1.f):white;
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

    // Keep generated eyes aligned with the editable eye BMPs: toward the nose.
    for(int y=0;y<16;y++)for(int x=0;x<32;x++)
      c.drawPixel(x,y,x+3<32?c.getBuffer()[y*64+x+3]:0);
    write(a==Asset::Angry?"angry":"annoyed",32,16);
  }
  {
    uint16_t red=panelColor(255,0,0,1.f);
    // Standard RGB: red + green produces yellow. No G/B swap.
    uint16_t yellow=panelColor(255,255,0,1.f);
    c.fillTriangle(31,0,9,30,54,30,red);
    c.fillTriangle(31,6,15,27,48,27,0);
    c.fillRect(29,11,5,10,yellow);
    c.fillRect(29,24,5,3,yellow);
  }
  write("danger");
  c.fillCircle(19,15,11,panelColor(255,220,100,1));c.fillCircle(24,11,10,0);write("night");
  const uint8_t text[]={'Z','T','R','A','C','E','N',221};
  for(int i=0;i<8;i++)glyph(c,text[i],5+i*7,12,1,white);write("name");
  for(int ch=0;ch<11;ch++){glyph(c,ch==10?':':'0'+ch,0,0,2,white);write("clock_"+std::to_string(ch),10,14);}
  for(int row=0;row<6;row++){int w=row==0||row==5?1:row==1?3:5;c.drawFastHLine(2-w/2,row,w,panelColor(80,235,255,1));}write("tear",5,6);
  c.drawPixel(1,1,white);write("star_small",3,3);
  c.drawFastHLine(0,1,3,white);c.drawFastVLine(1,0,3,white);write("star_large",3,3);
  const uint32_t palette[]={0xff3030,0xffffff,0xff3048,0xffd030,0x30dfff,0xff60ff};
  for(int i=0;i<6;i++){symbol(c,i,8,8,panelColor(palette[i]>>16,palette[i]>>8,palette[i],1));write("slot_symbol_"+std::to_string(i),17,16);}
  uint16_t gold=panelColor(255,180,20,1),dim=panelColor(60,32,8,1);
  for(int flash=0;flash<3;flash++){
    uint16_t border=flash==1?panelColor(60,255,80,1):gold;
    c.drawRect(0,0,64,32,border);
    for(int x=2;x<63;x+=4){c.drawFastHLine(x,1,2,flash==2?dim:border);c.drawFastHLine(x,30,2,flash==2?dim:border);}
    for(int reel=0;reel<3;reel++){
      c.drawRect(3+20*reel,3,19,26,border);
      c.fillRect(4+20*reel,5,17,22,panelColor(6,12,24,1));
      c.drawFastHLine(4+20*reel,4,17,dim);c.drawFastHLine(4+20*reel,27,17,dim);
    }
    c.drawPixel(1,15,white);c.drawFastVLine(2,14,3,white);c.drawPixel(62,15,white);c.drawFastVLine(61,14,3,white);
    write(flash==2?"slots_spin":flash==1?"slots_win":"slots");
  }
  c.fillRect(0,0,2,1,white);write("slot_lamp",2,1);
}
