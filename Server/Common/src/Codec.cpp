#include "Codec.h"

#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <random>
#include <vector>

namespace Codec
{
    std::string Base64Encode(const std::string& data)
    {
        if (data.empty()) return std::string();

        std::vector<unsigned char> output(((data.size() + 2) / 3) * 4 + 1, '\0');
        const int written = EVP_EncodeBlock(output.data(),
                                            reinterpret_cast<const unsigned char*>(data.data()),
                                            static_cast<int>(data.size()));
        if (written <= 0) return std::string();
        return std::string(reinterpret_cast<char*>(output.data()), static_cast<size_t>(written));
    }

    std::string Base64UrlEncode(const std::string& data)
    {
        std::string text = Base64Encode(data);
        for (char& c : text)
        {
            if (c == '+') c = '-';
            else if (c == '/') c = '_';
        }
        while (!text.empty() && text.back() == '=')
        {
            text.pop_back();
        }
        return text;
    }

    bool Base64Decode(const std::string& text, std::string& out)
    {
        out.clear();

        // 保留 '=' 参与长度计算，只做字符集归一化；否则无法还原原始字节数
        std::string compact;
        compact.reserve(text.size() + 4);
        for (char c : text)
        {
            if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
            if (c == '-') c = '+';
            else if (c == '_') c = '/';
            compact.push_back(c);
        }
        if (compact.empty()) return true;

        size_t padding = 0;
        for (char c : compact)
        {
            if (c == '=') ++padding;
        }
        const size_t data_chars = compact.size() - padding;
        if (data_chars % 4 == 1) return false;

        while (compact.size() % 4 != 0)
        {
            compact.push_back('=');
            ++padding;
        }

        std::vector<unsigned char> output(compact.size() / 4 * 3 + 1, '\0');
        const int written = EVP_DecodeBlock(output.data(),
                                            reinterpret_cast<const unsigned char*>(compact.data()),
                                            static_cast<int>(compact.size()));
        if (written < 0) return false;

        // EVP_DecodeBlock 会把填充也算进长度，按 '=' 数量回退
        size_t length = static_cast<size_t>(written);
        if (padding > length) padding = length;

        out.assign(reinterpret_cast<char*>(output.data()), length - padding);
        return true;
    }

    std::string Sha1(const std::string& data)
    {
        unsigned char digest[SHA_DIGEST_LENGTH] = {0};
        unsigned int length = 0;
        if (EVP_Digest(data.data(), data.size(), digest, &length, EVP_sha1(), nullptr) != 1)
        {
            return std::string();
        }
        return std::string(reinterpret_cast<char*>(digest), length);
    }

    std::string HmacSha256(const std::string& key, const std::string& data)
    {
        unsigned char digest[EVP_MAX_MD_SIZE] = {0};
        unsigned int length = 0;
        const unsigned char* result =
            HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()),
                 reinterpret_cast<const unsigned char*>(data.data()), data.size(), digest, &length);
        if (!result)
        {
            return std::string();
        }
        return std::string(reinterpret_cast<char*>(digest), length);
    }

    std::string Sha256Hex(const std::string& data)
    {
        unsigned char digest[EVP_MAX_MD_SIZE] = {0};
        unsigned int length = 0;
        if (EVP_Digest(data.data(), data.size(), digest, &length, EVP_sha256(), nullptr) != 1)
        {
            return std::string();
        }
        return HexEncode(std::string(reinterpret_cast<char*>(digest), length));
    }

    std::string HexEncode(const std::string& raw)
    {
        static const char kHex[] = "0123456789abcdef";
        std::string text;
        text.reserve(raw.size() * 2);
        for (unsigned char c : raw)
        {
            text.push_back(kHex[c >> 4]);
            text.push_back(kHex[c & 0x0F]);
        }
        return text;
    }

    std::string RandomHex(std::size_t bytes, const std::string& prefix)
    {
        static std::atomic<uint64_t> counter{0};
        static std::mutex mutex;
        static std::mt19937_64 engine = [] {
            std::random_device device;
            std::seed_seq seed{device(), device(), device(), device(),
                               static_cast<unsigned>(std::chrono::steady_clock::now().time_since_epoch().count())};
            return std::mt19937_64(seed);
        }();

        std::string raw;
        raw.reserve(bytes);
        {
            std::lock_guard<std::mutex> lock(mutex);
            while (raw.size() < bytes)
            {
                uint64_t value = engine() ^ (counter.fetch_add(1) * 0x9E3779B97F4A7C15ULL);
                const std::size_t chunk = bytes - raw.size() < 8 ? bytes - raw.size() : 8;
                for (std::size_t i = 0; i < chunk; ++i)
                {
                    raw.push_back(static_cast<char>((value >> (i * 8)) & 0xFF));
                }
            }
        }
        return prefix + HexEncode(raw);
    }

    bool ConstantTimeEquals(const std::string& a, const std::string& b)
    {
        if (a.size() != b.size()) return false;
        unsigned char diff = 0;
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            diff |= static_cast<unsigned char>(a[i] ^ b[i]);
        }
        return diff == 0;
    }
} // namespace Codec
