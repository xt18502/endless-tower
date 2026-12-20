#pragma once

#include "NetCompat.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>

// 最小可用的 RFC6455 实现：只覆盖网关需要的部分
//   - 握手：解析 HTTP Upgrade 请求，计算 Sec-WebSocket-Accept
//   - 数据帧：文本/二进制/延续帧、ping/pong、close，客户端掩码解码
// 不做扩展协商（permessage-deflate 等），也不处理二进制分片之外的高级特性。
namespace websocket
{
    struct HttpRequest
    {
        std::string method;
        std::string path;        // 不含 query
        std::string raw_target;  // 原始 request-target
        std::string version;
        std::map<std::string, std::string> headers; // key 统一小写

        std::string Header(const std::string& name) const;
        bool HasHeader(const std::string& name) const;
        // 从 query string 中取参数，不存在返回空串
        std::string QueryParam(const std::string& name) const;
        bool IsWebSocketUpgrade() const;
    };

    // 读取并解析 HTTP 请求头，成功返回 true（读到 \r\n\r\n 为止）
    // leftover 返回与请求头同一个 TCP 段里提前到达的数据（客户端可能把首帧粘在握手后面）
    bool ReadHttpRequest(SocketHandle sock, HttpRequest& request, std::string& leftover,
                         std::string& error);

    std::string ComputeAcceptKey(const std::string& client_key);

    // 发送完整 HTTP 响应并保持连接关闭语义由调用方决定
    // extra_headers 为已格式化好的 "Name: value\r\n" 片段（调用方负责过滤非法字符）
    bool SendHttpResponse(SocketHandle sock, int status_code, const std::string& reason,
                          const std::string& content_type, const std::string& body,
                          const std::string& extra_headers = std::string());

    // 完成 101 切换
    bool Upgrade(SocketHandle sock, const HttpRequest& request, std::string& error,
                 const std::string& extra_headers = std::string());

    class Connection
    {
    public:
        explicit Connection(SocketHandle sock, std::string preloaded = {})
            : sock_(sock), buffer_(std::move(preloaded)) {}

        // 读取一条完整消息；返回 false 表示连接已结束或出错
        bool ReadMessage(std::string& message);

        bool SendText(const std::string& text);
        bool SendBinary(const std::string& data);
        bool SendClose(uint16_t code, const std::string& reason);

        bool closed() const { return closed_; }
        const std::string& error() const { return error_; }

    private:
        enum class OpCode : uint8_t
        {
            Continuation = 0x0,
            Text = 0x1,
            Binary = 0x2,
            Close = 0x8,
            Ping = 0x9,
            Pong = 0xA,
        };

        bool ReadFrame(bool& fin, uint8_t& opcode, std::string& payload);
        bool Ensure(size_t bytes);
        void Consume(size_t bytes);
        bool SendFrame(OpCode opcode, const std::string& payload);

        SocketHandle sock_;
        std::string buffer_;
        size_t offset_ = 0;
        bool closed_ = false;
        bool sent_close_ = false;
        std::string error_;
    };
} // namespace websocket
