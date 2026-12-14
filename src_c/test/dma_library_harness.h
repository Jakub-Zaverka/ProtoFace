// Host storage substitute for the pinned library's REAL pixel update method.
// scripts/test_dma_library.py extracts that method verbatim, not a local encoder.
#include "panel_pixels.h"
#include <array>
#include <cassert>
#include <iostream>
#define NO_CIE1931
#define IRAM_ATTR
#define ESP32_TX_FIFO_POSITION_ADJUST(x) (x)
#define getRowDataPtr(row,depth) (&fb->rowBits[row]->data[(depth)*128])
using ESP32_I2S_DMA_STORAGE_TYPE=uint16_t;
constexpr uint16_t BITMASK_RGB1_CLEAR=0xfff8,BITMASK_RGB2_CLEAR=0xffc7,BITS_RGB2_OFFSET=3;
struct Row {std::array<uint16_t,128*8> data{};};
struct Frame {std::array<Row*,16> rowBits;};
class MatrixPanel_I2S_DMA {
 public:
  struct Config {
    uint8_t bits=8;unsigned mx_height=32;
    uint8_t getPixelColorDepthBits()const{return bits;}
  } m_cfg;
  bool initialized=true;
  unsigned PIXELS_PER_ROW=128,ROWS_PER_FRAME=16;
  std::array<Row,16> rows;
  Frame frame;Frame* fb=&frame;
  MatrixPanel_I2S_DMA(){for(int r=0;r<16;++r){frame.rowBits[r]=&rows[r];rows[r].data.fill(0xffc0);}}
  void updateMatrixDMABuffer(uint16_t,uint16_t,uint8_t,uint8_t,uint8_t);
  unsigned channel(int x,int y,int c)const{
    unsigned value=0;
    for(int b=0;b<m_cfg.bits;++b)
      if(rows[y%16].data[b*128+x]&(1u<<(c+(y>=16?3:0))))value|=1u<<b;
    return value;
  }
};
