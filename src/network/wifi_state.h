#pragma once

#include <IPAddress.h>
#include <WiFiMulti.h>
#include <WString.h>

// The station, the access point and what it was last started with.
extern WiFiMulti wifiMulti;
extern IPAddress ap_ip;
extern IPAddress ap_mask;
extern IPAddress ap_leaseStart;
extern IPAddress ap_dns;
extern String currentAPSSID;
extern String currentAPPass;
