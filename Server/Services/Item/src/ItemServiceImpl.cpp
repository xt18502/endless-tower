#include "ItemServiceImpl.h"

#include "Codec.h"
#include "CommonDef.h"
#include "ConfigManager.h"
#include "DatabasePool.h"
#include "Logger.h"
#include "RedisPool.h"
#include "TimeUtil.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <utility>
#include <vector>

namespace
{
    // player_currency 的列顺序固定，索引即业务币种下标
    constexpr const char* kCurrencyColumns[] = {"gold", "diamond", "heart_core", "season_coin"};
    constexpr size_t kCurrencyCount = sizeof(kCurrencyColumns) / sizeof(kCurrencyColumns[0]);

    constexpr uint32_t kInstanceStatusInBag = 0;
    constexpr uint32_t kInstanceStatusEscrow = 1;
    constexpr uint32_t kInstanceStatusConsumed = 2;

    uint64_t ReadU64(MYSQL_ROW row, int index)
    {
        if (!row || !row[index]) return 0;
        return std::strtoull(row[index], nullptr, 10);
    }

    std::string ReadText(MYSQL_ROW row, int index)
    {
        if (!row || !row[index]) return std::string();
        return std::string(row[index]);
    }

    uint64_t Now()
    {
        return TimeUtil::NowSeconds();
    }

    // 事务守卫：未显式 Commit 时析构回滚，避免异常路径留下悬挂事务
    class SqlTransaction
    {
    public:
        explicit SqlTransaction(DBConnection* conn) : conn_(conn) {}

        ~SqlTransaction()
        {
            if (active_)
            {
                conn_->Execute("ROLLBACK");
            }
        }

        bool Begin() { return active_ = conn_->Execute("START TRANSACTION"); }

        bool Commit()
        {
            if (!active_) return false;
            active_ = false;
            return conn_->Execute("COMMIT");
        }

        void Rollback()
        {
            if (!active_) return;
            active_ = false;
            conn_->Execute("ROLLBACK");
        }

    private:
        DBConnection* conn_;
        bool active_ = false;
    };

    int CurrencyIndex(const std::string& type)
    {
        for (size_t i = 0; i < kCurrencyCount; ++i)
        {
            if (type == kCurrencyColumns[i]) return static_cast<int>(i);
        }
        return -1;
    }

    struct CurrencyRow
    {
        uint64_t values[kCurrencyCount] = {0, 0, 0, 0};
        uint64_t version = 0;
        bool exists = false;

        uint64_t Get(int index) const
        {
            return (index >= 0 && static_cast<size_t>(index) < kCurrencyCount) ? values[index] : 0;
        }
    };

    // 取货币行并加行锁；行不存在时先插入零值行（避免后续 UPDATE 影响 0 行）
    bool LockCurrencyRow(DBConnection& conn, uint64_t steam_id, CurrencyRow& out)
    {
        const std::string insert = "INSERT IGNORE INTO player_currency (steam_id) VALUES (" +
                                   std::to_string(steam_id) + ")";
        if (!conn.Execute(insert)) return false;

        const std::string select =
            "SELECT gold, diamond, heart_core, season_coin, version FROM player_currency WHERE steam_id=" +
            std::to_string(steam_id) + " FOR UPDATE";
        if (!conn.Query(select)) return false;

        bool found = false;
        if (conn.NextRow())
        {
            MYSQL_ROW row = conn.GetRow();
            for (size_t i = 0; i < kCurrencyCount; ++i)
            {
                out.values[i] = ReadU64(row, static_cast<int>(i));
            }
            out.version = ReadU64(row, static_cast<int>(kCurrencyCount));
            out.exists = true;
            found = true;
        }
        conn.FreeResult();
        return found;
    }

    bool LoadCurrencyRow(DBConnection& conn, uint64_t steam_id, CurrencyRow& out)
    {
        const std::string select =
            "SELECT gold, diamond, heart_core, season_coin, version FROM player_currency WHERE steam_id=" +
            std::to_string(steam_id);
        if (!conn.Query(select)) return false;

        bool found = false;
        if (conn.NextRow())
        {
            MYSQL_ROW row = conn.GetRow();
            for (size_t i = 0; i < kCurrencyCount; ++i)
            {
                out.values[i] = ReadU64(row, static_cast<int>(i));
            }
            out.version = ReadU64(row, static_cast<int>(kCurrencyCount));
            out.exists = true;
            found = true;
        }
        conn.FreeResult();
        return found;
    }

    void FillBalances(const CurrencyRow& currency, const std::string& currency_type,
                      ::ItemService::CurrencyBalance* balance)
    {
        balance->set_currency_type(currency_type);
        balance->set_amount(currency.Get(CurrencyIndex(currency_type)));
        // 表结构里没有冻结余额列，托管中的货币统一按 0 返回
        balance->set_frozen_amount(0);
    }

    struct ItemRow
    {
        std::string instance_id;
        uint32_t item_id = 0;
        uint32_t stack_count = 0;
        uint32_t bind_type = 0;
        uint32_t status = 0;
        std::string source_type;
        std::string source_ref;
        uint64_t acquire_time = 0;
        uint64_t expire_time = 0;
    };

    void FillInstance(const ItemRow& row, ::ItemService::ItemInstance* instance)
    {
        instance->set_instance_id(row.instance_id);
        instance->set_item_id(row.item_id);
        instance->set_stack_count(row.stack_count);
        instance->set_bind_type(row.bind_type);
        instance->set_status(row.status);
        instance->set_source_type(row.source_type);
        instance->set_source_ref(row.source_ref);
        instance->set_acquire_time(row.acquire_time);
        instance->set_expire_time(row.expire_time);
    }

    // 在指定背包里取最小空闲槽位；找不到返回 false（背包已满）
    bool FindFreeSlot(DBConnection& conn, uint64_t steam_id, uint32_t bag_type, uint32_t capacity,
                      int& slot_index)
    {
        const std::string select = "SELECT slot_index FROM player_inventory WHERE steam_id=" +
                                   std::to_string(steam_id) +
                                   " AND bag_type=" + std::to_string(bag_type) + " ORDER BY slot_index";
        if (!conn.Query(select)) return false;

        std::vector<uint32_t> used;
        while (conn.NextRow())
        {
            used.push_back(static_cast<uint32_t>(ReadU64(conn.GetRow(), 0)));
        }
        conn.FreeResult();

        uint32_t candidate = 0;
        for (uint32_t index : used)
        {
            if (index > candidate) break;
            if (index == candidate) ++candidate;
        }
        if (candidate >= capacity)
        {
            return false;
        }
        slot_index = static_cast<int>(candidate);
        return true;
    }

    bool InsertItemInstance(DBConnection& conn, uint64_t steam_id, const ItemRow& row)
    {
        std::ostringstream sql;
        sql << "INSERT INTO item_instance (instance_id, steam_id, item_id, stack_count, bind_type, status,"
               " source_type, source_ref, acquire_time, expire_time, update_time) VALUES ('"
            << conn.EscapeString(row.instance_id) << "'," << steam_id << "," << row.item_id << ","
            << row.stack_count << "," << row.bind_type << "," << row.status << ",'"
            << conn.EscapeString(row.source_type) << "','" << conn.EscapeString(row.source_ref) << "',"
            << row.acquire_time << "," << row.expire_time << "," << Now() << ")";
        return conn.Execute(sql.str());
    }

    bool InsertInventorySlot(DBConnection& conn, uint64_t steam_id, uint32_t bag_type, int slot_index,
                             const std::string& instance_id)
    {
        std::ostringstream sql;
        sql << "INSERT INTO player_inventory (steam_id, bag_type, slot_index, instance_id, update_time) VALUES ("
            << steam_id << "," << bag_type << "," << slot_index << ",'" << conn.EscapeString(instance_id)
            << "'," << Now() << ")";
        return conn.Execute(sql.str());
    }

    // 幂等指纹：只覆盖业务语义字段，与请求里的顺序/无关字段解耦
    std::string GrantSignature(const ::ItemService::GrantItemsRequest& request)
    {
        std::ostringstream oss;
        oss << request.steam_id() << '|' << request.source_type() << '|' << request.source_ref() << '|';
        for (const auto& item : request.items())
        {
            oss << item.item_id() << ':' << item.count() << ':' << item.bind_type() << ':'
                << item.expire_time() << ',';
        }
        oss << '|';
        for (const auto& currency : request.currencies())
        {
            oss << currency.currency_type() << ':' << currency.amount() << ',';
        }
        return Codec::Sha256Hex(oss.str());
    }

    std::string ConsumeSignature(const ::ItemService::ConsumeItemsRequest& request)
    {
        std::ostringstream oss;
        oss << request.steam_id() << '|' << request.source_type() << '|' << request.source_ref() << '|'
            << request.consume_bound_first() << '|';
        for (const auto& item : request.items())
        {
            oss << item.item_id() << ':' << item.count() << ',';
        }
        return Codec::Sha256Hex(oss.str());
    }

    // 业务单号 -> 稳定的 operation_id，即使幂等记录丢失也能给客户端同一单号
    std::string OperationId(uint64_t steam_id, const std::string& key, const char* prefix)
    {
        return std::string(prefix) + Codec::Sha256Hex(std::to_string(steam_id) + "|" + key).substr(0, 16);
    }
} // namespace

void ItemServiceImpl::EnsureInitialized()
{
    std::lock_guard<std::mutex> lock(init_mutex_);
    if (initialized_) return;

    auto& config = ConfigManager::Instance();
    if (!config.IsLoaded())
    {
        LOG_WARN("ItemService 未加载配置，无法初始化数据层");
        return;
    }

    Json mysql = config.GetJson("database", "mysql");
    if (!mysql.is_object())
    {
        LOG_ERROR("配置缺少 database.mysql 段");
        return;
    }

    std::string host = mysql.value("host", std::string("127.0.0.1"));
    uint16_t port = static_cast<uint16_t>(mysql.value("port", 3306));
    std::string user = mysql.value("username", std::string("root"));
    std::string password = mysql.value("password", std::string());
    std::string database = mysql.value("database", std::string("endless_tower"));

    // 凭据优先取环境变量，配置文件里的明文占位只用于本地开发
    if (const char* env = std::getenv("ENDLESS_TOWER_MYSQL_HOST"); env && *env) host = env;
    if (const char* env = std::getenv("ENDLESS_TOWER_MYSQL_USER"); env && *env) user = env;
    if (const char* env = std::getenv("ENDLESS_TOWER_MYSQL_PASSWORD"); env && *env) password = env;
    if (const char* env = std::getenv("ENDLESS_TOWER_MYSQL_DATABASE"); env && *env) database = env;

    const uint32_t pool_size = config.GetUint32("item", "db_pool_size", 8);
    db_ready_ = DatabasePool::Instance().Initialize(host, port, user, password, database, pool_size);
    if (!db_ready_)
    {
        LOG_ERROR("ItemService 数据库不可用，写接口将返回 DATABASE_ERROR（下次请求重试）");
        return;
    }

    if (!redis_attempted_)
    {
        redis_attempted_ = true;
        Json redis = config.GetJson("database", "redis");
        std::string redis_host = redis.is_object() ? redis.value("host", std::string("127.0.0.1"))
                                                   : std::string("127.0.0.1");
        uint16_t redis_port = redis.is_object() ? static_cast<uint16_t>(redis.value("port", 6379)) : 6379;
        std::string redis_password = redis.is_object() ? redis.value("password", std::string()) : std::string();
        int redis_db = redis.is_object() ? redis.value("db", 0) : 0;
        if (const char* env = std::getenv("ENDLESS_TOWER_REDIS_HOST"); env && *env) redis_host = env;
        if (const char* env = std::getenv("ENDLESS_TOWER_REDIS_PASSWORD"); env && *env) redis_password = env;

        redis_ready_ = RedisPool::Instance().Initialize(redis_host, redis_port, redis_password, redis_db, 4);
    }

    default_bag_type_ = config.GetUint32("item", "default_bag_type", 1);
    bag_capacity_.clear();
    Json capacities = config.GetJson("item", "bag_capacity");
    for (uint32_t bag_type = 1; bag_type <= 3; ++bag_type)
    {
        uint32_t capacity = 200;
        if (capacities.is_object() && capacities.contains(std::to_string(bag_type)))
        {
            capacity = capacities[std::to_string(bag_type)].get<uint32_t>();
        }
        bag_capacity_[bag_type] = capacity;
    }

    idempotency_.Initialize(config.GetInt32("item", "idempotency_ttl_seconds", 7 * 24 * 3600));
    initialized_ = true;

    LOG_INFO("ItemService 数据层就绪：MySQL {}:{}/{} 连接池 {}，Redis {}，默认背包 {}",
             host, port, database, pool_size, redis_ready_ ? "已连接" : "未连接（幂等降级进程内）",
             default_bag_type_);
}

grpc::Status ItemServiceImpl::RequireSteamId(grpc::ServerContext* context, uint64_t steam_id) const
{
    if (steam_id == 0)
    {
        return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT, "steam_id 不能为 0");
    }

    const auto& metadata = context->client_metadata();
    const auto it = metadata.find("x-steam-id");
    if (it != metadata.end())
    {
        const std::string from_gateway(it->second.data(), it->second.size());
        const uint64_t gateway_steam_id = std::strtoull(from_gateway.c_str(), nullptr, 10);
        if (gateway_steam_id != 0 && gateway_steam_id != steam_id)
        {
            LOG_WARN("越权请求：metadata steam_id={} 与请求体 steam_id={} 不一致", gateway_steam_id, steam_id);
            return grpc::Status(grpc::StatusCode::PERMISSION_DENIED,
                                "请求 steam_id 与登录身份不一致");
        }
    }
    return grpc::Status::OK;
}

uint32_t ItemServiceImpl::BagCapacity(uint32_t bag_type) const
{
    const auto it = bag_capacity_.find(bag_type);
    return it == bag_capacity_.end() ? 200 : it->second;
}

grpc::Status ItemServiceImpl::GetInventory(grpc::ServerContext* context,
                                           const ::ItemService::GetInventoryRequest* request,
                                           ::ItemService::GetInventoryResponse* response)
{
    EnsureInitialized();
    grpc::Status auth = RequireSteamId(context, request->steam_id());
    if (!auth.ok()) return auth;

    if (!db_ready_)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    CurrencyRow currency;
    if (!LoadCurrencyRow(*conn, request->steam_id(), currency))
    {
        // 未创建过货币行的玩家返回全零快照，而不是报“背包不存在”，客户端首次进游戏也能正常工作
        currency = CurrencyRow();
    }
    response->set_version(currency.version);

    for (size_t i = 0; i < kCurrencyCount; ++i)
    {
        FillBalances(currency, kCurrencyColumns[i], response->add_currencies());
    }

    {
        const std::string select =
            "SELECT instance_id, item_id, stack_count, bind_type, status, source_type, source_ref,"
            " acquire_time, expire_time FROM item_instance WHERE steam_id=" +
            std::to_string(request->steam_id()) + " AND status IN (0,1)";
        if (!conn->Query(select))
        {
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }
        while (conn->NextRow())
        {
            MYSQL_ROW row = conn->GetRow();
            ItemRow item;
            item.instance_id = ReadText(row, 0);
            item.item_id = static_cast<uint32_t>(ReadU64(row, 1));
            item.stack_count = static_cast<uint32_t>(ReadU64(row, 2));
            item.bind_type = static_cast<uint32_t>(ReadU64(row, 3));
            item.status = static_cast<uint32_t>(ReadU64(row, 4));
            item.source_type = ReadText(row, 5);
            item.source_ref = ReadText(row, 6);
            item.acquire_time = ReadU64(row, 7);
            item.expire_time = ReadU64(row, 8);
            FillInstance(item, response->add_items());
        }
        conn->FreeResult();
    }

    {
        std::string select =
            "SELECT bag_type, slot_index, IFNULL(instance_id, ''), update_time FROM player_inventory"
            " WHERE steam_id=" + std::to_string(request->steam_id());
        if (request->bag_type() != 0)
        {
            select += " AND bag_type=" + std::to_string(request->bag_type());
        }
        select += " ORDER BY bag_type, slot_index";

        if (!conn->Query(select))
        {
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }
        while (conn->NextRow())
        {
            MYSQL_ROW row = conn->GetRow();
            ::ItemService::BagSlot* slot = response->add_slots();
            slot->set_bag_type(static_cast<uint32_t>(ReadU64(row, 0)));
            slot->set_slot_index(static_cast<uint32_t>(ReadU64(row, 1)));
            slot->set_instance_id(ReadText(row, 2));
            slot->set_update_time(ReadU64(row, 3));
        }
        conn->FreeResult();
    }

    response->set_error_code(ErrorCode::SUCCESS);
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::GrantItems(grpc::ServerContext* context,
                                         const ::ItemService::GrantItemsRequest* request,
                                         ::ItemService::GrantItemsResponse* response)
{
    EnsureInitialized();
    grpc::Status auth = RequireSteamId(context, request->steam_id());
    if (!auth.ok()) return auth;

    if (request->idempotency_key().empty())
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }
    if (!db_ready_)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string params = GrantSignature(*request);
    auto guard = idempotency_.LockKey(request->steam_id(), request->idempotency_key());

    std::string cached;
    const auto lookup =
        idempotency_.Find(request->steam_id(), request->idempotency_key(), params, cached);
    if (lookup == ItemIdempotency::Lookup::Conflict)
    {
        response->set_error_code(ErrorCode::IDEMPOTENCY_KEY_CONFLICT);
        return grpc::Status::OK;
    }
    if (lookup == ItemIdempotency::Lookup::Hit)
    {
        if (!response->ParseFromString(cached))
        {
            response->set_error_code(ErrorCode::FAILED);
        }
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    SqlTransaction transaction(conn.get());
    if (!transaction.Begin())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    CurrencyRow currency;
    if (!LockCurrencyRow(*conn, request->steam_id(), currency))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const uint64_t now = Now();
    const uint32_t bag_type = default_bag_type_;
    const uint32_t capacity = BagCapacity(bag_type);

    std::vector<std::string> instance_ids;
    instance_ids.reserve(request->items_size());

    for (const auto& grant : request->items())
    {
        if (grant.item_id() == 0 || grant.count() == 0)
        {
            transaction.Rollback();
            response->set_error_code(ErrorCode::INVALID_PARAMETER);
            return grpc::Status::OK;
        }

        int slot_index = -1;
        if (!FindFreeSlot(*conn, request->steam_id(), bag_type, capacity, slot_index))
        {
            transaction.Rollback();
            response->set_error_code(ErrorCode::ITEM_BAG_FULL);
            return grpc::Status::OK;
        }

        ItemRow item;
        item.instance_id = Codec::RandomHex(16, "it");
        item.item_id = grant.item_id();
        item.stack_count = grant.count();
        item.bind_type = grant.bind_type();
        item.status = kInstanceStatusInBag;
        item.source_type = request->source_type();
        item.source_ref = request->source_ref();
        item.acquire_time = now;
        item.expire_time = grant.expire_time();

        if (!InsertItemInstance(*conn, request->steam_id(), item) ||
            !InsertInventorySlot(*conn, request->steam_id(), bag_type, slot_index, item.instance_id))
        {
            transaction.Rollback();
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }
        instance_ids.push_back(item.instance_id);
    }

    uint64_t deltas[kCurrencyCount] = {0, 0, 0, 0};
    bool has_currency_delta = false;
    for (const auto& grant : request->currencies())
    {
        const int index = CurrencyIndex(grant.currency_type());
        if (index < 0)
        {
            transaction.Rollback();
            response->set_error_code(ErrorCode::INVALID_PARAMETER);
            return grpc::Status::OK;
        }
        if (grant.amount() == 0) continue;
        deltas[index] += grant.amount();
        has_currency_delta = true;
    }

    if (has_currency_delta)
    {
        std::ostringstream sql;
        sql << "UPDATE player_currency SET ";
        for (size_t i = 0; i < kCurrencyCount; ++i)
        {
            sql << kCurrencyColumns[i] << "=" << kCurrencyColumns[i] << "+" << deltas[i] << ",";
        }
        sql << "version=version+1, last_update_time=" << now
            << " WHERE steam_id=" << request->steam_id();
        if (!conn->Execute(sql.str()))
        {
            transaction.Rollback();
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }
    }

    CurrencyRow updated;
    if (!LoadCurrencyRow(*conn, request->steam_id(), updated))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    if (!transaction.Commit())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_operation_id(OperationId(request->steam_id(), request->idempotency_key(), "grant_"));
    for (const auto& instance_id : instance_ids)
    {
        response->add_instance_ids(instance_id);
    }
    for (size_t i = 0; i < kCurrencyCount; ++i)
    {
        FillBalances(updated, kCurrencyColumns[i], response->add_balances());
    }

    idempotency_.Save(request->steam_id(), request->idempotency_key(), params,
                      response->SerializeAsString());

    LOG_INFO("发奖成功 steam_id={} key={} items={} op={}", request->steam_id(),
             request->idempotency_key(), instance_ids.size(), response->operation_id());
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::ConsumeItems(grpc::ServerContext* context,
                                           const ::ItemService::ConsumeItemsRequest* request,
                                           ::ItemService::ConsumeItemsResponse* response)
{
    EnsureInitialized();
    grpc::Status auth = RequireSteamId(context, request->steam_id());
    if (!auth.ok()) return auth;

    if (request->idempotency_key().empty())
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }
    if (!db_ready_)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string params = ConsumeSignature(*request);
    auto guard = idempotency_.LockKey(request->steam_id(), request->idempotency_key());

    std::string cached;
    const auto lookup =
        idempotency_.Find(request->steam_id(), request->idempotency_key(), params, cached);
    if (lookup == ItemIdempotency::Lookup::Conflict)
    {
        response->set_error_code(ErrorCode::IDEMPOTENCY_KEY_CONFLICT);
        return grpc::Status::OK;
    }
    if (lookup == ItemIdempotency::Lookup::Hit)
    {
        if (!response->ParseFromString(cached))
        {
            response->set_error_code(ErrorCode::FAILED);
        }
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    SqlTransaction transaction(conn.get());
    if (!transaction.Begin())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    // 契约默认先扣绑定道具（consume_bound_first=false 视为“未显式指定”，仍按绑定优先）
    constexpr const char* kBindOrder = "bind_type DESC, acquire_time ASC, instance_id ASC";

    struct ConsumedEntry
    {
        ItemRow row;
        uint32_t taken = 0;
    };
    std::vector<ConsumedEntry> consumed;

    for (const auto& cost : request->items())
    {
        if (cost.item_id() == 0 || cost.count() == 0)
        {
            transaction.Rollback();
            response->set_error_code(ErrorCode::INVALID_PARAMETER);
            return grpc::Status::OK;
        }

        const std::string select =
            "SELECT instance_id, item_id, stack_count, bind_type, status, source_type, source_ref,"
            " acquire_time, expire_time FROM item_instance WHERE steam_id=" +
            std::to_string(request->steam_id()) + " AND item_id=" + std::to_string(cost.item_id()) +
            " AND status=0 ORDER BY " + kBindOrder + " FOR UPDATE";

        if (!conn->Query(select))
        {
            transaction.Rollback();
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }

        std::vector<ItemRow> rows;
        uint64_t available = 0;
        while (conn->NextRow())
        {
            MYSQL_ROW row = conn->GetRow();
            ItemRow item;
            item.instance_id = ReadText(row, 0);
            item.item_id = static_cast<uint32_t>(ReadU64(row, 1));
            item.stack_count = static_cast<uint32_t>(ReadU64(row, 2));
            item.bind_type = static_cast<uint32_t>(ReadU64(row, 3));
            item.status = static_cast<uint32_t>(ReadU64(row, 4));
            item.source_type = ReadText(row, 5);
            item.source_ref = ReadText(row, 6);
            item.acquire_time = ReadU64(row, 7);
            item.expire_time = ReadU64(row, 8);
            available += item.stack_count;
            rows.push_back(std::move(item));
        }
        conn->FreeResult();

        if (available < cost.count())
        {
            transaction.Rollback();
            response->set_error_code(ErrorCode::ITEM_INSUFFICIENT);
            return grpc::Status::OK;
        }

        uint32_t remaining = cost.count();
        const uint64_t now = Now();
        for (const auto& item : rows)
        {
            if (remaining == 0) break;

            const uint32_t take = std::min(remaining, item.stack_count);
            remaining -= take;

            if (take == item.stack_count)
            {
                if (!conn->Execute("UPDATE item_instance SET status=" +
                                   std::to_string(kInstanceStatusConsumed) +
                                   ", update_time=" + std::to_string(now) +
                                   " WHERE instance_id='" + conn->EscapeString(item.instance_id) + "'") ||
                    !conn->Execute("DELETE FROM player_inventory WHERE instance_id='" +
                                   conn->EscapeString(item.instance_id) + "'"))
                {
                    transaction.Rollback();
                    response->set_error_code(ErrorCode::DATABASE_ERROR);
                    return grpc::Status::OK;
                }
            }
            else
            {
                if (!conn->Execute("UPDATE item_instance SET stack_count=stack_count-" +
                                   std::to_string(take) + ", update_time=" + std::to_string(now) +
                                   " WHERE instance_id='" + conn->EscapeString(item.instance_id) + "'"))
                {
                    transaction.Rollback();
                    response->set_error_code(ErrorCode::DATABASE_ERROR);
                    return grpc::Status::OK;
                }
            }

            ConsumedEntry entry;
            entry.row = item;
            entry.taken = take;
            consumed.push_back(std::move(entry));
        }
    }

    if (!transaction.Commit())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_operation_id(OperationId(request->steam_id(), request->idempotency_key(), "consume_"));
    for (const auto& entry : consumed)
    {
        ItemRow snapshot = entry.row;
        snapshot.stack_count = entry.taken;
        snapshot.status = entry.taken == entry.row.stack_count ? kInstanceStatusConsumed : kInstanceStatusInBag;
        FillInstance(snapshot, response->add_consumed());
    }

    idempotency_.Save(request->steam_id(), request->idempotency_key(), params,
                      response->SerializeAsString());

    LOG_INFO("扣道具成功 steam_id={} key={} 实例数={} op={}", request->steam_id(),
             request->idempotency_key(), consumed.size(), response->operation_id());
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::GetCurrency(grpc::ServerContext* context,
                                          const ::ItemService::GetCurrencyRequest* request,
                                          ::ItemService::GetCurrencyResponse* response)
{
    EnsureInitialized();
    grpc::Status auth = RequireSteamId(context, request->steam_id());
    if (!auth.ok()) return auth;

    if (!db_ready_)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    CurrencyRow currency;
    LoadCurrencyRow(*conn, request->steam_id(), currency);
    response->set_version(currency.version);

    if (request->currency_types_size() == 0)
    {
        for (size_t i = 0; i < kCurrencyCount; ++i)
        {
            FillBalances(currency, kCurrencyColumns[i], response->add_balances());
        }
    }
    else
    {
        for (const auto& type : request->currency_types())
        {
            if (CurrencyIndex(type) < 0)
            {
                response->set_error_code(ErrorCode::INVALID_PARAMETER);
                return grpc::Status::OK;
            }
            FillBalances(currency, type, response->add_balances());
        }
    }

    response->set_error_code(ErrorCode::SUCCESS);
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::AddCurrency(grpc::ServerContext* context,
                                          const ::ItemService::AddCurrencyRequest* request,
                                          ::ItemService::AddCurrencyResponse* response)
{
    EnsureInitialized();
    grpc::Status auth = RequireSteamId(context, request->steam_id());
    if (!auth.ok()) return auth;

    if (request->idempotency_key().empty() || CurrencyIndex(request->currency_type()) < 0 ||
        request->amount() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }
    if (!db_ready_)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string params = Codec::Sha256Hex(
        std::to_string(request->steam_id()) + "|" + request->currency_type() + "|" +
        std::to_string(request->amount()) + "|" + request->source_type() + "|" + request->source_ref());

    auto guard = idempotency_.LockKey(request->steam_id(), request->idempotency_key());
    std::string cached;
    const auto lookup =
        idempotency_.Find(request->steam_id(), request->idempotency_key(), params, cached);
    if (lookup == ItemIdempotency::Lookup::Conflict)
    {
        response->set_error_code(ErrorCode::IDEMPOTENCY_KEY_CONFLICT);
        return grpc::Status::OK;
    }
    if (lookup == ItemIdempotency::Lookup::Hit)
    {
        if (!response->ParseFromString(cached))
        {
            response->set_error_code(ErrorCode::FAILED);
        }
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    SqlTransaction transaction(conn.get());
    if (!transaction.Begin())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string column = request->currency_type();
    std::ostringstream sql;
    sql << "INSERT INTO player_currency (steam_id, " << column << ", version, last_update_time) VALUES ("
        << request->steam_id() << "," << request->amount() << ",1," << Now() << ") ON DUPLICATE KEY UPDATE "
        << column << "=" << column << "+" << request->amount() << ", version=version+1, last_update_time="
        << Now();
    if (!conn->Execute(sql.str()))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    CurrencyRow updated;
    if (!LoadCurrencyRow(*conn, request->steam_id(), updated))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    if (!transaction.Commit())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_balance_after(updated.Get(CurrencyIndex(column)));
    response->set_operation_id(OperationId(request->steam_id(), request->idempotency_key(), "addcur_"));

    idempotency_.Save(request->steam_id(), request->idempotency_key(), params,
                      response->SerializeAsString());
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::ConsumeCurrency(grpc::ServerContext* context,
                                              const ::ItemService::ConsumeCurrencyRequest* request,
                                              ::ItemService::ConsumeCurrencyResponse* response)
{
    EnsureInitialized();
    grpc::Status auth = RequireSteamId(context, request->steam_id());
    if (!auth.ok()) return auth;

    if (request->idempotency_key().empty() || CurrencyIndex(request->currency_type()) < 0 ||
        request->amount() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }
    if (!db_ready_)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string params = Codec::Sha256Hex(
        std::to_string(request->steam_id()) + "|" + request->currency_type() + "|" +
        std::to_string(request->amount()) + "|" + request->source_type() + "|" + request->source_ref() +
        "|" + (request->allow_frozen() ? "1" : "0"));

    auto guard = idempotency_.LockKey(request->steam_id(), request->idempotency_key());
    std::string cached;
    const auto lookup =
        idempotency_.Find(request->steam_id(), request->idempotency_key(), params, cached);
    if (lookup == ItemIdempotency::Lookup::Conflict)
    {
        response->set_error_code(ErrorCode::IDEMPOTENCY_KEY_CONFLICT);
        return grpc::Status::OK;
    }
    if (lookup == ItemIdempotency::Lookup::Hit)
    {
        if (!response->ParseFromString(cached))
        {
            response->set_error_code(ErrorCode::FAILED);
        }
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    SqlTransaction transaction(conn.get());
    if (!transaction.Begin())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    CurrencyRow currency;
    if (!LockCurrencyRow(*conn, request->steam_id(), currency))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string column = request->currency_type();
    const int index = CurrencyIndex(column);
    if (currency.Get(index) < request->amount())
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::CURRENCY_INSUFFICIENT);
        return grpc::Status::OK;
    }

    std::ostringstream sql;
    sql << "UPDATE player_currency SET " << column << "=" << column << "-" << request->amount()
        << ", version=version+1, last_update_time=" << Now()
        << " WHERE steam_id=" << request->steam_id();
    if (!conn->Execute(sql.str()))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    CurrencyRow updated;
    if (!LoadCurrencyRow(*conn, request->steam_id(), updated))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    if (!transaction.Commit())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_balance_after(updated.Get(index));
    response->set_operation_id(OperationId(request->steam_id(), request->idempotency_key(), "paycur_"));

    idempotency_.Save(request->steam_id(), request->idempotency_key(), params,
                      response->SerializeAsString());
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::LockInstance(grpc::ServerContext* context,
                                           const ::ItemService::LockInstanceRequest* request,
                                           ::ItemService::LockInstanceResponse* response)
{
    EnsureInitialized();
    grpc::Status auth = RequireSteamId(context, request->steam_id());
    if (!auth.ok()) return auth;

    if (request->instance_id().empty() || request->biz_id().empty())
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }
    if (!db_ready_)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string idem_key = "lock:" + request->biz_id() + ":" + request->instance_id();
    const std::string params =
        Codec::Sha256Hex(std::to_string(request->steam_id()) + "|" + request->instance_id() + "|" +
                         request->biz_id() + "|" + std::to_string(request->biz_type()));

    auto guard = idempotency_.LockKey(request->steam_id(), idem_key);
    std::string cached;
    const auto lookup = idempotency_.Find(request->steam_id(), idem_key, params, cached);
    if (lookup == ItemIdempotency::Lookup::Conflict)
    {
        response->set_error_code(ErrorCode::IDEMPOTENCY_KEY_CONFLICT);
        return grpc::Status::OK;
    }
    if (lookup == ItemIdempotency::Lookup::Hit)
    {
        if (!response->ParseFromString(cached))
        {
            response->set_error_code(ErrorCode::FAILED);
        }
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    SqlTransaction transaction(conn.get());
    if (!transaction.Begin())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string select = "SELECT steam_id, status FROM item_instance WHERE instance_id='" +
                               conn->EscapeString(request->instance_id()) + "' FOR UPDATE";
    if (!conn->Query(select))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    bool found = false;
    uint64_t owner = 0;
    uint32_t status = 0;
    if (conn->NextRow())
    {
        MYSQL_ROW row = conn->GetRow();
        owner = ReadU64(row, 0);
        status = static_cast<uint32_t>(ReadU64(row, 1));
        found = true;
    }
    conn->FreeResult();

    if (!found || owner != request->steam_id())
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::ITEM_NOT_OWNED);
        return grpc::Status::OK;
    }
    if (status == kInstanceStatusConsumed || status == kInstanceStatusEscrow)
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::ITEM_LOCKED);
        return grpc::Status::OK;
    }

    if (!conn->Execute("UPDATE item_instance SET status=" + std::to_string(kInstanceStatusEscrow) +
                       ", update_time=" + std::to_string(Now()) + " WHERE instance_id='" +
                       conn->EscapeString(request->instance_id()) + "'"))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    if (!transaction.Commit())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_lock_status(kInstanceStatusEscrow);

    idempotency_.Save(request->steam_id(), idem_key, params, response->SerializeAsString());
    LOG_INFO("托管锁定成功 steam_id={} instance={} biz={}", request->steam_id(),
             request->instance_id(), request->biz_id());
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::UnlockInstance(grpc::ServerContext* context,
                                             const ::ItemService::UnlockInstanceRequest* request,
                                             ::ItemService::UnlockInstanceResponse* response)
{
    EnsureInitialized();
    grpc::Status auth = RequireSteamId(context, request->steam_id());
    if (!auth.ok()) return auth;

    if (request->instance_id().empty() || request->biz_id().empty())
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }
    if (!db_ready_)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string idem_key = "unlock:" + request->biz_id() + ":" + request->instance_id();
    const std::string params =
        Codec::Sha256Hex(std::to_string(request->steam_id()) + "|" + request->instance_id() + "|" +
                         request->biz_id() + "|" + std::to_string(request->biz_type()));

    auto guard = idempotency_.LockKey(request->steam_id(), idem_key);
    std::string cached;
    const auto lookup = idempotency_.Find(request->steam_id(), idem_key, params, cached);
    if (lookup == ItemIdempotency::Lookup::Conflict)
    {
        response->set_error_code(ErrorCode::IDEMPOTENCY_KEY_CONFLICT);
        return grpc::Status::OK;
    }
    if (lookup == ItemIdempotency::Lookup::Hit)
    {
        if (!response->ParseFromString(cached))
        {
            response->set_error_code(ErrorCode::FAILED);
        }
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    SqlTransaction transaction(conn.get());
    if (!transaction.Begin())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string select = "SELECT steam_id, status FROM item_instance WHERE instance_id='" +
                               conn->EscapeString(request->instance_id()) + "' FOR UPDATE";
    if (!conn->Query(select))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    bool found = false;
    uint64_t owner = 0;
    uint32_t status = 0;
    if (conn->NextRow())
    {
        MYSQL_ROW row = conn->GetRow();
        owner = ReadU64(row, 0);
        status = static_cast<uint32_t>(ReadU64(row, 1));
        found = true;
    }
    conn->FreeResult();

    if (!found || owner != request->steam_id())
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::ITEM_NOT_OWNED);
        return grpc::Status::OK;
    }
    if (status == kInstanceStatusConsumed)
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::ITEM_LOCKED);
        return grpc::Status::OK;
    }

    if (status == kInstanceStatusEscrow)
    {
        if (!conn->Execute("UPDATE item_instance SET status=" + std::to_string(kInstanceStatusInBag) +
                           ", update_time=" + std::to_string(Now()) + " WHERE instance_id='" +
                           conn->EscapeString(request->instance_id()) + "'"))
        {
            transaction.Rollback();
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }
    }

    if (!transaction.Commit())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_lock_status(kInstanceStatusInBag);

    idempotency_.Save(request->steam_id(), idem_key, params, response->SerializeAsString());
    LOG_INFO("托管解锁成功 steam_id={} instance={} biz={}", request->steam_id(),
             request->instance_id(), request->biz_id());
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::ResetSeasonInventory(
    grpc::ServerContext* context, const ::ItemService::ResetSeasonInventoryRequest* request,
    ::ItemService::ResetSeasonInventoryResponse* response)
{
    EnsureInitialized();
    grpc::Status auth = RequireSteamId(context, request->steam_id());
    if (!auth.ok()) return auth;

    if (request->season_id() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }
    if (!db_ready_)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string idem_key = "season:reset:" + std::to_string(request->season_id()) + ":" +
                                 std::to_string(request->step());
    const std::string params = Codec::Sha256Hex(std::to_string(request->steam_id()) + "|" +
                                                std::to_string(request->season_id()) + "|" +
                                                std::to_string(request->step()));

    auto guard = idempotency_.LockKey(request->steam_id(), idem_key);
    std::string cached;
    const auto lookup = idempotency_.Find(request->steam_id(), idem_key, params, cached);
    if (lookup == ItemIdempotency::Lookup::Conflict)
    {
        response->set_error_code(ErrorCode::IDEMPOTENCY_KEY_CONFLICT);
        return grpc::Status::OK;
    }
    if (lookup == ItemIdempotency::Lookup::Hit)
    {
        // 幂等命中：回放上次清理数量，但 reset_state 标记为“已跳过”
        ::ItemService::ResetSeasonInventoryResponse replay;
        if (replay.ParseFromString(cached))
        {
            response->set_reclaimed_item_count(replay.reclaimed_item_count());
            response->set_reclaimed_currency_amount(replay.reclaimed_currency_amount());
        }
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_reset_state(1);
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    SqlTransaction transaction(conn.get());
    if (!transaction.Begin())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    CurrencyRow currency;
    if (!LockCurrencyRow(*conn, request->steam_id(), currency))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    // 赛季道具：source_type 为“赛季”或 season 的实例（表结构无 season_id 列，按来源类型回收）
    const std::string select =
        "SELECT instance_id FROM item_instance WHERE steam_id=" + std::to_string(request->steam_id()) +
        " AND status<>" + std::to_string(kInstanceStatusConsumed) +
        " AND source_type IN ('赛季','season') FOR UPDATE";
    if (!conn->Query(select))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    std::vector<std::string> instance_ids;
    while (conn->NextRow())
    {
        instance_ids.push_back(ReadText(conn->GetRow(), 0));
    }
    conn->FreeResult();

    const uint64_t now = Now();
    for (const auto& instance_id : instance_ids)
    {
        const std::string escaped = conn->EscapeString(instance_id);
        if (!conn->Execute("UPDATE item_instance SET status=" +
                           std::to_string(kInstanceStatusConsumed) + ", update_time=" +
                           std::to_string(now) + " WHERE instance_id='" + escaped + "'") ||
            !conn->Execute("DELETE FROM player_inventory WHERE instance_id='" + escaped + "'"))
        {
            transaction.Rollback();
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }
    }

    const uint64_t reclaimed_currency = currency.Get(CurrencyIndex("season_coin"));
    if (reclaimed_currency > 0)
    {
        if (!conn->Execute("UPDATE player_currency SET season_coin=0, version=version+1, last_update_time=" +
                           std::to_string(now) +
                           " WHERE steam_id=" + std::to_string(request->steam_id())))
        {
            transaction.Rollback();
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }
    }

    if (!transaction.Commit())
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_reset_state(0);
    response->set_reclaimed_item_count(static_cast<uint32_t>(instance_ids.size()));
    response->set_reclaimed_currency_amount(reclaimed_currency);

    idempotency_.Save(request->steam_id(), idem_key, params, response->SerializeAsString());
    LOG_INFO("赛季背包重置 steam_id={} season={} step={} 回收道具={} 回收赛季币={}",
             request->steam_id(), request->season_id(), request->step(), instance_ids.size(),
             reclaimed_currency);
    return grpc::Status::OK;
}
