#pragma once
#include "Arduino.h"
#include <optional>
#include <utility>
#define RADIOLIB_NC UINT32_MAX
#define RADIOLIB_SX127X_RXCONTINUOUS 0
#define RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK 64
#define RADIOLIB_SX126X_MAX_PACKET_LENGTH 255
constexpr int RADIOLIB_ERR_NONE=0,RADIOLIB_ERR_UNKNOWN=-1,RADIOLIB_ERR_TX_TIMEOUT=-5,RADIOLIB_ERR_NULL_POINTER=-1,RADIOLIB_ERR_CHIP_NOT_FOUND=-2,RADIOLIB_ERR_CRC_MISMATCH=-2,RADIOLIB_ERR_PACKET_TOO_LONG=-3,RADIOLIB_ERR_INVALID_OUTPUT_POWER=-13,RADIOLIB_ERR_MEMORY_ALLOCATION_FAILED=-3,RADIOLIB_ERR_SPI_WRITE_FAILED=-16;
constexpr int RADIOLIB_ERR_SPI_CMD_TIMEOUT=-705,RADIOLIB_ERR_SPI_CMD_INVALID=-706,RADIOLIB_ERR_SPI_CMD_FAILED=-707;
constexpr int RADIOLIB_CHANNEL_FREE=1,RADIOLIB_PREAMBLE_DETECTED=2,RADIOLIB_LORA_DETECTED=3;
constexpr int RADIOLIB_ENCODING_MANCHESTER=1;
using Bytes=std::vector<uint8_t>;
using Action=void (*)();
// Gives a code to one call, after the calls to skip.
struct OneError {
    int code=0,skip=0;
    int take(){return code==0 || skip-->0?0:std::exchange(code,0);}
};
struct FakeRadio {
    Bytes rx,tx;
    Bytes rxNext; // Completes between the length query and the data read.
    Action dio=nullptr,fifo=nullptr;
    int readResult=0,txResult=0,beginResult=0,receiveResult=0,fixedResult=0,checkResult=0,cadResult=RADIOLIB_CHANNEL_FREE;
    OneError beginOnce,receiveOnce,fixedOnce,checkOnce;
    // The setter that gives a code, by its name in the trace: always or once.
    const char *refuses=nullptr;
    int refusal=0;
    OneError refusedOnce;
    int setting(const char *name){
        if(!refuses || strcmp(refuses,name)!=0)return 0;
        const int once=refusedOnce.take();
        return once?once:refusal;
    }
    float rssi=-100,snr=3.25,freqError=124.5;
    int codingRate=0; // Of the header of the next frame, 5 to 8. Its read ends it.
    bool irqOnCad=false,irqOnStart=false,irqOnTx=false;
    size_t fifoOffset=0;
    size_t fifoChunk=19;
    Action onFifoRead=nullptr;
    bool edgeDuringRead=false;
    unsigned fifoAdds=0,receives=0,scans=0,begins=0,sleeps=0,checks=0;
    bool absent=false,busy=false; // How the chip answers a probe.
    // The chip on the board, 0 for whatever begin() expects. An SX1272 or SX1273
    // is in reset while the pin is high, every other chip while it is low.
    int fitted=0;
    int resetPin=-1; // Last level, -1 before the first write.
    static bool resetHigh(int model){return model==1272 || model==1273;}
    bool inReset() const{return fitted && resetPin==(resetHigh(fitted)?1:0);}
    bool complete=false;      // The last begin() set everything.
    std::optional<int> power; // dBm, empty while the chip has what its reset left.
    static bool takesPower(int model,int dBm){
        if(resetHigh(model))return dBm>=2 && dBm<=20;
        if(model<1270)return dBm>=-9 && dBm<=22;
        if(model>=1280)return dBm>=-18 && dBm<=13;
        return (dBm>=2 && dBm<=17) || dBm==20;
    }
    int setPower(int model,int dBm){if(!takesPower(model,dBm))return RADIOLIB_ERR_INVALID_OUTPUT_POWER;power=dBm;return 0;}
    // begin() of a driver ends its reset at the level that suits its own model.
    // Like RadioLib it stops at the first error; the power comes near the end.
    int begin(int model,int dBm){
        ++begins;complete=false;power.reset();resetPin=resetHigh(model)?0:1;
        if(fitted && fitted!=model)return RADIOLIB_ERR_CHIP_NOT_FOUND;
        int code=beginOnce.take();
        if(!code)code=beginResult;
        if(!code)code=setPower(model,dBm);
        complete=code==0;
        return code;
    }
    Action onReceive=nullptr; // Runs inside startReceive().
    int reception=0; // A fw::radio::Reception.
    unsigned receptionClears=0;
    float currentLimit=0;
    int fixedLength=-1;
    int fixedSkip=0; // Calls before fixedResult applies.
    // Pins of a CAD that has run. An SX127x tells on the second that it detected one.
    int cadDone=-1,cadDetected=-1;
    bool lateFrame=false; // An interrupt during TX that is not its end.
    int irqPin=-1; // Level of the interrupt pin, -1: as at the end of a transmit.
    bool silentCad=false; // The chip dies in the scan and gives no interrupt.
    bool pinHigh(int pin) const{
        const bool other=cadDetected>=0 && cadResult!=RADIOLIB_CHANNEL_FREE;
        return pin>=0 && !silentCad && pin==(other?cadDetected:cadDone);
    }
};
extern FakeRadio radios[2];
FakeRadio &byCs(int);
void runWorker(int channel);
void emitBytes(int channel,const char *label,const uint8_t *p,size_t n);
void fire(int channel,bool viaFifo);
struct ArduinoHal { ArduinoHal(SPIClass &, SPISettings) {} };
struct Module {
    int cs,irq,reset,gpio;
    Module(ArduinoHal*,int c,int i,int r,int g):cs(c),irq(i),reset(r),gpio(g){}
    uint32_t getIrq() const{return irq;}
    uint32_t getGpio() const{return gpio;}
};
struct SX127x {};
struct OtherChip {};
template<int Model>
struct Chip : std::conditional_t<Model/10==127,SX127x,OtherChip> {
    static constexpr int model=Model;
    Module *mod;
    explicit Chip(Module *m):mod(m){printf("RF%d chip(%d,%d,%d,%d)\n",channel(),Model,m->irq,m->reset,m->gpio);f().dio=f().fifo=nullptr;f().cadDone=f().cadDetected=-1;}
    ~Chip(){printf("RF%d destroy\n",channel());}
    FakeRadio &f(){return byCs(mod->cs);}
    int channel() const{return mod->cs==15 ? 1 : 2;}
    int sleep(){++f().sleeps;printf("RF%d sleep\n",channel());return 0;}
    size_t getPacketLength(bool update){size_t n=f().rx.size();printf("RF%d length %d %zu\n",channel(),update,n);if(!f().rxNext.empty())f().rx=f().rxNext;return n;}
    // RadioLib copies the smaller of the requested and the current length.
    int readData(uint8_t *p,size_t n){f().codingRate=0;if(f().rxNext.empty())assert(n==f().rx.size());f().rxNext.clear();n=std::min(n,f().rx.size());std::copy_n(f().rx.begin(),n,p);emitBytes(channel(),"read",p,n);printf("RF%d read result %d\n",channel(),f().readResult);return f().readResult;}
    int setDataShaping(uint8_t n){printf("RF%d shaping %u\n",channel(),n);return f().setting("shaping");}
    int setSyncWord(uint8_t *p,uint8_t n){emitBytes(channel(),"sync",p,n);return f().setting("sync");}
    int setFrequency(float n){printf("RF%d frequency %.6f\n",channel(),n);return 0;}
    void setRfSwitchPins(uint32_t rx,uint32_t tx){printf("RF%d pins %u %u\n",channel(),rx,tx);}
    float getSNR(){printf("RF%d snr %.2f\n",channel(),f().snr);return f().snr;}
    int transmit(uint8_t *p,size_t n,uint8_t addr){assert(f().complete);f().tx.assign(p,p+n);emitBytes(channel(),"transmit",p,n);if(f().irqOnTx){fire(channel(),true);runWorker(channel());}if(f().dio)fire(channel(),false);printf("RF%d tx result %d addr %u\n",channel(),f().txResult,addr);return f().txResult;}
    int startTransmit(uint8_t *p,size_t n,uint8_t addr){assert(f().complete);f().tx.assign(p,p+n);emitBytes(channel(),"startTransmit",p,n);printf("RF%d tx result %d addr %u\n",channel(),f().txResult,addr);if(f().irqOnStart)fire(channel(),false);return f().txResult;}
    int finishTransmit(){printf("RF%d finishTransmit\n",channel());return 0;}
    int startChannelScan(){
        ++f().scans;printf("RF%d CAD %d\n",channel(),f().cadResult);
        if(f().irqOnCad){f().irqOnCad=false;fire(channel(),false);}
        if(f().cadResult<0)return f().cadResult;
        f().cadDone=mod->irq;f().cadDetected=Model/10==127?mod->gpio:-1;
        return 0;
    }
    int getChannelScanResult(){return f().cadResult;}
};
using SX1272=Chip<1272>;using SX1273=Chip<1273>;using SX1276=Chip<1276>;using SX1278=Chip<1278>;using SX1279=Chip<1279>;
using SX1262=Chip<1262>;using SX1268=Chip<1268>;using SX1280=Chip<1280>;using SX1281=Chip<1281>;using SX1282=Chip<1282>;
