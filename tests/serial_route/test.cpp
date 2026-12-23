#include "bus/serial_route.h"

#include <climits>

using fw::bus::SerialEndpoint;
using fw::bus::SerialRole;
using fw::bus::SerialTraits;
using fw::bus::resolveSerialRoute;
using fw::bus::sameLocalPort;

using Role = SerialRole;
using Endpoint = SerialEndpoint;

constexpr SerialTraits threeUarts{3, 3, false};
constexpr SerialTraits threeUartsCdc{3, 3, true};
constexpr SerialTraits twoUarts{2, 2, false};
constexpr SerialTraits lpThirdUart{3, 2, true};
constexpr SerialTraits noLpSerial{3, 2, true, false};

constexpr bool channelsMatch(Role role, const SerialTraits &traits,
                             Endpoint zero, Endpoint one, Endpoint two,
                             Endpoint three, Endpoint four)
{
    return resolveSerialRoute(role, 0, traits) == zero &&
           resolveSerialRoute(role, 1, traits) == one &&
           resolveSerialRoute(role, 2, traits) == two &&
           resolveSerialRoute(role, 3, traits) == three &&
           resolveSerialRoute(role, 4, traits) == four;
}

static_assert(channelsMatch(Role::At, threeUarts, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Uart2, Endpoint::Uart0));
static_assert(channelsMatch(Role::At, threeUartsCdc, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Uart2, Endpoint::UsbCdc));
static_assert(channelsMatch(Role::At, twoUarts, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Unsupported, Endpoint::Uart0));
static_assert(channelsMatch(Role::At, lpThirdUart, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Uart2, Endpoint::UsbCdc));
static_assert(channelsMatch(Role::At, noLpSerial, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Unsupported, Endpoint::UsbCdc));

static_assert(channelsMatch(Role::Tnc, threeUarts, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Uart2, Endpoint::Uart0));
static_assert(channelsMatch(Role::Tnc, threeUartsCdc, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Uart2, Endpoint::UsbCdc));
static_assert(channelsMatch(Role::Tnc, twoUarts, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Unsupported, Endpoint::Uart0));
static_assert(channelsMatch(Role::Tnc, lpThirdUart, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Uart2, Endpoint::UsbCdc));
static_assert(channelsMatch(Role::Tnc, noLpSerial, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Unsupported, Endpoint::UsbCdc));

static_assert(channelsMatch(Role::Gnss, threeUarts, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Uart2, Endpoint::Tcp));
static_assert(channelsMatch(Role::Gnss, threeUartsCdc, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Uart2, Endpoint::Tcp));
static_assert(channelsMatch(Role::Gnss, twoUarts, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Unsupported, Endpoint::Tcp));
static_assert(channelsMatch(Role::Gnss, lpThirdUart, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Uart2, Endpoint::Tcp));
static_assert(channelsMatch(Role::Gnss, noLpSerial, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Unsupported, Endpoint::Tcp));

static_assert(channelsMatch(Role::Modbus, threeUartsCdc, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Uart2, Endpoint::Unsupported));
static_assert(channelsMatch(Role::Modbus, threeUarts, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Uart2, Endpoint::Unsupported));
static_assert(channelsMatch(Role::Modbus, twoUarts, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Unsupported, Endpoint::Unsupported));
static_assert(channelsMatch(Role::Modbus, lpThirdUart, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Unsupported, Endpoint::Unsupported));
static_assert(channelsMatch(Role::Modbus, noLpSerial, Endpoint::Disabled, Endpoint::Uart0,
                            Endpoint::Uart1, Endpoint::Unsupported, Endpoint::Unsupported));

static_assert(channelsMatch(Role::External, threeUarts, Endpoint::Uart0, Endpoint::Uart1,
                            Endpoint::Uart2, Endpoint::Unsupported, Endpoint::Unsupported));
static_assert(channelsMatch(Role::External, threeUartsCdc, Endpoint::Uart0, Endpoint::Uart1,
                            Endpoint::Uart2, Endpoint::Unsupported, Endpoint::Unsupported));
static_assert(channelsMatch(Role::External, twoUarts, Endpoint::Uart0, Endpoint::Uart1,
                            Endpoint::Unsupported, Endpoint::Unsupported, Endpoint::Unsupported));
static_assert(channelsMatch(Role::External, lpThirdUart, Endpoint::Uart0, Endpoint::Uart1,
                            Endpoint::Unsupported, Endpoint::Unsupported, Endpoint::Unsupported));
static_assert(channelsMatch(Role::External, noLpSerial, Endpoint::Uart0, Endpoint::Uart1,
                            Endpoint::Unsupported, Endpoint::Unsupported, Endpoint::Unsupported));

constexpr bool invalidChannels()
{
    constexpr Role roles[] = {Role::At, Role::Tnc, Role::Gnss, Role::Modbus, Role::External};
    constexpr int channels[] = {-1, -256, INT_MIN, 5, 255, 256, 257, INT_MAX};
    for (const auto role : roles)
        for (const auto channel : channels)
            if (resolveSerialRoute(role, channel, threeUartsCdc) != Endpoint::Unsupported)
                return false;
    return true;
}
static_assert(invalidChannels());

static_assert(sameLocalPort(1, 4, threeUarts));
static_assert(sameLocalPort(4, 1, threeUarts));
static_assert(!sameLocalPort(1, 4, threeUartsCdc));
static_assert(!sameLocalPort(4, 1, threeUartsCdc));
static_assert(sameLocalPort(4, 4, threeUartsCdc));
static_assert(sameLocalPort(1, 1, twoUarts));
static_assert(sameLocalPort(2, 2, twoUarts));
static_assert(sameLocalPort(3, 3, threeUarts));
static_assert(sameLocalPort(3, 3, lpThirdUart));
static_assert(!sameLocalPort(3, 3, twoUarts));
static_assert(!sameLocalPort(3, 3, noLpSerial));
static_assert(!sameLocalPort(0, 0, threeUarts));
static_assert(!sameLocalPort(-1, -1, threeUarts));
static_assert(!sameLocalPort(5, 5, threeUarts));
static_assert(!sameLocalPort(257, 1, threeUarts));

// Real UART availability is checked before selecting an endpoint.
constexpr SerialTraits noUarts{0, 0, false};
constexpr SerialTraits noUartsCdc{0, 0, true};
constexpr SerialTraits oneUart{1, 1, false};
constexpr SerialTraits oversizedCounts{INT_MAX, INT_MAX, false};
static_assert(resolveSerialRoute(Role::At, 1, noUarts) == Endpoint::Unsupported);
static_assert(resolveSerialRoute(Role::At, 4, noUarts) == Endpoint::Unsupported);
static_assert(resolveSerialRoute(Role::At, 4, noUartsCdc) == Endpoint::UsbCdc);
static_assert(resolveSerialRoute(Role::Gnss, 4, noUarts) == Endpoint::Tcp);
static_assert(resolveSerialRoute(Role::Tnc, 2, oneUart) == Endpoint::Unsupported);
static_assert(resolveSerialRoute(Role::Modbus, 1, noUarts) == Endpoint::Unsupported);
static_assert(resolveSerialRoute(Role::External, 0, noUarts) == Endpoint::Unsupported);
static_assert(resolveSerialRoute(Role::External, 1, oneUart) == Endpoint::Unsupported);
static_assert(resolveSerialRoute(Role::External, 3, oversizedCounts) == Endpoint::Unsupported);
static_assert(resolveSerialRoute(Role::External, INT_MAX, oversizedCounts) == Endpoint::Unsupported);
static_assert(resolveSerialRoute(Role::Modbus, INT_MAX, oversizedCounts) == Endpoint::Unsupported);
static_assert(!sameLocalPort(4, 4, noUarts));
static_assert(!sameLocalPort(1, 4, noUarts));
static_assert(!sameLocalPort(1, 2, threeUarts));

int main() {}
