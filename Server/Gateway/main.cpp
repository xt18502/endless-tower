#include "CommonDef.h"
#include "ConfigManager.h"
#include "Logger.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using SocketHandle = SOCKET;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using SocketHandle = int;
constexpr SocketHandle kInvalidSocket = -1;
#endif

namespace
{
    std::atomic<bool> g_running{true};

    void HandleSignal(int)
    {
        g_running = false;
    }

    void CloseSocket(SocketHandle sock)
    {
#ifdef _WIN32
        closesocket(sock);
#else
        close(sock);
#endif
    }

    std::string FindConfigPath(int argc, char** argv)
    {
        for (int i = 1; i + 1 < argc; ++i)
        {
            if (std::string(argv[i]) == "--config")
            {
                return argv[i + 1];
            }
        }
        if (const char* env = std::getenv("ENDLESS_TOWER_CONFIG"))
        {
            if (*env != '\0')
            {
                return env;
            }
        }
        for (const auto& candidate : {"Config/service_config.json",
                                      "../Config/service_config.json",
                                      "../../Config/service_config.json"})
        {
            if (std::filesystem::exists(candidate))
            {
                return candidate;
            }
        }
        return std::string();
    }
} // namespace

// P0 占位网关：客户端接入最终走 WebSocket，这里只提供 8000 端口的 TCP 探活。
// 收到任意连接返回一个固定的 HTTP 200，供冒烟脚本与负载均衡健康检查使用。
int main(int argc, char** argv)
{
    std::string log_dir = "logs";
    if (const char* env = std::getenv("ENDLESS_TOWER_LOG_DIR"))
    {
        if (*env != '\0') log_dir = env;
    }
    std::error_code ec;
    std::filesystem::create_directories(log_dir, ec);
    Logger::Instance().Initialize("Gateway", log_dir);
    LOG_INFO("Gateway placeholder starting");

    std::string config_path = FindConfigPath(argc, argv);
    uint16_t port = ServicePort::GATEWAY;
    std::string host = "0.0.0.0";
    if (!config_path.empty() && ConfigManager::Instance().Initialize(config_path))
    {
        port = ConfigManager::Instance().GetServicePort("Gateway", port);
        host = ConfigManager::Instance().GetServiceHost("Gateway", host);
    }

#ifdef _WIN32
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0)
    {
        LOG_ERROR("Gateway WSAStartup failed");
        return 1;
    }
#endif

    SocketHandle listen_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_sock == kInvalidSocket)
    {
        LOG_ERROR("Gateway failed to create socket");
        return 1;
    }

    int reuse = 1;
    setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR,
               reinterpret_cast<const char*>(&reuse), sizeof(reuse));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = host == "0.0.0.0" ? INADDR_ANY : inet_addr(host.c_str());

    if (bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        listen(listen_sock, 32) != 0)
    {
        LOG_ERROR("Gateway failed to bind {}:{}", host, port);
        CloseSocket(listen_sock);
        return 1;
    }

    LOG_INFO("Gateway placeholder listening on {}:{} (websocket not implemented yet)", host, port);

    g_running = true;
    std::signal(SIGINT, HandleSignal);
#ifdef SIGTERM
    std::signal(SIGTERM, HandleSignal);
#endif

    const char response[] =
        "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 31\r\nConnection: close\r\n\r\n"
        "gateway placeholder: ws pending";
    constexpr int kResponseLength = sizeof(response) - 1;

    while (g_running.load())
    {
        fd_set read_set;
        FD_ZERO(&read_set);
        FD_SET(listen_sock, &read_set);

        timeval timeout{};
        timeout.tv_sec = 0;
        timeout.tv_usec = 200 * 1000;

        int ready = select(static_cast<int>(listen_sock) + 1, &read_set, nullptr, nullptr, &timeout);
        if (ready <= 0)
        {
            continue;
        }

        SocketHandle client = accept(listen_sock, nullptr, nullptr);
        if (client == kInvalidSocket)
        {
            continue;
        }

        char buffer[512] = {0};
        recv(client, buffer, sizeof(buffer) - 1, 0);
        send(client, response, kResponseLength, 0);
        CloseSocket(client);
    }

    CloseSocket(listen_sock);
#ifdef _WIN32
    WSACleanup();
#endif

    LOG_INFO("Gateway placeholder stopped");
    Logger::Instance().Shutdown();
    return 0;
}
