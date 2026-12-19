#pragma once

#include <cstddef>
#include <string>

// 通用编码/摘要工具。
// 使用方：Gateway（WebSocket 握手、JWT HS256 签名）、ItemService（幂等指纹、实例ID生成）。
// 依赖 OpenSSL（Common 已经显式链接 OpenSSL::Crypto）。
namespace Codec
{
    // 标准 Base64（带 = 填充）
    std::string Base64Encode(const std::string& data);
    // URL 安全 Base64（- _ 替换 + /，去掉填充），JWT 段使用
    std::string Base64UrlEncode(const std::string& data);
    // 解码：同时兼容标准与 URL 安全字符集，填充可缺省
    bool Base64Decode(const std::string& text, std::string& out);

    // 原始摘要字节（非十六进制）
    std::string Sha1(const std::string& data);                    // 20 字节
    std::string HmacSha256(const std::string& key, const std::string& data); // 32 字节
    std::string Sha256Hex(const std::string& data);               // 64 字符十六进制

    std::string HexEncode(const std::string& raw);
    // 密码学随机字节的十六进制表示（std::random_device + 单调计数器混合）
    std::string RandomHex(std::size_t bytes, const std::string& prefix = "");

    // 定长比较，避免签名校验被时序侧信道利用
    bool ConstantTimeEquals(const std::string& a, const std::string& b);
} // namespace Codec
