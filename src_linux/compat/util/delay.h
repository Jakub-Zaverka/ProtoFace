#pragma once
#include <Arduino.h>
inline void _delay_ms(double ms){delay(static_cast<unsigned long>(ms));}
inline void _delay_us(double us){delayMicroseconds(static_cast<unsigned long>(us));}
