#pragma once

#include <IPAddress.h>
#include <WiFiMulti.h>
#include <WString.h>

// The application defines these objects to preserve startup order.
extern WiFiMulti wifiMulti;
extern IPAddress ap_ip;
extern IPAddress ap_mask;
extern IPAddress ap_leaseStart;
extern IPAddress ap_dns;
extern String currentAPSSID;
extern String currentAPPass;
