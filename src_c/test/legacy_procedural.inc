// Frozen pre-BMP renderer, used only for pixel equivalence regression checks.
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
void Graphics::legacy(Layer& l,Asset a,const Face& face,const String& clock,uint32_t now,const Settings& settings){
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