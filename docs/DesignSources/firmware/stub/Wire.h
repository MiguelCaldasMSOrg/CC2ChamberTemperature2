#pragma once
#include "cstdint"
struct TwoWire{void begin(int,int,uint32_t){} void beginTransmission(uint8_t){} int endTransmission(bool=true){return 0;} void write(uint8_t){} int requestFrom(int,int){return 0;} int read(){return 0;}}; extern TwoWire Wire; extern TwoWire Wire1;
