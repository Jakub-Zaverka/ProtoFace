#pragma once
#include <cstdint>
#include <cstring>
#define PROGMEM
#define PGM_P const char*
#ifndef pgm_read_byte
#define pgm_read_byte(p) (*reinterpret_cast<const uint8_t*>(p))
#endif
#define pgm_read_word(p) (*reinterpret_cast<const uint16_t*>(p))
#define pgm_read_dword(p) (*reinterpret_cast<const uint32_t*>(p))
#define memcpy_P memcpy
#define strlen_P strlen
