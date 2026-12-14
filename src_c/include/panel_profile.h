#pragma once
#include <cstdint>
#ifndef PROTO_DMA_BITS
#define PROTO_DMA_BITS 8
#endif
#ifndef PROTO_DMA_CLOCK_MHZ
#define PROTO_DMA_CLOCK_MHZ 16
#endif
#ifndef PROTO_DMA_CLOCK_PHASE
#define PROTO_DMA_CLOCK_PHASE 1
#endif
namespace proto {
constexpr uint8_t DmaColorBits=PROTO_DMA_BITS;
constexpr uint32_t DmaClockHz=PROTO_DMA_CLOCK_MHZ*1000000u;
constexpr bool DmaClockPhase=PROTO_DMA_CLOCK_PHASE!=0;
constexpr uint8_t DmaMinRefreshHz=200;
static_assert(DmaColorBits==2||DmaColorBits==4||DmaColorBits==6||DmaColorBits==8,"DMA depth must be 2, 4, 6 or 8");
static_assert(PROTO_DMA_CLOCK_MHZ==10||PROTO_DMA_CLOCK_MHZ==16||PROTO_DMA_CLOCK_MHZ==20,"DMA clock must be 10, 16 or 20 MHz");
static_assert(PROTO_DMA_CLOCK_PHASE==0||PROTO_DMA_CLOCK_PHASE==1,"DMA phase must be 0 or 1");
// MatrixPortal S3 rev B/C. E is disconnected on the 1:16-scan 32-row panels.
constexpr int8_t PanelRgbPins[]={42,41,40,38,39,37};
constexpr int8_t PanelAddressPins[]={45,36,48,35};
constexpr int8_t PanelClockPin=2,PanelLatchPin=47,PanelOePin=14;
}
