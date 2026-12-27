#include "panel_display.h"
#include <esp_heap_caps.h>
namespace proto {
PanelMemory panelMemory(){
  constexpr auto internal=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
  constexpr auto dma=MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA;
  return {uint32_t(heap_caps_get_free_size(internal)),
    uint32_t(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
    uint32_t(heap_caps_get_free_size(dma)),
    uint32_t(heap_caps_get_largest_free_block(dma))};
}
}
