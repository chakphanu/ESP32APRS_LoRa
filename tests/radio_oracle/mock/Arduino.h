#pragma once
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>
using byte = uint8_t;
#define IRAM_ATTR
#define DRAM_ATTR
#define log_d(...) ((void)0)
#define log_w(...) ((void)0)
inline unsigned errorLogs=0;
#define log_e(...) (++errorLogs)
#define _BV(x) (1U<<(x))
#define cli() ((void)0)
#define sei() ((void)0)
constexpr int VSPI=1, HSPI=2, FSPI=3, INPUT=0, OUTPUT=1, LOW=0, HIGH=1, MSBFIRST=1, SPI_MODE0=0, HEX=16;
class String {
    // The Arduino String short-string storage is inline. Preserve the
    // first bytes for legacy AIS sprintf calls that pass String through varargs.
    char shortText[16]{};
    std::string s;
    void updateShort(){if(s.size()<sizeof(shortText))strcpy(shortText,s.c_str());else shortText[0]=0;}
public:
    String() = default;
    String(const char *v):s(v){updateShort();}
    String(char c):s(c ? std::string(1,c) : std::string()){updateShort();}
    String(size_t n):s(std::to_string(n)){updateShort();}
    String(unsigned char n,int radix) { char b[16]; assert(radix==16); snprintf(b,sizeof(b),"%x",n); s=b;updateShort(); }
    size_t length() const {return s.size();}
    const char *c_str() const {return s.c_str();}
    void clear(){s.clear();updateShort();}
    String &operator+=(const String &v){s+=v.s;updateShort();return *this;}
    friend String operator+(String a,const String &b){return a+=b;}
};
struct SPISettings {SPISettings(int hz,int o,int m){assert(hz==2000000 && o==MSBFIRST && m==SPI_MODE0);}};
uint8_t spiTransfer(uint8_t);
inline int spiPins[3]; // Of the last begin().
struct SPIClass {
    explicit SPIClass(int){}
    void begin(int sclk,int miso,int mosi){spiPins[0]=sclk;spiPins[1]=miso;spiPins[2]=mosi;printf("SPI %d %d %d\n",sclk,miso,mosi);}
    void beginTransaction(const SPISettings &){}
    void endTransaction(){}
    uint8_t transfer(uint8_t out){return spiTransfer(out);}
};
struct ESPType {int getFreeHeap(){return 123456;}};
inline ESPType ESP;
uint32_t millis();
void delay(unsigned long);
long random(long,long);
inline int digitalPinToInterrupt(int pin){return pin;}
void detachInterrupt(int);
void pinMode(int,int);
void digitalWrite(int,int);
int digitalRead(int);
#include <freertos/task.h>
