#include "WebSocketCodec.h"

#include "Codec.h"
#include "Logger.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <vector>

namespace websocket
{
    namespace
    {
        constexpr const char* kWebSocketGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
        constexpr size_t kMaxHeaderBytes = 16 * 1024;
        constexpr size_t kMaxFramePayload = 4 * 1024 * 1024;

        std::string ToLower(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        }

        std::string Trim(const std::string& text)
        {
            const auto begin = text.find_first_not_of(" \t\r\n");
            if (begin == std::string::npos) return std::string();
            const auto end = text.find_last_not_of(" \t\r\n");
            return text.substr(begin, end - begin + 1);
        }

        bool WriteAll(SocketHandle sock, const char* data, size_t length)
        {
            // Linux/WSL2 下对端已关闭时 send 会触发 SIGPIPE（默认终止进程），
            // 用 MSG_NOSIGNAL 让写失败返回 EPIPE，由调用方正常关闭连接。
            int flags = 0;
#ifdef MSG_NOSIGNAL
            flags = MSG_NOSIGNAL;
#endif
            size_t sent = 0;
            while (sent < length)
            {
                const int n = static_cast<int>(
                    ::send(sock, data + sent, static_cast<int>(length - sent), flags));
                if (n <= 0)
                {
                    if (net::LastErrorIsTransient()) continue;
                    return false;
                }
                sent += static_cast<size_t>(n);
            }
            return true;
        }

        void AppendBigEndian(std::string& out, uint64_t value, int bytes)
        {
            for (int i = bytes - 1; i >= 0; --i)
            {
                out.push_back(static_cast<char>((value >> (i * 8)) & 0xFF));
            }
        }
    } // namespace

    std::string HttpRequest::Header(const std::string& name) const
    {
        const auto it = headers.find(ToLower(name));
        return it == headers.end() ? std::string() : it->second;
    }

    bool HttpRequest::HasHeader(const std::string& name) const
    {
        return headers.find(ToLower(name)) != headers.end();
    }

    bool HttpRequest::IsWebSocketUpgrade() const
    {
        const std::string upgrade = ToLower(Header("upgrade"));
        const std::string connection = ToLower(Header("connection"));
        return upgrade == "websocket" && connection.find("upgrade") != std::string::npos &&
               HasHeader("sec-websocket-key");
    }

    std::string HttpRequest::QueryParam(const std::string& name) const
    {
        const std::size_t start = raw_target.find('?');
        if (start == std::string::npos) return std::string();

        const std::string query = raw_target.substr(start + 1);
        std::size_t pos = 0;
        while (pos <= query.size())
        {
            const std::size_t end = query.find('&', pos);
            const std::string pair = query.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
            const std::size_t equal = pair.find('=');
            if (equal != std::string::npos && pair.substr(0, equal) == name)
            {
                return pair.substr(equal + 1);
            }
            if (end == std::string::npos) break;
            pos = end + 1;
        }
        return std::string();
    }

    bool ReadHttpRequest(SocketHandle sock, HttpRequest& request, std::string& leftover,
                         std::string& error)
    {
        leftover.clear();
        std::string buffer;
        char chunk[1024];
        size_t header_end = std::string::npos;

        while ((header_end = buffer.find("\r\n\r\n")) == std::string::npos)
        {
            if (buffer.size() > kMaxHeaderBytes)
            {
                error = "请求头过大";
                return false;
            }
            const int n = static_cast<int>(::recv(sock, chunk, sizeof(chunk), 0));
            if (n <= 0)
            {
                if (n < 0 && net::LastErrorIsTransient()) continue;
                error = "连接在请求头发送完成前关闭";
                return false;
            }
            buffer.append(chunk, static_cast<size_t>(n));
        }

        // 握手之后可能已经跟着首帧数据，交给 Connection 继续消费
        leftover = buffer.substr(header_end + 4);

        const std::string head = buffer.substr(0, header_end);
        std::size_t line_start = 0;

        const std::size_t first_line_end = head.find("\r\n");
        const std::string request_line = head.substr(0, first_line_end);
        {
            const std::size_t sp1 = request_line.find(' ');
            const std::size_t sp2 = request_line.rfind(' ');
            if (sp1 == std::string::npos || sp2 == std::string::npos || sp1 == sp2)
            {
                error = "请求行格式非法";
                return false;
            }
            request.method = request_line.substr(0, sp1);
            request.raw_target = request_line.substr(sp1 + 1, sp2 - sp1 - 1);
            request.version = request_line.substr(sp2 + 1);

            const std::size_t query = request.raw_target.find('?');
            request.path = query == std::string::npos
                               ? request.raw_target
                               : request.raw_target.substr(0, query);
        }

        line_start = first_line_end == std::string::npos ? head.size() : first_line_end + 2;
        while (line_start < head.size())
        {
            const std::size_t line_end = head.find("\r\n", line_start);
            const std::string line = head.substr(
                line_start, line_end == std::string::npos ? std::string::npos : line_end - line_start);
            const std::size_t colon = line.find(':');
            if (colon != std::string::npos)
            {
                request.headers[ToLower(Trim(line.substr(0, colon)))] = Trim(line.substr(colon + 1));
            }
            if (line_end == std::string::npos) break;
            line_start = line_end + 2;
        }

        return true;
    }

    std::string ComputeAcceptKey(const std::string& client_key)
    {
        return Codec::Base64Encode(Codec::Sha1(client_key + kWebSocketGuid));
    }

    bool SendHttpResponse(SocketHandle sock, int status_code, const std::string& reason,
                          const std::string& content_type, const std::string& body,
                          const std::string& extra_headers)
    {
        std::string response = "HTTP/1.1 " + std::to_string(status_code) + " " + reason + "\r\n";
        response += "Content-Type: " + content_type + "\r\n";
        response += "Content-Length: " + std::to_string(body.size()) + "\r\n";
        response += extra_headers;
        response += "Connection: close\r\n\r\n";
        response += body;
        return WriteAll(sock, response.data(), response.size());
    }

    bool Upgrade(SocketHandle sock, const HttpRequest& request, std::string& error,
                 const std::string& extra_headers)
    {
        if (request.method != "GET")
        {
            error = "WebSocket 握手必须使用 GET";
            return false;
        }
        if (!request.IsWebSocketUpgrade())
        {
            error = "缺少 Upgrade: websocket 或 Sec-WebSocket-Key";
            return false;
        }
        const std::string version = request.Header("sec-websocket-version");
        if (version != "13")
        {
            error = "仅支持 Sec-WebSocket-Version: 13";
            return false;
        }

        const std::string accept = ComputeAcceptKey(request.Header("sec-websocket-key"));
        std::string response =
            "HTTP/1.1 101 Switching Protocols\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            "Sec-WebSocket-Accept: " + accept + "\r\n";
        response += extra_headers;
        response += "\r\n";
        return WriteAll(sock, response.data(), response.size());
    }

    bool Connection::Ensure(size_t bytes)
    {
        while (buffer_.size() - offset_ < bytes)
        {
            // 先把已消费的前缀清掉，避免长连接内存持续增长
            if (offset_ > 0 && offset_ >= buffer_.size() / 2)
            {
                buffer_.erase(0, offset_);
                offset_ = 0;
            }

            char chunk[4096];
            const int n = static_cast<int>(::recv(sock_, chunk, sizeof(chunk), 0));
            if (n == 0)
            {
                error_ = "对端关闭连接";
                return false;
            }
            if (n < 0)
            {
                if (net::LastErrorIsTransient()) continue;
                error_ = "读取数据帧失败: " + net::LastErrorText();
                return false;
            }
            buffer_.append(chunk, static_cast<size_t>(n));
        }
        return true;
    }

    void Connection::Consume(size_t bytes)
    {
        offset_ += bytes;
        if (offset_ >= buffer_.size())
        {
            buffer_.clear();
            offset_ = 0;
        }
    }

    bool Connection::ReadFrame(bool& fin, uint8_t& opcode, std::string& payload)
    {
        if (!Ensure(2)) return false;

        const auto* data = reinterpret_cast<const unsigned char*>(buffer_.data() + offset_);
        fin = (data[0] & 0x80) != 0;
        opcode = static_cast<uint8_t>(data[0] & 0x0F);
        const bool masked = (data[1] & 0x80) != 0;
        uint64_t length = static_cast<uint64_t>(data[1] & 0x7F);

        size_t header = 2;
        if (length == 126)
        {
            if (!Ensure(4)) return false;
            data = reinterpret_cast<const unsigned char*>(buffer_.data() + offset_);
            length = (static_cast<uint64_t>(data[2]) << 8) | data[3];
            header = 4;
        }
        else if (length == 127)
        {
            if (!Ensure(10)) return false;
            data = reinterpret_cast<const unsigned char*>(buffer_.data() + offset_);
            length = 0;
            for (int i = 0; i < 8; ++i)
            {
                length = (length << 8) | data[2 + i];
            }
            header = 10;
        }

        if (length > kMaxFramePayload)
        {
            error_ = "数据帧超过上限";
            return false;
        }

        unsigned char mask[4] = {0, 0, 0, 0};
        if (masked)
        {
            if (!Ensure(header + 4)) return false;
            data = reinterpret_cast<const unsigned char*>(buffer_.data() + offset_);
            std::memcpy(mask, data + header, 4);
            header += 4;
        }

        if (!Ensure(header + static_cast<size_t>(length))) return false;
        data = reinterpret_cast<const unsigned char*>(buffer_.data() + offset_);

        payload.assign(reinterpret_cast<const char*>(data + header), static_cast<size_t>(length));
        if (masked)
        {
            for (size_t i = 0; i < payload.size(); ++i)
            {
                payload[i] = static_cast<char>(payload[i] ^ mask[i % 4]);
            }
        }

        Consume(header + static_cast<size_t>(length));
        return true;
    }

    bool Connection::ReadMessage(std::string& message)
    {
        message.clear();
        bool collecting = false;

        while (!closed_)
        {
            bool fin = false;
            uint8_t opcode = 0;
            std::string payload;
            if (!ReadFrame(fin, opcode, payload))
            {
                return false;
            }

            switch (static_cast<OpCode>(opcode))
            {
                case OpCode::Ping:
                    if (!SendFrame(OpCode::Pong, payload)) return false;
                    continue;
                case OpCode::Pong:
                    continue;
                case OpCode::Close:
                {
                    if (!sent_close_)
                    {
                        SendFrame(OpCode::Close, payload);
                        sent_close_ = true;
                    }
                    closed_ = true;
                    return false;
                }
                case OpCode::Text:
                case OpCode::Binary:
                    if (collecting)
                    {
                        error_ = "分片顺序非法";
                        return false;
                    }
                    message = payload;
                    collecting = !fin;
                    if (fin)
                    {
                        return true;
                    }
                    continue;
                case OpCode::Continuation:
                    if (!collecting)
                    {
                        error_ = "收到无起始帧的延续帧";
                        return false;
                    }
                    message += payload;
                    collecting = !fin;
                    if (fin)
                    {
                        return true;
                    }
                    continue;
                default:
                    error_ = "不支持的数据帧类型";
                    return false;
            }
        }
        return false;
    }

    bool Connection::SendFrame(OpCode opcode, const std::string& payload)
    {
        std::string frame;
        frame.reserve(payload.size() + 10);
        frame.push_back(static_cast<char>(0x80 | static_cast<uint8_t>(opcode)));

        const uint64_t length = payload.size();
        if (length < 126)
        {
            frame.push_back(static_cast<char>(length));
        }
        else if (length <= 0xFFFF)
        {
            frame.push_back(static_cast<char>(126));
            AppendBigEndian(frame, length, 2);
        }
        else
        {
            frame.push_back(static_cast<char>(127));
            AppendBigEndian(frame, length, 8);
        }

        frame += payload;
        return WriteAll(sock_, frame.data(), frame.size());
    }

    bool Connection::SendText(const std::string& text)
    {
        return SendFrame(OpCode::Text, text);
    }

    bool Connection::SendBinary(const std::string& data)
    {
        return SendFrame(OpCode::Binary, data);
    }

    bool Connection::SendClose(uint16_t code, const std::string& reason)
    {
        if (sent_close_) return true;
        sent_close_ = true;

        std::string payload;
        AppendBigEndian(payload, code, 2);
        payload += reason;
        return SendFrame(OpCode::Close, payload);
    }
} // namespace websocket
