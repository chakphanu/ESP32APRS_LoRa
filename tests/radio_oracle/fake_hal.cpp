#include "radio_hal.h"

bool IRadioHal::fifoGet(volatile uint8_t*,int,volatile int*){return false;}
template<class T> int16_t RadioHal<T>::begin(float freq,float bw,uint8_t sf,uint8_t cr,uint8_t sync,int8_t power,uint16_t preamble,uint8_t gain,float tcxo){
    printf("RF%d begin %.6f %.2f %u %u %u %d %u %u %.2f\n",radio->channel(),freq,bw,sf,cr,sync,power,preamble,gain,tcxo);return radio->f().begin(T::model,power);
}
template<class T> int16_t RadioHal<T>::begin(){return begin(0,0,0,0,0,0,0,0,0);}
template<class T> int16_t RadioHal<T>::beginFSK(float freq,float br,float dev,float bw,int8_t power,uint16_t preamble,bool ook,float tcxo,bool ldo){
    printf("RF%d beginFSK %.6f %.2f %.2f %.2f %d %u %d %.2f %d\n",radio->channel(),freq,br,dev,bw,power,preamble,ook,tcxo,ldo);return radio->f().begin(T::model,power);
}
template<class T> int16_t RadioHal<T>::autoLDRO(){printf("RF%d autoLDRO\n",radio->channel());return 0;}
template<class T> int16_t RadioHal<T>::forceLDRO(bool e){printf("RF%d forceLDRO %d\n",radio->channel(),e);return 0;}
template<class T> int16_t RadioHal<T>::setCRC(uint8_t n,uint16_t initial,uint16_t poly,bool inverted){printf("RF%d crc %u %04x %04x %d\n",radio->channel(),n,initial,poly,inverted);return radio->f().setting("crc");}
template<class T> void RadioHal<T>::setDio0Action(void (*fn)()){radio->f().dio=fn;printf("RF%d attach packet\n",radio->channel());}
template<class T> int16_t RadioHal<T>::startReceive(uint8_t len,uint8_t mode){radio->f().fifoOffset=0;++radio->f().receives;printf("RF%d receive %u %u\n",radio->channel(),len,mode);if(radio->f().onReceive)radio->f().onReceive();const int once=radio->f().receiveOnce.take();return once?once:radio->f().receiveResult;}
template<class T> bool RadioHal<T>::fifoAdd(uint8_t *p,int total,int *remain){assert(*remain>0);++radio->f().fifoAdds;emitBytes(radio->channel(),"fifoAdd",p,total);*remain=0;return true;}
template<class T> bool RadioHal<T>::fifoGet(volatile uint8_t *p,int total,volatile int *received){
    auto &f=radio->f();assert(*received==(int)f.fifoOffset);
    if(f.onFifoRead){auto hook=f.onFifoRead;f.onFifoRead=nullptr;hook();}
    if(f.edgeDuringRead){f.edgeDuringRead=false;fire(radio->channel(),true);}
    size_t n=std::min(f.fifoChunk,f.rx.size()-f.fifoOffset);assert(*received+(int)n<=total);
    for(size_t i=0;i<n;i++)p[*received+i]=f.rx[f.fifoOffset+i];
    emitBytes(radio->channel(),"fifoGet",f.rx.data()+f.fifoOffset,n);
    f.fifoOffset+=n;*received+=n;
    printf("RF%d fifo count %d\n",radio->channel(),*received);
    return f.fifoOffset==f.rx.size();
}
template<class T> int16_t RadioHal<T>::setCurrentLimit(float n){radio->f().currentLimit=n;printf("RF%d limit %.2f\n",radio->channel(),n);return radio->f().setting("limit");}
template<class T> int16_t RadioHal<T>::setOutputPower(int8_t n){
    printf("RF%d power %d\n",radio->channel(),n);
    if(const int code=radio->f().setting("power"))return code;
    // Production sets only an SX127x here; begin() has set the others.
    return T::model>=1272 && T::model<=1279?radio->f().setPower(T::model,n):0;
}
template<class T> void RadioHal<T>::setFifoEmptyAction(void (*fn)()){radio->f().fifo=fn;printf("RF%d attach fifo empty\n",radio->channel());}
template<class T> void RadioHal<T>::setFifoFullAction(void (*fn)()){radio->f().fifo=fn;printf("RF%d attach fifo full\n",radio->channel());}
template<class T> int16_t RadioHal<T>::setRxBoostedGainMode(bool n){printf("RF%d boost %d\n",radio->channel(),n);return radio->f().setting("boost");}
template<class T> float RadioHal<T>::getRSSI(bool packet,bool skip){printf("RF%d rssi %d %d %.2f\n",radio->channel(),packet,skip,radio->f().rssi);return radio->f().rssi;}
template<class T> float RadioHal<T>::getFrequencyError(bool autocorrect){printf("RF%d freq error %d %.2f\n",radio->channel(),autocorrect,radio->f().freqError);return radio->f().freqError;}
template<class T> int16_t RadioHal<T>::fixedPacketLengthMode(uint8_t n){radio->f().fixedLength=n;printf("RF%d fixed %u\n",radio->channel(),n);auto &f=radio->f();if(const int once=f.fixedOnce.take())return once;if(f.fixedSkip>0){--f.fixedSkip;return 0;}return f.fixedResult;}
template<class T> int16_t RadioHal<T>::transmit(uint8_t *p,size_t n,uint32_t limitMs,bool &sent){assert(limitMs>=100);const int16_t code=radio->transmit(p,n,0);sent=code==0;return code;}
template<class T> int16_t RadioHal<T>::startTransmit(uint8_t *p,size_t n,uint8_t addr){return radio->startTransmit(p,n,addr);}
template<class T> int16_t RadioHal<T>::finishTransmit(bool *){return radio->finishTransmit();}
template<class T> bool RadioHal<T>::release(bool responds, bool &){printf("RF%d release %d\n",radio->channel(),responds);return responds && !radio->f().absent;}
// Not in the trace: these only read.
template<class T> bool RadioHal<T>::transmitDone(){const auto &f=radio->f();return f.irqPin<0?!f.lateFrame:f.irqPin;}
template<class T> int16_t RadioHal<T>::checkReceiver(){auto &f=radio->f();++f.checks;const int once=f.checkOnce.take();return once?once:f.checkResult;}
template<class T> fw::radio::Reception RadioHal<T>::reception(){return static_cast<fw::radio::Reception>(radio->f().reception);}
template<class T> void RadioHal<T>::clearReception(){++radio->f().receptionClears;radio->f().reception=0;}
template<class T> uint8_t RadioHal<T>::rxCodingRate(){return radio->f().codingRate;}
template<class T> int16_t RadioHal<T>::setEncoding(uint8_t n){printf("RF%d encoding %u\n",radio->channel(),n);return radio->f().setting("encoding");}
template class RadioHal<SX1272>;
template class RadioHal<SX1273>;
template class RadioHal<SX1276>;
template class RadioHal<SX1278>;
template class RadioHal<SX1279>;
template class RadioHal<SX1262>;
template class RadioHal<SX1268>;
template class RadioHal<SX1280>;
template class RadioHal<SX1281>;
template class RadioHal<SX1282>;
