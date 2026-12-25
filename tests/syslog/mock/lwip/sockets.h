#pragma once
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
int lwip_socket(int domain, int type, int protocol);
int lwip_close(int socket);
ssize_t lwip_sendto(int socket, const void *data, size_t size, int flags, const sockaddr *to, socklen_t length);
