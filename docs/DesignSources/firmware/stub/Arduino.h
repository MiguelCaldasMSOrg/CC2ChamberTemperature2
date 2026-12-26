#pragma once
inline unsigned long strlen(const char*s){unsigned long n=0;while(s[n])n++;return n;}
#include "cstdint"
constexpr float NAN=__builtin_nanf("");
inline bool isnan(float x){return x!=x;}
inline char* strcpy(char*d,const char*){return d;}
inline int snprintf(char*,unsigned long,const char*,...){return 0;}
template<class T> T min(T a,T b){return a<b?a:b;} template<class T> T max(T a,T b){return a>b?a:b;}
#define IRAM_ATTR
#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define INPUT 0
#define INPUT_PULLDOWN 2
#define CHANGE 3
#define ESP_ARDUINO_VERSION_MAJOR 3
inline void pinMode(int,int){} inline void digitalWrite(int,int){} inline int digitalRead(int){return 0;}
inline uint32_t millis(){return 0;} inline uint32_t micros(){return 0;} inline float sqrtf(float x){return x;} inline void delay(uint32_t){} inline int64_t esp_timer_get_time(){return 0;}
inline int digitalPinToInterrupt(int p){return p;} inline void attachInterrupt(int,void(*)(),int){}
inline void tone(int,unsigned,unsigned long){}
template<class T,class A,class B> T constrain(T x,A a,B b){return x<a?a:(x>b?b:x);}
struct hw_timer_t{}; inline hw_timer_t* timerBegin(uint32_t){return nullptr;} inline void timerAttachInterrupt(hw_timer_t*,void(*)()){}
inline void timerAlarm(hw_timer_t*,uint64_t,bool,uint64_t){}
struct SerialC{void begin(int){} void println(const char*){} template<class...A> void printf(const char*,A...){}}; extern SerialC Serial;

typedef void* TaskHandle_t; inline void vTaskDelay(int){}
inline int xTaskCreatePinnedToCore(void(*)(void*),const char*,int,void*,int,TaskHandle_t*,int){return 1;}
