#include "bus/serial_target.h"

using fw::bus::SerialEndpoint;
using fw::bus::SerialRole;
using fw::bus::kSerialTarget;
using fw::bus::resolveSerialRoute;
using fw::bus::sameLocalPort;

static_assert(kSerialTarget.uartCount == SOC_UART_NUM);
static_assert(kSerialTarget.hpUartCount == SOC_UART_HP_NUM);
static_assert(kSerialTarget.usbCdcOnBoot == EXPECT_CDC);
static_assert(kSerialTarget.hasSerial2 == EXPECT_SERIAL2);
static_assert(sameLocalPort(1, 4, kSerialTarget) == !EXPECT_CDC);
static_assert(sameLocalPort(4, 1, kSerialTarget) == !EXPECT_CDC);
static_assert(resolveSerialRoute(SerialRole::At, 4, kSerialTarget) ==
              (EXPECT_CDC ? SerialEndpoint::UsbCdc : SerialEndpoint::Uart0));
static_assert(resolveSerialRoute(SerialRole::Gnss, 3, kSerialTarget) ==
              (EXPECT_SERIAL2 ? SerialEndpoint::Uart2 : SerialEndpoint::Unsupported));
static_assert(resolveSerialRoute(SerialRole::Gnss, 4, kSerialTarget) == SerialEndpoint::Tcp);
static_assert(resolveSerialRoute(SerialRole::Modbus, 3, kSerialTarget) ==
              (SOC_UART_HP_NUM > 2 ? SerialEndpoint::Uart2 : SerialEndpoint::Unsupported));
static_assert(resolveSerialRoute(SerialRole::External, 2, kSerialTarget) ==
              (SOC_UART_HP_NUM > 2 ? SerialEndpoint::Uart2 : SerialEndpoint::Unsupported));

int main() {}
