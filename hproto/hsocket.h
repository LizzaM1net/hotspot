#pragma once

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

using HSocket = SOCKET;
using HSocketLength = int;
inline constexpr HSocket kInvalidSocket = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

using HSocket = int;
using HSocketLength = socklen_t;
inline constexpr HSocket kInvalidSocket = -1;
#endif

bool hsocket_startup();
void hsocket_cleanup();
bool hsocket_valid(HSocket sock);
void hsocket_close(HSocket sock);
int hsocket_last_error();
bool hsocket_retryable(int error);
bool hsocket_set_recv_timeout(HSocket sock, int timeoutMs);
bool hsocket_wait_readable(HSocket sock, int timeoutMs);
void hsocket_disable_udp_connreset(HSocket sock);
