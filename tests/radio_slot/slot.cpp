// Keep the actual config constants, without pulling in application hardware.
#define MAIN_H
#include "radio_slot.h"
#include <cstdio>
#include <type_traits>

static_assert(!std::is_move_constructible_v<RadioSlot>);
static_assert(!std::is_copy_constructible_v<RadioSlot>);

// Stub only the specializations normally linked from radio_hal.cpp.
bool IRadioHal::fifoGet(volatile uint8_t*, int, volatile int*) { return false; }
template<class T> int16_t RadioHal<T>::begin(float,float,uint8_t,uint8_t,uint8_t,int8_t,uint16_t,uint8_t,float) { return 0; }
template<class T> int16_t RadioHal<T>::begin() { return 0; }
template<class T> int16_t RadioHal<T>::beginFSK(float,float,float,float,int8_t,uint16_t,bool,float,bool) { return 0; }
template<class T> int16_t RadioHal<T>::autoLDRO() { return 0; }
template<class T> int16_t RadioHal<T>::forceLDRO(bool) { return 0; }
template<class T> int16_t RadioHal<T>::setCRC(uint8_t,uint16_t,uint16_t,bool) { return 0; }
static unsigned dio0Registrations;
template<class T> void RadioHal<T>::setDio0Action(void (*handler)()) {
    assert(handler);
    ++dio0Registrations;
}
template<class T> int16_t RadioHal<T>::startReceive(uint8_t,uint8_t) { return 0; }
template<class T> bool RadioHal<T>::fifoAdd(uint8_t*,int,int*) { return false; }
template<class T> bool RadioHal<T>::fifoGet(volatile uint8_t*,int,volatile int*) { return false; }
template<class T> int16_t RadioHal<T>::setCurrentLimit(float) { return 0; }
template<class T> int16_t RadioHal<T>::setOutputPower(int8_t) { return 0; }
template<class T> void RadioHal<T>::setFifoEmptyAction(void (*)()) {}
template<class T> void RadioHal<T>::setFifoFullAction(void (*)()) {}
template<class T> int16_t RadioHal<T>::setRxBoostedGainMode(bool) { return 0; }
template<class T> float RadioHal<T>::getRSSI(bool,bool) { return radio->mod->irq; }
template<class T> float RadioHal<T>::getFrequencyError(bool) { return radio->mod->gpio; }
template<class T> int16_t RadioHal<T>::fixedPacketLengthMode(uint8_t) { return 0; }
template<class T> int16_t RadioHal<T>::transmit(uint8_t*,size_t,uint32_t,bool&) { return 0; }
template<class T> int16_t RadioHal<T>::startTransmit(uint8_t*,size_t,uint8_t) { return 0; }
template<class T> bool RadioHal<T>::transmitDone() { return true; }
template<class T> int16_t RadioHal<T>::finishTransmit(bool *) { return 0; }
template<class T> bool RadioHal<T>::release(bool, bool &) { return true; }
template<class T> int16_t RadioHal<T>::checkReceiver() { return 0; }
template<class T> fw::radio::Reception RadioHal<T>::reception() { return fw::radio::Reception::None; }
template<class T> uint8_t RadioHal<T>::rxCodingRate() { return 0; }
template<class T> void RadioHal<T>::clearReception() {}
template<class T> int16_t RadioHal<T>::setEncoding(uint8_t) { return 0; }

void checkLive(int n) {
    assert(hals == n && modules == n && chips == n);
    assert(created - destroyed == n);
}

int main() {
    SPIClass spi;
    RadioSlot first, second;
    first.clear();
    checkLive(0);
    IRadioHal *other = second.configure(spi, RF_SX1276, false, 12, 13, 14, 15);
    checkLive(1);
    const struct { uint8_t type; int model; bool sx127x; } models[] = {
        {RF_SX1262,1262,false}, {RF_SX1268,1268,false}, {RF_SX1272,1272,true},
        {RF_SX1273,1273,true}, {RF_SX1276,1276,true}, {RF_SX1278,1278,true},
        {RF_SX1279,1279,true}, {RF_SX1280,1280,false}, {RF_SX1281,1281,false},
        {RF_SX1282,1282,false}
    };
    int previous = -1;
    for (int i = 0; i < 1000; ++i) {
        const auto &m = models[(i/2) % 10];
        assert(!RadioSlot::usesFifo(m.type, RF_MODE_LoRa, 5));
        assert(!RadioSlot::usesFifo(m.type, RF_MODE_AIS, 5));
        assert(!RadioSlot::usesFifo(m.type, RF_MODE_GFSK, -1));
        assert(RadioSlot::usesFifo(m.type, RF_MODE_G3RUH, 5) == m.sx127x);
        assert(RadioSlot::usesFifo(m.type, RF_MODE_GFSK, 5) == m.sx127x);
        const bool fifo = m.sx127x && i % 2;
        auto *current = first.configure(spi, m.type, fifo, 2, 3, 4, 5);
        checkLive(2);
        assert(created == i+2 && destroyed == i);
        assert(detaches == i && lastPin == previous);
        previous = m.sx127x && !fifo ? 3 : 5;
        assert(current->sleep() == m.model && current->getPacketLength() == 2);
        assert(current->getRSSI() == (m.sx127x ? 3 : 5));
        assert(current->getFrequencyError() == (m.sx127x ? 5 : 3));
        assert(other->sleep() == 1276 && other->getPacketLength() == 12);
    }
    first.clear();
    first.clear();
    checkLive(1);
    assert(detaches == 1000 && lastPin == previous);
    second.clear();
    checkLive(0);
    assert(detaches == 1001 && lastPin == 13);
    // An unconnected packet IRQ must not detach an unrelated GPIO.
    first.configure(spi, RF_SX1262, false, 2, 3, 4, -1);
    checkLive(1);
    first.clear();
    checkLive(0);
    assert(detaches == 1001 && lastPin == 13);
    // Only an attached second pin is detached when a FIFO radio is replaced.
    auto *fifoRadio = first.configure(spi, RF_SX1278, true, 2, 6, 4, 5);
    auto done = []() {};
    first.attachFifoTxDone(*fifoRadio, -1, done);
    first.attachFifoTxDone(*fifoRadio, 5, done);
    assert(dio0Registrations == 0);
    first.attachFifoTxDone(*fifoRadio, 6, done);
    first.attachFifoTxDone(*fifoRadio, 6, done);
    assert(dio0Registrations == 1);
    first.configure(spi, RF_SX1262, false, 2, 3, 4, 9);
    assert(detaches == 1003 && lastPin == 6);
    first.clear();
    assert(detaches == 1004 && lastPin == 9);
    checkLive(0);
    puts("RadioSlot lifecycle passed: 1000 cycles, 10 models, 2 slots");
}
