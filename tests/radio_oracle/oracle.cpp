#include "radio_policy.h"
#include "Arduino.h"
#include "RadioLib.h"
#include "WiFiClient.h"
#include "LibAPRSesp.h"
#include "config.h"
#include "radio/chip_settings.h"
#include "radio/rx_info.h"
#include "app/statistics.h"
#include <array>

Configuration config;
statusType status{};
WiFiClient aprsClient;
extern rfRxInfoType pollRx;
FakeRadio radios[2];
int taskId=0;
static uint32_t clockMs=1000;
static int rxCallbacks=0,txCallbacks=0;
static std::array<int,2> channelCallbacks{};
static bool lastTxSuccess=false,txStateInCallback=false;
static unsigned settingsReads=0;
static Bytes lastBody;

struct Worker {void (*fn)(void *)=nullptr; void *arg=nullptr; int channel=0;};
static Worker workers[2];
struct WorkerYield {};
static void (*onMillis)()=nullptr;
// A wait without an end is a fault of the library, and its trace would fill the
// disk. The longest scenario waits 10.4 s and reads the clock 12 million times.
static void endless(const char *what){
    fflush(stdout);
    fprintf(stderr,"ERROR: endless wait, the scenario %s\n",what);
    abort();
}
uint32_t millis(){
    static unsigned long reads=0;
    if(++reads>50000000)endless("read the clock 50 million times");
    if(onMillis)onMillis();
    return clockMs;
}
static void (*onDelay)(unsigned long)=nullptr;
void delay(unsigned long n){
    static unsigned long waited=0;
    if((waited+=n)>60000)endless("waited 60 s in delay()");
    printf("delay %lu\n",n);clockMs+=n;if(onDelay)onDelay(n);
}
long random(long low,long high){assert(low<high);printf("random %ld %ld -> %ld\n",low,high,low);return low;}
extern "C" time_t time(time_t *out) noexcept {constexpr time_t fixed=1797856200;if(out)*out=fixed;return fixed;}
FakeRadio &byCs(int cs){assert(cs==15 || cs==25);return radios[cs==15?0:1];}
void pinMode(int pin,int mode){printf("pin %d mode %d\n",pin,mode);}
// A probe selects the chip itself; RadioLib is replaced as a whole.
static int selectedCs=-1;
void digitalWrite(int pin,int level){
    if(pin==15 || pin==25)selectedCs=level==LOW?pin:-1;
    else printf("pin %d level %d\n",pin,level);
    if(pin==3)radios[0].resetPin=level;
    if(pin==23)radios[1].resetPin=level;
}
static int (*pinLevel)(int)=nullptr;
int digitalRead(int pin){
    if(pinLevel)return pinLevel(pin);
    for(const FakeRadio &radio:radios)if(pin==radio.cadDone || pin==radio.cadDetected)return radio.pinHigh(pin);
#ifdef RF2
    if(pin==config.rf1.dio0_gpio)return radios[1].busy;
#endif
    assert(pin==config.rf.dio0_gpio);return radios[0].busy;
}
uint8_t spiTransfer(uint8_t out){
    assert(selectedCs>=0);
    printf("RF%d probe %02x\n",selectedCs==15?1:2,out);
    const FakeRadio &chip=byCs(selectedCs);
    return chip.absent || chip.inReset()?0:0x22;
}
void detachInterrupt(int pin){printf("detach %d\n",pin);}
static bool noTaskMemory=false;
int xTaskCreatePinnedToCore(void (*fn)(void *),const char *name,unsigned stack,void *arg,int priority,TaskHandle_t *out,int core){
    int channel=strcmp(name,"taskADDFifo1")==0?2:1;
    if(noTaskMemory)return errCOULD_NOT_ALLOCATE_REQUIRED_MEMORY;
    auto &worker=workers[channel-1];
    assert(!worker.fn);
    worker={fn,arg,channel};*out=&worker;
    printf("task create RF%d %s %u %d %d\n",channel,name,stack,priority,core);
    return pdPASS;
}
void vTaskDelete(TaskHandle_t p){assert(p->fn);printf("task delete RF%d\n",p->channel);p->fn=nullptr;}
void vTaskDelay(unsigned){assert(taskId>0);throw WorkerYield{};}
void runWorker(int channel){auto &w=workers[channel-1];assert(w.fn && taskId==0);taskId=channel;try{w.fn(w.arg);assert(false);}catch(const WorkerYield&){} taskId=0;}
void fire(int channel,bool viaFifo){
    auto &r=radios[channel-1];Action action=viaFifo?r.fifo:r.dio;
    assert(action);
    printf("RF%d IRQ %s\n",channel,viaFifo?"fifo":"packet");action();
}
void emitBytes(int channel,const char *label,const uint8_t *p,size_t n){printf("RF%d %s %zu ",channel,label,n);for(size_t i=0;i<n;i++)printf("%02x",p[i]);puts("");}
void LED_Status(uint8_t r,uint8_t g,uint8_t b){printf("LED %u %u %u\n",r,g,b);}
void aprs_rf_callback(const AX25FrameView &frame){
    ++rxCallbacks;++channelCallbacks.at(pollRx.rfch-1);lastBody.assign(frame.data,frame.data+frame.length);
    emitBytes(pollRx.rfch,"callback body",frame.data,frame.length);
    printf("RF%u callback rpt %u signal %.3f %.3f %.3f\n",pollRx.rfch,frame.rptCount,pollRx.rssi,pollRx.snr,pollRx.freqErr);
}
static bool settingsChange=false; // The live settings are not those of the chips.
bool radioReadSettings(uint32_t *seen,void (*apply)(const fw::radio::RadioSettings *)){
    if(settingsChange)return false;
    ++settingsReads;
    fw::radio::RadioSettings wanted[fw::feature::radios];
    for(uint8_t i=0;i<fw::feature::radios;i++)wanted[i]=fw::radio::chipSettings(config,i+1);
    apply(wanted);++*seen;return true;
}
static bool setUpRadio(uint8_t channel){return APRS_init(channel,fw::radio::chipSettings(config,channel));}
void radioNoteTxQueued(bool queued){if(queued)status.txCount++;else status.dropCount++;}
void aprs_tx_callback(bool success){++txCallbacks;lastTxSuccess=success;txStateInCallback=ax25_stateTx;printf("RF1 callback tx %d\n",success);}
static const std::string shortPacket="N0CALL-1>APE32L,WIDE1-1:!1300.00N/10000.00E>abc";
static const std::string longPacket=shortPacket+std::string(90,'X');
static const std::string secondPacket="N1TEST>APRS:>a short report";
static Bytes bytes(const std::string &s){return Bytes(s.begin(),s.end());}
static Bytes ax25Packet(const std::string &s){
    Bytes v(255);
    size_t n=ax25_encode_tnc2(v.data(),v.size(),s.data(),s.size());
    assert(n>0);v.resize(n);return v;
}
static Bytes prefixPacket(const std::string &s){Bytes out{0x3c,0xff,1};out.insert(out.end(),s.begin(),s.end());return out;}
static Bytes transform(Bytes v,bool nrzi,bool scramble){
    bool state=false;
    uint32_t history=0xffffffff;
    for(auto &b:v){
        uint8_t out=0;
        for(int i=0;i<8;i++){
            bool bit=(b>>i)&1;
            if(nrzi){if(!bit)state=!state;bit=state;}
            if(scramble){bit^=((history>>16)^(history>>11))&1;history=(history<<1)|bit;}
            out|=bit<<(7-i);
        }
        b=out;
    }
    return v;
}
static Bytes fixtureG3ruh(const std::string &s){
    Bytes out(7,0x7e);auto frame=ax25Packet(s);out.insert(out.end(),frame.begin(),frame.end());
    return transform(out,true,true);
}
static Bytes stuffWithCrc(Bytes data){
    uint16_t crc=0xffff;
    for(auto b:data){for(int j=0;j<8;j++){bool x=((crc^b)&1);crc>>=1;if(x)crc^=0x8408;b>>=1;}}
    crc=~crc;data.push_back(crc&0xff);data.push_back(crc>>8);
    Bytes stuffed{0x7e,0x7e,0};
    unsigned bit=0,ones=0;
    auto append=[&](bool value){stuffed.back()|=value<<bit;if(++bit==8){bit=0;stuffed.push_back(0);}};
    for(auto b:data){for(int j=0;j<8;j++){
        bool value=(b>>j)&1;append(value);
        if(value){if(++ones==5){append(false);ones=0;}}else ones=0;
    }}
    for(int f=0;f<2;f++)for(int j=0;j<8;j++)append((0x7e>>j)&1);
    return stuffed;
}
static Bytes fixtureAis(){
    Bytes msg(21);
    auto field=[&](unsigned offset,unsigned n,uint32_t value){for(unsigned i=0;i<n;i++){unsigned bit=offset+i;msg[bit/8]|=((value>>(n-i-1))&1)<<(7-bit%8);}};
    field(0,6,1);field(8,30,123456789);field(50,10,50);
    field(61,28,100*600000);field(89,27,13*600000);field(116,12,1234);
    field(128,9,123);field(137,6,20);
    return transform(stuffWithCrc(msg),true,false);
}
static void configure(int mode,int type,bool fifo,bool ax25){
    config.rf.en=true;config.rf.mode=mode;config.rf.type=type;config.rf.ax25=ax25;
    config.rf.nss_gpio=15;config.rf.dio0_gpio=4;config.rf.dio1_gpio=fifo||type==RF_SX1262?1:-1;
    config.rf.reset_gpio=3;config.rf.rx_gpio=21;config.rf.tx_gpio=-1;
    config.rf.sclk_gpio=13;config.rf.miso_gpio=12;config.rf.mosi_gpio=11;
    config.rf.freq=433.775;config.rf.freq_offset=1200;config.rf.bw=125;config.rf.sf=12;
    config.rf.cr=5;config.rf.sync=0x12;config.rf.power=10;config.rf.preamble=8;
    config.rf.br=9.6;config.rf.encoding=0;config.rf.shaping=1;config.rf.rx_boost=true;config.rf.lna_ext=3;
    config.rf.cad=false;config.rf.truncate=false;
#ifdef RF2
    config.rf1.truncate=false;
    config.rf1.en=true;config.rf1.mode=mode;config.rf1.type=type;config.rf1.ax25=ax25;
    config.rf1.nss_gpio=25;config.rf1.dio0_gpio=24;config.rf1.dio1_gpio=fifo||type==RF_SX1262?22:-1;
    config.rf1.reset_gpio=23;config.rf1.rx_gpio=26;config.rf1.tx_gpio=27;
    config.rf1.freq=434.125;config.rf1.freq_offset=-200;config.rf1.bw=62.5;config.rf1.sf=10;
    config.rf1.cr=6;config.rf1.sync=0x34;config.rf1.power=5;config.rf1.preamble=12;
    config.rf1.br=4.8;config.rf1.encoding=1;config.rf1.shaping=2;config.rf1.rx_boost=false;config.rf1.lna_ext=1;
    config.rf1.cad=false;
#endif
    radios[0].rssi=-127;radios[1].rssi=-73;radios[1].snr=-5.5;radios[1].freqError=-913;
}
static void init(bool expected=true){
    bool result=setUpRadio(1);printf("RF1 init %d\n",result);assert(result==expected);
#ifdef RF2
    result=setUpRadio(2);printf("RF2 init %d\n",result);assert(result==expected);
#endif
}
void checkLinks(); // library.cpp
extern bool failuresExpected; // Set by a case that makes a radio fail.
static void poll(const char *label){
    printf("POLL %s at %u\n",label,clockMs);
    bool value=APRS_poll();
    checkLinks();
    printf("POLL result %d txState %d rxCb %d txCb %d counts %u %u",value,ax25_stateTx.load(),rxCallbacks,txCallbacks,status.txCount.load(),status.dropCount.load());
#ifdef RF2
    printf(" rf2Busy %d",APRS_rf2TxBusy());
#endif
    puts("");
}
static void tick(uint32_t delta){clockMs+=delta;printf("advance %u -> %u\n",delta,clockMs);}
static void send(int channel,const std::string &text){
    Bytes v=bytes(text);printf("SEND RF%d %zu\n",channel,v.size());
    if(channel==1)APRS_sendTNC2Pkt(v.data(),v.size());
#ifdef RF2
    else {APRS_sendTNC2Pkt2(v.data(),v.size());printf("queued busy %d\n",APRS_rf2TxBusy());}
#endif
    // Deliberately destroy caller storage after the enqueue operation.
    std::fill(v.begin(),v.end(),0x5a);
}
static void inject(int channel,const Bytes &v,bool fifo,int result=0){
    auto &r=radios[channel-1];r.rx=v;r.readResult=result;assert(r.fifoOffset==0);
    emitBytes(channel,"inject",v.data(),v.size());
    if(fifo){
        size_t rounds=(v.size()+r.fifoChunk-1)/r.fifoChunk;
        for(size_t i=0;i<rounds;i++){fire(channel,true);runWorker(channel);}
    }else fire(channel,false);
}
static void rxBoth(const Bytes &packet,bool fifo,bool valid){
    int before=rxCallbacks;
    inject(1,packet,fifo);
#ifdef RF2
    inject(2,packet,fifo);
#endif
    poll("rx both");
#ifdef RF2
    assert(rxCallbacks-before==(valid?2:0));
#else
    assert(rxCallbacks-before==(valid?1:0));
#endif
}
static void txBoth(const std::string &s,bool success,bool fifo,bool secondaryAccept=true){
    int before=txCallbacks;radios[0].txResult=radios[1].txResult=success?0:-7;
    radios[0].irqOnTx=fifo&&s.size()>60;
    send(1,s);
#ifdef RF2
    send(2,s);
#endif
    poll("tx start");
    assert(txCallbacks==before+1 && lastTxSuccess==success);
#ifdef RF2
    if(success && secondaryAccept){assert(APRS_rf2TxBusy());fire(2,false);poll("tx done");}
    assert(!APRS_rf2TxBusy());
#endif
    radios[0].irqOnTx=false;
}
static void checkGuard(bool expected){
    RadioRestoreGuard guard;
    printf("restore guard %d\n",bool(guard));
    assert(bool(guard)==expected);
}
static void cadenceCase(){
    configure(RF_MODE_LoRa,RF_SX1262,false,true);
    config.rf.cad=true;
    radios[0].cadResult=RADIOLIB_LORA_DETECTED;
#ifdef RF2
    config.rf1.cad=true;radios[1].cadResult=RADIOLIB_PREAMBLE_DETECTED;
#endif
    init();
    send(1,shortPacket);
#ifdef RF2
    send(2,shortPacket);send(2,secondPacket); // Occupied pending slot.
#endif
    inject(1,prefixPacket(secondPacket),false);
#ifdef RF2
    inject(2,prefixPacket(secondPacket),false);
#endif
    poll("IRQ takes priority before CAD");
    assert(ax25_stateTx && txCallbacks==0);
    poll("CAD busy");
    assert(ax25_stateTx && txCallbacks==0);
    checkGuard(true);
    tick(100);
    poll("CAD backoff no scan");
    inject(1,ax25Packet(secondPacket),false);
#ifdef RF2
    inject(2,ax25Packet(secondPacket),false);
#endif
    poll("RX during CAD backoff");
    tick(101);
    radios[0].cadResult=RADIOLIB_CHANNEL_FREE;
    radios[0].irqOnCad=true;
#ifdef RF2
    radios[1].cadResult=RADIOLIB_CHANNEL_FREE;
    radios[1].irqOnCad=true;
#endif
    poll("CAD free IRQ ignored during claim");
    assert(!ax25_stateTx && txCallbacks==1 && lastTxSuccess);
#ifdef RF2
    assert(APRS_rf2TxBusy());checkGuard(false);
    fire(2,false);poll("complete CAD TX");assert(!APRS_rf2TxBusy());
#endif
    checkGuard(true);
    send(1,secondPacket);
    radios[0].cadResult=RADIOLIB_LORA_DETECTED;
#ifdef RF2
    send(2,secondPacket);radios[1].cadResult=RADIOLIB_PREAMBLE_DETECTED;
#endif
    poll("CAD busy again");tick(2999);poll("CAD pretimeout");
    assert(ax25_stateTx);
    tick(201);poll("CAD wait timeout transmits");
    assert(!ax25_stateTx && txCallbacks==2);
#ifdef RF2
    fire(2,false);poll("complete timeout CAD TX");
#endif
    send(1,secondPacket);radios[0].cadResult=-8;
#ifdef RF2
    send(2,secondPacket);radios[1].cadResult=-8;
#endif
    poll("CAD unsupported sends");
    assert(!ax25_stateTx && txCallbacks==3);
#ifdef RF2
    fire(2,false);poll("complete unsupported CAD TX");
#endif
    tick(900001);poll("RF1 receive timeout reinitialize");
}
#ifdef RF2
static void asyncCase(){
    configure(RF_MODE_LoRa,RF_SX1262,false,false);
    init();
    send(2,shortPacket);send(2,secondPacket);
    assert(APRS_rf2TxBusy());checkGuard(true);
    poll("start async");
    assert(APRS_rf2TxBusy());checkGuard(false);
    bool reinit=setUpRadio(2);printf("RF2 init busy %d\n",reinit);assert(!reinit);
    send(2,secondPacket);send(2,shortPacket);
    send(1,shortPacket);
    poll("RF1 TX while RF2 active");assert(txCallbacks==1);
    int before=rxCallbacks;
    inject(1,ax25Packet(secondPacket),false);
    poll("RF1 RX while RF2 active");assert(rxCallbacks==before+1);
    const RadioConfig &c=config.rf1;
    tick(fw::radio::txLimitMs(fw::radio::loraOnAirMs(shortPacket.size()+3,c.sf,c.bw,c.cr,c.preamble))-1);
    poll("RF2 timeout boundary");assert(APRS_rf2TxBusy());
    tick(1);poll("RF2 timed out");assert(APRS_rf2TxBusy());
    checkGuard(true);
    poll("start pending frame");
    checkGuard(false);
    fire(2,false);poll("finish second");assert(!APRS_rf2TxBusy());
    radios[1].irqOnStart=true;send(2,secondPacket);poll("synchronous TX done during start");
    assert(APRS_rf2TxBusy());
    poll("finish synchronous IRQ");assert(!APRS_rf2TxBusy());
    radios[1].irqOnStart=false;
    send(2,shortPacket);poll("start before disable");config.rf1.en=false;
    fire(2,false);poll("finish TX while disabled");assert(!APRS_rf2TxBusy());
    config.rf1.en=true;assert(setUpRadio(2));
    send(2,shortPacket);config.rf1.en=false;poll("drop pending on disable");assert(!APRS_rf2TxBusy());
}
static void duringFifoRead(){
    assert(taskId==2);
    int owner=taskId;taskId=0;
    poll("RF2 poll while FIFO locked");
    assert(APRS_rf2TxBusy());
    taskId=owner;
}
static void fifoTakeoverCase(){
    configure(RF_MODE_GFSK,RF_SX1278,true,true);init();
    send(2,shortPacket);
    auto &r=radios[1];
    r.rx=transform(ax25Packet(secondPacket),false,false);
    r.onFifoRead=duringFifoRead;
    r.edgeDuringRead=true;
    fire(2,true);
    runWorker(2);
    assert(r.tx.empty());
    while(r.fifoOffset<r.rx.size()){
        fire(2,true);runWorker(2);
    }
    poll("FIFO ready takes priority over TX");
    assert(rxCallbacks==1 && r.tx.empty() && APRS_rf2TxBusy());
    poll("TX after FIFO receive");assert(!r.tx.empty());
    fire(2,false);poll("TX complete");assert(!APRS_rf2TxBusy());
}
static void mixedCase(){
    configure(RF_MODE_G3RUH,RF_SX1278,true,true);
    config.rf1.mode=RF_MODE_LoRa;
    config.rf1.type=RF_SX1262;
    config.rf1.ax25=false;
    init();
    send(2,longPacket);poll("RF2 starts long LoRa TX");
    inject(1,fixtureG3ruh(shortPacket),true);poll("RF1 G3RUH RX while RF2 TX active");
    assert(channelCallbacks[0]==1 && APRS_rf2TxBusy());
    send(1,longPacket);radios[0].irqOnTx=true;poll("RF1 G3RUH FIFO TX while RF2 TX active");
    assert(txCallbacks==1 && APRS_rf2TxBusy());
    radios[0].irqOnTx=false;
    fire(2,false);poll("RF2 TX complete");
    inject(2,prefixPacket(secondPacket),false);inject(1,fixtureG3ruh(secondPacket),true);
    poll("mixed receive to independent owners");assert(channelCallbacks[0]==2&&channelCallbacks[1]==1);
    configure(RF_MODE_LoRa,RF_SX1262,false,true);
    config.rf1.type=RF_SX1278;config.rf1.mode=RF_MODE_GFSK;
    config.rf1.dio1_gpio=22;
    init();
    inject(1,ax25Packet(shortPacket),false);inject(2,transform(ax25Packet(secondPacket),false,false),true);
    poll("mixed reverse RX");assert(channelCallbacks[0]==3&&channelCallbacks[1]==2);
    txBoth(secondPacket,true,false);
}
static void fixedFailCase(){
    failuresExpected=true;
    configure(RF_MODE_GFSK,RF_SX1278,true,true);init();
    send(2,secondPacket);radios[1].fixedResult=-4;
    poll("fixed length mode fails TX and rearm");assert(!APRS_rf2TxBusy());
    radios[1].fixedResult=0;
    send(2,secondPacket);poll("start after reinitialize");
    radios[1].fixedResult=-4;
    fire(2,false);poll("rearm fixed mode failure after TX done");
    assert(!APRS_rf2TxBusy());
    radios[1].fixedResult=0;
    inject(2,transform(ax25Packet(secondPacket),false,false),true);
    poll("RX after reinitialize");assert(rxCallbacks==1);
}
#endif
static void initFailCase(){
    failuresExpected=true;
    configure(RF_MODE_G3RUH,RF_SX1278,true,true);
    radios[0].beginResult=radios[1].beginResult=-10;
    init(false);radios[0].beginResult=radios[1].beginResult=0;
    tick(60000);poll("FSK receive timeout reinitialize");
    configure(RF_MODE_LoRa,RF_SX1262,false,false);init();
    rxBoth(prefixPacket(secondPacket),false,true);
}
static void modeCase(const std::string &mode){
    bool fifo=mode.find("fifo")!=std::string::npos;
    bool sx127x=fifo||mode.find("fixed")!=std::string::npos;
    bool ax25=mode.find("text")==std::string::npos;
    int rfmode=RF_MODE_LoRa;
    if(mode.find("g3ruh")==0)rfmode=RF_MODE_G3RUH;
    else if(mode.find("gfsk")==0)rfmode=RF_MODE_GFSK;
    else if(mode.find("ais")==0)rfmode=RF_MODE_AIS;
    configure(rfmode,sx127x?RF_SX1278:RF_SX1262,fifo,ax25);
    init();
    if(rfmode==RF_MODE_LoRa){
        rxBoth(prefixPacket(shortPacket),false,true);rxBoth(ax25Packet(secondPacket),false,true);
        int before=rxCallbacks;inject(1,prefixPacket(shortPacket),false,RADIOLIB_ERR_CRC_MISMATCH);
#ifdef RF2
        inject(2,ax25Packet(secondPacket),false,-8);
#endif
        poll("rx failure");assert(rxCallbacks==before);
        rxBoth(Bytes{0xff,0,1,2,3,4,5,6,7,8,9,10},false,false);
        rxBoth(Bytes{},false,false);
    }else if(rfmode==RF_MODE_G3RUH){
        rxBoth(fixtureG3ruh(shortPacket),fifo,true);
        rxBoth(fixtureG3ruh(secondPacket),fifo,true);
        rxBoth(Bytes(25,0),fifo,false);
    }else if(rfmode==RF_MODE_GFSK){
        auto wire=[&](const std::string &s){return transform(ax25Packet(s),false,false);};
        rxBoth(wire(shortPacket),fifo,true);rxBoth(wire(secondPacket),fifo,true);
        rxBoth(Bytes(21,0),fifo,false);
    }else{
        rxBoth(fixtureAis(),false,true);rxBoth(Bytes(21,0),false,false);
    }
    txBoth(sx127x&&!fifo?secondPacket:shortPacket,true,false,ax25 || rfmode==RF_MODE_LoRa || rfmode==RF_MODE_GFSK);
    txBoth(secondPacket,false,false);
    if(fifo)txBoth(longPacket,true,true,false);
    // Check that a long RX/TX does not contaminate the next shorter turn.
    if(!sx127x || fifo){
        if(rfmode==RF_MODE_LoRa)rxBoth(prefixPacket(longPacket),false,true);
        else if(rfmode==RF_MODE_G3RUH)rxBoth(fixtureG3ruh(longPacket),fifo,true);
        else if(rfmode==RF_MODE_GFSK)rxBoth(transform(ax25Packet(longPacket),false,false),fifo,true);
        if(rfmode!=RF_MODE_AIS)txBoth(secondPacket,true,false,ax25 || rfmode==RF_MODE_LoRa || rfmode==RF_MODE_GFSK);
    }
    // Oversize AX.25 or LoRa-text enqueue has a bounded capacity.
    if(ax25||rfmode==RF_MODE_LoRa){
        std::string tooLong=shortPacket+std::string(290,'Q');
        auto dropped=status.dropCount.load();
        send(1,tooLong);
#ifdef RF2
        send(2,tooLong);assert(status.dropCount==dropped+2 && !APRS_rf2TxBusy());
#else
        assert(status.dropCount==dropped+1);
#endif
        assert(!ax25_stateTx);poll("oversize enqueue rejected");
    }
    poll("idle");
    assert(APRS_rest(RadioRest::Asleep)==RestAnswer::Resting);
    poll("sleep no rx");
    APRS_resume();
    config.rf.en=false;
#ifdef RF2
    config.rf1.en=false;
#endif
    init();
}
#ifdef RF2
static void fskLimits(){
    for (const bool fifo : {false,true}) {
        configure(RF_MODE_GFSK,RF_SX1278,fifo,false);
        init();
        // The limits are those of the encoded AX.25 frame, not of the text.
        unsigned tried[3]={};
        for (const size_t size : {secondPacket.size(), size_t(60), size_t(200), size_t(300)}) {
            const auto line=secondPacket+std::string(size-secondPacket.size(),'x');
            Bytes wire(600);
            wire.resize(ax25_encode_tnc2(wire.data(),wire.size(),line.data(),line.size()));
            const size_t encoded=wire.size();
            for (int channel : {1,2}) {
                const bool allowed=encoded && (encoded<=64 || (channel==1 && fifo && encoded<=255));
                const auto sent=status.txCount.load(), dropped=status.dropCount.load();
                send(channel,line);
                assert(status.txCount==sent+allowed && status.dropCount==dropped+!allowed);
                assert((channel==1 ? ax25_stateTx.load() : APRS_rf2TxBusy())==allowed);
                if (!allowed) continue;
                ++tried[encoded<=64?0:1];
                radios[channel-1].irqOnTx=(encoded>64);
                poll("FSK limit");
                assert(radios[channel-1].tx==transform(wire,false,false));
                if (channel==2) { fire(2,false); poll("end RF2"); }
            }
        }
        // Both a short frame and, with DIO1, one over the FIFO of the chip went out.
        assert(tried[0]>=2 && (tried[1]>0)==fifo);
    }
    configure(RF_MODE_G3RUH,RF_SX1278,false,false);
    init();
    // With the stored flag off the FSK modes still send AX.25.
    send(1,secondPacket);send(2,secondPacket);
    assert(ax25_stateTx && APRS_rf2TxBusy());
}
// The bytes on air of a frame that fits.
static Bytes onAir(int mode,const std::string &s){
    return mode==RF_MODE_G3RUH?fixtureG3ruh(s):transform(ax25Packet(s),false,false);
}
// The body of a frame as the receiver of that radio delivers it, which needs a good FCS.
static Bytes received(int channel,const Bytes &wire,bool fifo){
    const int before=rxCallbacks;
    inject(channel,wire,fifo);poll("receive truncated");
    assert(rxCallbacks==before+1);
    return lastBody;
}
// Sends a frame too long for the FIFO and checks what left the radio. Returns how much
// of the information is left.
static size_t checkTruncated(int channel,int mode,bool fifo,const std::string &header,const std::string &info){
    const size_t prefix=mode==RF_MODE_G3RUH?7:0;
    const auto sent=status.txCount.load(),dropped=status.dropCount.load();
    send(channel,header+":"+info);
    assert(status.txCount==sent+1 && status.dropCount==dropped);
    poll("truncated TX");
    const Bytes wire=radios[channel-1].tx;
    assert(wire.size()<=64);
    if(channel==2){fire(2,false);poll("end truncated RF2");}
    // The same header as that of a frame that was never cut.
    const Bytes whole=received(channel,onAir(mode,header+":"+info.substr(0,8)),fifo);
    const Bytes body=received(channel,wire,fifo);
    assert(body.size()+8>whole.size());
    const size_t keep=body.size()+8-whole.size();
    assert(keep<=info.size());
    // Encoded again from the shortened text: its length, and with GFSK every byte.
    assert(ax25Packet(header+":"+info.substr(0,keep)).size()+prefix==wire.size());
    if(mode==RF_MODE_GFSK)assert(onAir(mode,header+":"+info.substr(0,keep))==wire);
    // As much as fits: any longer start of the information is over the limit.
    for(size_t more=keep+1;more<=info.size();++more)
        assert(ax25Packet(header+":"+info.substr(0,more)).size()+prefix>64);
    assert(std::equal(whole.begin(),whole.end()-8,body.begin()));
    assert(std::equal(body.end()-keep,body.end(),info.begin()));
    return keep;
}
static void fskTruncate(){
    const std::string plain="N0CALL-1>APE32L",digis="N0CALL-1>APE32L,WIDE1-1,WIDE2-2";
    std::string info;
    for(int i=0;i<200;i++)info+=char('A'+i%26);
    for(int mode : {RF_MODE_GFSK, RF_MODE_G3RUH}){
        for(bool fifo : {false,true}){
            configure(mode,RF_SX1278,fifo,false);
            config.rf.truncate=config.rf1.truncate=true;
            init();
            for(int channel : {1,2}){
                // RF1 with DIO1 takes a long frame, so it is not cut.
                if(channel==1 && fifo){
                    const auto sent=status.txCount.load();
                    send(1,plain+":"+info.substr(0,60));
                    assert(status.txCount==sent+1);
                    radios[0].irqOnTx=true;poll("long frame RF1");
                    assert(radios[0].tx.size()==ax25Packet(plain+":"+info.substr(0,60)).size()+(mode==RF_MODE_G3RUH?7:0));
                    radios[0].irqOnTx=false;
                    continue;
                }
                const size_t without=checkTruncated(channel,mode,fifo,plain,info);
                const size_t with=checkTruncated(channel,mode,fifo,digis,info);
                fprintf(stderr,"truncated: mode %d RF%d information %zu bytes, %zu with two digipeaters\n",
                        mode,channel,without,with);
                assert(without==(mode==RF_MODE_GFSK?43u:36u) && with==(mode==RF_MODE_GFSK?29u:22u));
            }
        }
    }
    // A character of several bytes (UTF-8) is not cut in the middle.
    configure(RF_MODE_GFSK,RF_SX1278,false,false);
    config.rf.truncate=true;
    init();
    std::string thai;
    for(int i=0;i<30;i++)thai+="\xE0\xB8\x81";
    for(const std::string lead : {"", "a", "ab"}){
        const std::string text=lead+thai;
        size_t keep=lead.size();
        while(ax25Packet(plain+":"+text.substr(0,keep+3)).size()<=64)keep+=3;
        send(1,plain+":"+text);poll("truncated Thai TX");
        assert(radios[0].tx==onAir(RF_MODE_GFSK,plain+":"+text.substr(0,keep)));
    }
    // Not one byte of information fits behind eight digipeaters, and a header that
    // cannot be encoded stays refused.
    configure(RF_MODE_GFSK,RF_SX1278,false,false);
    config.rf.truncate=config.rf1.truncate=true;
    init();
    const std::string full="N0CALL-1>APE32L,A1,A2,A3,A4,A5,A6,A7,A8:"+info;
    for(const std::string &line : {full, std::string("no header at all, only a long line of text ")+info,
                                   plain+":"+info+std::string(1,'\0')}){
        for(int channel : {1,2}){
            const auto sent=status.txCount.load(),dropped=status.dropCount.load();
            send(channel,line);
            assert(status.txCount==sent && status.dropCount==dropped+1);
        }
        assert(!ax25_stateTx && !APRS_rf2TxBusy());
    }
    // Other chips and LoRa have other limits, and the setting changes none of them.
    const std::string tooLong=plain+":"+std::string(300,'x');
    for(int mode : {RF_MODE_GFSK, RF_MODE_LoRa}){
        configure(mode,mode==RF_MODE_LoRa?RF_SX1278:RF_SX1262,false,mode==RF_MODE_LoRa);
        config.rf.truncate=config.rf1.truncate=true;
        init();
        for(int channel : {1,2}){
            const auto dropped=status.dropCount.load();
            send(channel,tooLong);
            assert(status.dropCount==dropped+1);
        }
    }
}
static void fskRoundTrip(){
    for(int mode : {RF_MODE_LoRa, RF_MODE_GFSK, RF_MODE_G3RUH}){
        for(bool ax25 : {true, false}){
            if(!ax25 && mode!=RF_MODE_GFSK)continue;
            configure(mode,RF_SX1278,false,ax25);
            init();
            radios[0].tx.clear();radios[1].tx.clear();
            txBoth(secondPacket,true,false);
            assert(!radios[0].tx.empty() && radios[1].tx==radios[0].tx);
            const int before=rxCallbacks;
            inject(1,radios[0].tx,false);poll("loop RF1");
            assert(rxCallbacks==before+1);
            const Bytes expected=lastBody;
            inject(1,radios[1].tx,false);poll("loop RF2");
            assert(rxCallbacks==before+2 && lastBody==expected);
        }
    }
}
#endif
static void gfskCrcCase(){
    configure(RF_MODE_GFSK,RF_SX1262,false,false);
    init();
    const Bytes wire=transform(ax25Packet(secondPacket),false,false);
    Bytes broken=wire;broken[broken.size()/2]^=0x55;
    const int before=rxCallbacks;
    const unsigned armed=radios[0].receives;
    // The FCS of the frame decides, not the CRC of the chip.
    inject(1,broken,false);poll("bad FCS");
    assert(rxCallbacks==before && radios[0].receives>armed);
    inject(1,wire,false,RADIOLIB_ERR_SPI_CMD_TIMEOUT);poll("failed read");
    assert(rxCallbacks==before);
    inject(1,wire,false,RADIOLIB_ERR_CRC_MISMATCH);poll("bad chip CRC, good FCS");
    assert(rxCallbacks==before+1);
}
int main(int argc,char **argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    assert(argc==2);std::string name=argv[1];printf("CASE %s\n",argv[1]);
    if(name=="cadence")cadenceCase();
    else if(name=="gfsk-crc")gfskCrcCase();
    else if(name=="init-fail")initFailCase();
#ifdef RF2
    else if(name=="fsk-limits")fskLimits();
    else if(name=="fsk-roundtrip")fskRoundTrip();
    else if(name=="fsk-truncate")fskTruncate();
    else if(name=="async")asyncCase();
    else if(name=="fixed-fail")fixedFailCase();
    else if(name=="fifo-takeover")fifoTakeoverCase();
    else if(name=="mixed")mixedCase();
#endif
    else modeCase(name);
}
