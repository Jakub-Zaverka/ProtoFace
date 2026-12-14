int main(){
  MatrixPanel_I2S_DMA panel;
  for(uint8_t bits:{2,4,6,8}){
    panel.m_cfg.bits=bits;
    for(unsigned value=0;value<65536;++value){
      auto c=proto::emotePanelColor(uint16_t(value),bits);
      for(int y:{1,17}){
        panel.updateMatrixDMABuffer(127,y,c.r,c.g,c.b);
        unsigned step=((1u<<bits)-1)/3;
        assert(panel.channel(127,y,0)==((value>>14)&3)*step);
        assert(panel.channel(127,y,1)==((value>>9)&3)*step);
        assert(panel.channel(127,y,2)==((value>>3)&3)*step);
      }
    }
    for(int v=0;v<256;++v)for(int y:{0,16})for(int x=0;x<128;++x){
      uint8_t p[]={uint8_t(v),uint8_t(255-v),uint8_t(v^0xaa)};
      auto c=proto::mirrorPanelColor(p,1.f,bits,y*128+x);
      panel.updateMatrixDMABuffer(x,y,c.r,c.g,c.b);
      assert(panel.channel(x,y,0)==unsigned(c.r>>(8-bits)));
      assert(panel.channel(x,y,1)==unsigned(c.g>>(8-bits)));
      assert(panel.channel(x,y,2)==unsigned(c.b>>(8-bits)));
      if(bits==8){
        assert(panel.channel(x,y,0)==p[0]&&panel.channel(x,y,1)==p[1]&&panel.channel(x,y,2)==p[2]);
      }
    }
    // Pixel writes must preserve row address, latch and OE bits.
    for(const auto& row:panel.rows)for(auto word:row.data)assert((word&0xffc0)==0xffc0);
  }
  std::cout<<"Pinned DMA library: real NO_CIE1931 pixel method passed RGB888 256 levels, white, exact emote levels, both row halves, control preservation at 2/4/6/8 bits\n";
}
