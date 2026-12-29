#ifndef MEO_STD_ADDRESS_H
#define MEO_STD_ADDRESS_H
#include <stdint.h>
#include <string.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#endif

static int64_t meoAddress(uint8_t *data, int64_t size) {
    if (size != 256 || data[255] || !data[1]) return -6;
    int lookup = data[0];
#ifdef _WIN32
    WSADATA w;
    if (WSAStartup(MAKEWORD(2,2), &w)) return -7;
#endif
    struct addrinfo hints = {0}, *list = NULL;
    hints.ai_family = lookup == 6 ? AF_INET6 : lookup == 4 ? AF_INET : AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    int64_t result = -8;
    unsigned char raw[16];
    int family = AF_UNSPEC;
    char *host = (char *)(data + 1);
    if (!lookup) {
        if (inet_pton(AF_INET, host, raw) == 1) family = AF_INET;
        else if (inet_pton(AF_INET6, host, raw) == 1) family = AF_INET6;
    } else if (!getaddrinfo(host, NULL, &hints, &list)) {
        for (struct addrinfo *it = list; it; it = it->ai_next) {
            if (!it->ai_addr) continue;
            if (it->ai_family == AF_INET) {
                memcpy(raw, &((struct sockaddr_in *)it->ai_addr)->sin_addr, 4);
            } else if (it->ai_family == AF_INET6 && !((struct sockaddr_in6 *)it->ai_addr)->sin6_scope_id) {
                memcpy(raw, &((struct sockaddr_in6 *)it->ai_addr)->sin6_addr, 16);
            } else continue;
            family = it->ai_family;
            break;
        }
    }
    if (list) freeaddrinfo(list);
    if (family != AF_UNSPEC && inet_ntop(family, raw, host, 255)) {
        data[0] = family == AF_INET ? 4 : 6;
        result = 1 + (int64_t)strlen(host);
    }
#ifdef _WIN32
    if (WSACleanup()) return -7;
#endif
    return result;
}
static int64_t meoNumericAddress(void *p) { return meoAddress(p, 256); }
#endif
