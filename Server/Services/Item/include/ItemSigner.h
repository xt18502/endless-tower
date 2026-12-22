#pragma once

#include "ItemTypes.h"

#include <string>
#include <vector>

// 掉落快照与结算结果的签名工具。
// snapshot_sha：服务端按 (steam_id, run_id, 按 drop_uid 排序后的 drops) 重算，用作快照硬门槛。
// result_sig：服务端对已入库实例集合签名，供 TowerClimb / 反作弊比对。
class ItemSigner
{
public:
    static std::string Sha256Hex(const std::string& data);

    static std::string CanonicalSnapshot(uint64_t steam_id, const std::string& run_id,
                                        const std::vector<RunDropInput>& drops);

    static std::string ComputeSnapshotSha(uint64_t steam_id, const std::string& run_id,
                                          const std::vector<RunDropInput>& drops);

    static std::string ComputeResultSig(const std::string& run_id,
                                        const std::vector<std::string>& instance_ids);

    static std::string ComputeInstanceId(uint64_t steam_id, const std::string& drop_uid);

    // 消耗结果签名：对 (steam_id, reason, 按 instance_id 排序的扣减项, 扣减后背包版本) 签名
    static std::string ComputeConsumeSig(uint64_t steam_id, int32_t reason,
                                         const std::vector<ConsumeItemInput>& items,
                                         uint32_t inventory_version);
};
