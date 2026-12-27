#pragma once

#include <Arduino.h>
#include <cassert>

// An INA219 at 0x40 with the arithmetic of its data sheet (TI SBOS448).
struct Ina219Chip {
    uint16_t config = 0x399f, calibration = 0;
    int16_t shunt = 0;       // 10 uV a step.
    uint16_t bus = 0;        // 4 mV a step, before the shift by three.
    int notReady = 0;        // Reads of the bus register before the first conversion is done.
    uint16_t reg(uint8_t pointer) const
    {
        if (notReady > 0 && pointer >= 1 && pointer <= 4)
            return 0; // As after a reset.
        const int32_t current = int32_t(shunt) * calibration / 4096;
        switch (pointer)
        {
        case 0: return config;
        case 1: return uint16_t(shunt);
        case 2: return uint16_t(bus << 3 | 2); // Conversion ready.
        case 3: return uint16_t(std::abs(current) * bus / 5000);
        case 4: return uint16_t(current);
        case 5: return calibration;
        default: assert(false); return 0;
        }
    }
};

struct TwoWire {
    Ina219Chip chip;
    uint8_t regs[256]{};
    int shortRead = -1;
    int nack = -1;
    int polls = 0;
    int measuring = 0, bmeBursts = 0;
    bool nackForced = false, nackDrive = false;
    int statusReads = 0, bursts = 0;
    int busy = 0;
    bool held = false;
    bool present = true;

    bool begin() { return true; }
    void end() {}
    void setClock(uint32_t) {}
    uint32_t getTimeOut() { return 50; }
    void beginTransmission(uint8_t address)
    {
        assert(address == 0x40 || address == 0x76 || address == 0x5a);
        address_ = address;
        size_ = 0;
    }
    size_t write(const uint8_t *data, size_t size)
    {
        assert(size_ + size <= sizeof(sent_));
        if (size)
            std::memcpy(sent_ + size_, data, size);
        size_ += size;
        return size;
    }
    uint8_t endTransmission(bool = true)
    {
        if (!present)
            return 2;
        if (size_)
            pointer_ = sent_[0];
        if (address_ != 0x40) {
            if (size_ && pointer_ == nack)
                return 2;
            if (nackForced && pointer_ == 0xf4 && size_ == 2 && (sent_[1] & 3) == 1)
                return 2;
            if (nackDrive && address_ == 0x5a && pointer_ == 1 && size_ == 2 && sent_[1] == 0x10)
                return 2;
            if (address_ == 0x5a && pointer_ == 0xff)
                return 0; // Software reset sequence, not a register block.
            for (size_t i = 1; i < size_; ++i)
                regs[pointer_ + i - 1] = sent_[i];
            return 0;
        }
        if (size_ == 3)
        {
            assert(pointer_ == 0 || pointer_ == 5);
            (pointer_ ? chip.calibration : chip.config) = uint16_t(sent_[1] << 8 | sent_[2]);
        }
        return 0;
    }
    uint8_t requestFrom(uint8_t address, uint8_t size, uint8_t)
    {
        if (address != 0x40) {
            assert(address == address_ && held);
            at_ = 0;
            if (address == 0x5a && pointer_ == 0)
                ++statusReads;
            if (address == 0x5a && pointer_ == 2) {
                ++bursts;
                assert(size == 8);
            }
            if (pointer_ == 0xf3) {
                assert(++polls < 128);
                regs[0xf3] = polls <= busy;
                if ((regs[0xf4] & 3) == 1) {
                    if (measuring > 0) {
                        --measuring;
                        regs[0xf3] |= 8;
                    } else {
                        regs[0xf4] &= 0xfc; // Forced mode returns to sleep.
                    }
                }
            }
            if (pointer_ == 0xf7) {
                assert(size == 8);
                ++bmeBursts;
            }
            return pointer_ == shortRead ? size - 1 : size;
        }
        assert(address == 0x40 && size == 2);
        at_ = 0;
        return present ? size : 0;
    }
    int read()
    {
        if (address_ != 0x40)
            return regs[pointer_ + at_++];
        const uint16_t value = chip.reg(pointer_);
        if (at_ && pointer_ == 2 && chip.notReady > 0)
            --chip.notReady;
        return at_++ ? value & 0xff : value >> 8;
    }

private:
    uint8_t address_ = 0;
    uint8_t sent_[8]{}, pointer_ = 0, at_ = 0;
    size_t size_ = 0;
};
inline TwoWire Wire;
