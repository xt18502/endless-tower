#pragma once

// 网关的跨平台 socket 兼容层。
// 只封装接入层真正用到的少数几个操作，业务代码不直接接触 winsock/BSD 差异。

#include <cstdint>
#include <cstring>
#include <string>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using SocketHandle = SOCKET;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using SocketHandle = int;
constexpr SocketHandle kInvalidSocket = -1;
#endif

namespace net
{
    inline bool Startup()
    {
#ifdef _WIN32
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
#else
        return true;
#endif
    }

    inline void Cleanup()
    {
#ifdef _WIN32
        WSACleanup();
#endif
    }

    inline void Close(SocketHandle sock)
    {
        if (sock == kInvalidSocket) return;
#ifdef _WIN32
        closesocket(sock);
#else
        ::close(sock);
#endif
    }

    // 主动断开读阻塞，用于优雅停止时唤醒连接线程
    inline void Shutdown(SocketHandle sock)
    {
        if (sock == kInvalidSocket) return;
#ifdef _WIN32
        ::shutdown(sock, SD_BOTH);
#else
        ::shutdown(sock, SHUT_RDWR);
#endif
    }

    inline void SetNonBlocking(SocketHandle sock, bool enabled)
    {
#ifdef _WIN32
        u_long mode = enabled ? 1 : 0;
        ioctlsocket(sock, FIONBIO, &mode);
#else
        int flags = fcntl(sock, F_GETFL, 0);
        if (flags < 0) return;
        fcntl(sock, F_SETFL, enabled ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK));
#endif
    }

    // 设置接收超时，让 recv 周期性返回 0/错误，连接线程才能感知停止信号
    inline void SetRecvTimeout(SocketHandle sock, int milliseconds)
    {
#ifdef _WIN32
        DWORD timeout = static_cast<DWORD>(milliseconds);
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO,
                   reinterpret_cast<const char*>(&timeout), sizeof(timeout));
#else
        timeval timeout{};
        timeout.tv_sec = milliseconds / 1000;
        timeout.tv_usec = (milliseconds % 1000) * 1000;
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
#endif
    }

    inline void SetNoDelay(SocketHandle sock)
    {
        int flag = 1;
        setsockopt(sock, IPPROTO_TCP, TCP_NODELAY,
                   reinterpret_cast<const char*>(&flag), sizeof(flag));
    }

    // 最近一次 socket 调用是否只是“暂时无数据”（超时/非阻塞/连接进行中）
    inline bool LastErrorIsTransient()
    {
#ifdef _WIN32
        const int code = WSAGetLastError();
        return code == WSAEWOULDBLOCK || code == WSAEINTR || code == WSAETIMEDOUT ||
               code == WSAEINPROGRESS || code == WSAEALREADY;
#else
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ||
               errno == EINPROGRESS || errno == EALREADY;
#endif
    }

    inline std::string LastErrorText()
    {
#ifdef _WIN32
        return std::to_string(WSAGetLastError());
#else
        return std::string(std::strerror(errno));
#endif
    }

    // 非阻塞 connect + 短超时探测目标端口，用于 /healthz
    inline bool TcpProbe(const std::string& host, uint16_t port, int timeout_ms)
    {
        if (host.empty() || port == 0) return false;

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        addr.sin_addr.s_addr = inet_addr(host.c_str());
        if (addr.sin_addr.s_addr == INADDR_NONE)
        {
            // 非 IPv4 字面量一律按本机处理，避免 DNS 解析把健康检查拖慢
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        }

        SocketHandle sock = socket(AF_INET, SOCK_STREAM, 0);
        if (sock == kInvalidSocket) return false;

        SetNonBlocking(sock, true);
        const int rc = ::connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
        if (rc == 0)
        {
            Close(sock);
            return true;
        }
        if (!LastErrorIsTransient())
        {
            Close(sock);
            return false;
        }

        bool reachable = false;
#ifdef _WIN32
        fd_set write_set;
        FD_ZERO(&write_set);
        FD_SET(sock, &write_set);
        fd_set error_set;
        FD_ZERO(&error_set);
        FD_SET(sock, &error_set);
        timeval timeout{};
        timeout.tv_sec = timeout_ms / 1000;
        timeout.tv_usec = (timeout_ms % 1000) * 1000;
        if (select(0, nullptr, &write_set, &error_set, &timeout) > 0 &&
            FD_ISSET(sock, &write_set) && !FD_ISSET(sock, &error_set))
        {
            reachable = true;
        }
#else
        pollfd descriptor{};
        descriptor.fd = sock;
        descriptor.events = POLLOUT;
        if (poll(&descriptor, 1, timeout_ms) > 0)
        {
            int error = 0;
            socklen_t length = sizeof(error);
            if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && error == 0)
            {
                reachable = true;
            }
        }
#endif
        Close(sock);
        return reachable;
    }
} // namespace net
