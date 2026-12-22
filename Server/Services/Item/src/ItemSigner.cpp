#include "ItemSigner.h"

#include <openssl/evp.h>

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace
{
std::string HexEncode(const unsigned char* data, size_t length)
{
    static const char* kHex = "0123456789abcdef";
    std::string result;
    result.reserve(length * 2);
    for (size_t i = 0; i < length; ++i)
    {
        result.push_back(kHex[(data[i] >> 4) & 0x0F]);
        result.push_back(kHex[data[i] & 0x0F]);
    }
    return result;
}
}

std::string ItemSigner::Sha256Hex(const std::string& data)
{
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int digest_length = 0;

    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (ctx == nullptr)
    {
        return {};
    }

    std::string result;
    if (EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) == 1 &&
        EVP_DigestUpdate(ctx, data.data(), data.size()) == 1 &&
        EVP_DigestFinal_ex(ctx, digest, &digest_length) == 1)
    {
        result = HexEncode(digest, digest_length);
    }

    EVP_MD_CTX_free(ctx);
    return result;
}

std::string ItemSigner::CanonicalSnapshot(uint64_t steam_id, const std::string& run_id,
                                         const std::vector<RunDropInput>& drops)
{
    std::vector<RunDropInput> sorted = drops;
    std::sort(sorted.begin(), sorted.end(), [](const RunDropInput& a, const RunDropInput& b) {
        return a.drop_uid < b.drop_uid;
    });

    std::ostringstream oss;
    oss << "v2|" << steam_id << "|" << run_id << "|" << sorted.size();
    for (const auto& drop : sorted)
    {
        oss << "|" << drop.drop_uid << ":" << drop.item_id << ":" << drop.count
            << ":" << (drop.bound ? 1 : 0);
    }
    return oss.str();
}

std::string ItemSigner::ComputeSnapshotSha(uint64_t steam_id, const std::string& run_id,
                                           const std::vector<RunDropInput>& drops)
{
    return Sha256Hex(CanonicalSnapshot(steam_id, run_id, drops));
}

std::string ItemSigner::ComputeResultSig(const std::string& run_id,
                                         const std::vector<std::string>& instance_ids)
{
    std::vector<std::string> sorted = instance_ids;
    std::sort(sorted.begin(), sorted.end());

    std::ostringstream oss;
    oss << "result|" << run_id << "|" << sorted.size();
    for (const auto& id : sorted)
    {
        oss << "|" << id;
    }
    return Sha256Hex(oss.str());
}

std::string ItemSigner::ComputeInstanceId(uint64_t steam_id, const std::string& drop_uid)
{
    std::ostringstream oss;
    oss << "inst|" << steam_id << "|" << drop_uid;
    const std::string digest = Sha256Hex(oss.str());
    // 取前 32 位十六进制作为可读的实例 ID
    return digest.substr(0, 32);
}

std::string ItemSigner::ComputeConsumeSig(uint64_t steam_id, int32_t reason,
                                          const std::vector<ConsumeItemInput>& items,
                                          uint32_t inventory_version)
{
    std::vector<ConsumeItemInput> sorted = items;
    std::sort(sorted.begin(), sorted.end(), [](const ConsumeItemInput& a, const ConsumeItemInput& b) {
        return a.instance_id < b.instance_id;
    });

    std::ostringstream oss;
    oss << "consume|" << steam_id << "|" << reason << "|" << inventory_version << "|"
        << sorted.size();
    for (const auto& item : sorted)
    {
        oss << "|" << item.instance_id << ":" << item.item_id << ":" << item.count;
    }
    return Sha256Hex(oss.str());
}
