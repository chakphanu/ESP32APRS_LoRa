#pragma once
#include <netdb.h>
int lwip_getaddrinfo(const char *node, const char *service, const addrinfo *hints, addrinfo **found);
void lwip_freeaddrinfo(addrinfo *found);
