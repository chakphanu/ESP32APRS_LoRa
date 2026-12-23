#pragma once

#include <cstdint>

namespace fw::bus {

enum class SerialRole : uint8_t { At, Tnc, Gnss, Modbus, External };
enum class UartDirection : uint8_t { Rx, Tx, RxTx };
enum class SerialEndpoint : uint8_t { Disabled, Unsupported, Uart0, Uart1, Uart2, UsbCdc, Tcp };

struct SerialTraits {
    int uartCount;
    int hpUartCount;
    bool usbCdcOnBoot;
    bool hasSerial2 = true;
};

namespace detail {

constexpr SerialEndpoint uartEndpoint(int channel, int uartCount, bool hasSerial2)
{
    if (channel == 0)
        return SerialEndpoint::Disabled;
    if (channel > uartCount)
        return SerialEndpoint::Unsupported;

    switch (channel)
    {
    case 1: return SerialEndpoint::Uart0;
    case 2: return SerialEndpoint::Uart1;
    case 3: return hasSerial2 ? SerialEndpoint::Uart2 : SerialEndpoint::Unsupported;
    default: return SerialEndpoint::Unsupported;
    }
}

// AT and TNC have the same local channel numbering and Serial alias.
constexpr SerialEndpoint localEndpoint(int channel, const SerialTraits &traits)
{
    if (channel == 4)
    {
        if (traits.usbCdcOnBoot)
            return SerialEndpoint::UsbCdc;
        channel = 1;
    }
    return uartEndpoint(channel, traits.uartCount, traits.hasSerial2);
}

} // namespace detail

// Resolve numeric configuration channels independently of device state and pins.
constexpr SerialEndpoint resolveSerialRoute(SerialRole role, int channel, const SerialTraits &traits)
{
    switch (role)
    {
    case SerialRole::At:
    case SerialRole::Tnc:
        return detail::localEndpoint(channel, traits);
    case SerialRole::Gnss:
        if (channel == 4)
            return SerialEndpoint::Tcp;
        return detail::uartEndpoint(channel, traits.uartCount, traits.hasSerial2);
    case SerialRole::Modbus:
        if (channel > 0 && channel > traits.hpUartCount)
            return SerialEndpoint::Unsupported;
        return detail::uartEndpoint(channel, traits.uartCount, traits.hasSerial2);
    case SerialRole::External:
        // An external driver uses zero-based hardware UART numbers and does not use HardwareSerial globals.
        if (channel < 0 || channel > 2 || channel >= traits.hpUartCount)
            return SerialEndpoint::Unsupported;
        return detail::uartEndpoint(channel + 1, traits.uartCount, true);
    default:
        return SerialEndpoint::Unsupported;
    }
}

constexpr bool sameLocalPort(int a, int b, const SerialTraits &traits)
{
    const auto first = detail::localEndpoint(a, traits);
    return first != SerialEndpoint::Disabled && first != SerialEndpoint::Unsupported &&
           first == detail::localEndpoint(b, traits);
}

} // namespace fw::bus
