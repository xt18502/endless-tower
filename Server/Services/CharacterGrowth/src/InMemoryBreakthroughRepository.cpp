#include "InMemoryBreakthroughRepository.h"

#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/ErrorCode.h"

BreakthroughRecord InMemoryBreakthroughRepository::Get(uint64_t steam_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = records_.find(steam_id);
    if (it == records_.end())
    {
        BreakthroughRecord record;
        record.steam_id = steam_id;
        return record;
    }
    return it->second;
}

BreakthroughApplyResult InMemoryBreakthroughRepository::Apply(const BreakthroughApply& request)
{
    std::lock_guard<std::mutex> lock(mutex_);
    BreakthroughApplyResult result;

    auto& record = records_[request.steam_id];
    record.steam_id = request.steam_id;

    if (!request.idempotency_key.empty() && record.idempotency_key == request.idempotency_key)
    {
        result.record = record;
        result.replayed = true;
        return result;
    }
    if (record.count != request.expected_count)
    {
        result.error_code = ErrorCode::INVALID_REQUEST;
        result.record = record;
        return result;
    }

    record.count += 1;
    record.base_level = request.new_level;
    record.last_target_level = request.new_level;
    record.idempotency_key = request.idempotency_key;
    record.updated_at = static_cast<uint64_t>(GetCurrentTimestamp());

    result.record = record;
    return result;
}
