#include "TradingServiceImpl.h"

#include "CommonDef.h"
#include "ConfigManager.h"
#include "DatabasePool.h"
#include "IdempotencyStore.h"
#include "Logger.h"
#include "RedisPool.h"
#include "ServiceClient.h"
#include "SteamIdentity.h"
#include "TimeUtil.h"
#include "TradingManager.h"

#include "item.grpc.pb.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    constexpr uint32_t kInstanceInBag = 0;
    constexpr uint32_t kInstanceEscrow = 1;
    constexpr uint32_t kTradeBagType = 1;
    constexpr uint32_t kTradeBagCapacity = 200;
    constexpr uint32_t kIdempotencyTtlSeconds = 7 * 24 * 3600;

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

    class SqlTransaction
    {
    public:
        explicit SqlTransaction(DBConnection* conn) : conn_(conn) {}

        ~SqlTransaction()
        {
            if (active_) conn_->Execute("ROLLBACK");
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

    std::string ActiveKey(uint64_t steam_id)
    {
        return "trade:active:" + std::to_string(steam_id);
    }

    std::string CooldownKey(uint64_t steam_id)
    {
        return "trade:cooldown:" + std::to_string(steam_id);
    }

    std::string DailyKey(uint64_t steam_id)
    {
        return "trade:daily:" + std::to_string(steam_id) + ":" +
               std::to_string(TimeUtil::NowSeconds() / 86400);
    }

    // Redis 计数（生产多实例需要 Lua 保证原子性；当前为单实例开发形态）
    long long RedisGetLong(const std::string& key)
    {
        if (!RedisPool::Instance().IsInitialized()) return -1;
        try
        {
            auto value = RedisPool::Instance().Get(key);
            if (!value.has_value()) return 0;
            return std::strtoll(value->c_str(), nullptr, 10);
        }
        catch (const std::exception& e)
        {
            LOG_WARN("Redis 读取计数失败 {}: {}", key, e.what());
            return -1;
        }
    }

    void RedisIncr(const std::string& key, long long delta, int ttl_seconds)
    {
        if (!RedisPool::Instance().IsInitialized()) return;
        try
        {
            RedisPool::Instance().IncrBy(key, delta);
            if (ttl_seconds > 0) RedisPool::Instance().Expire(key, std::chrono::seconds(ttl_seconds));
        }
        catch (const std::exception& e)
        {
            LOG_WARN("Redis 计数写入失败 {}: {}", key, e.what());
        }
    }

    bool RedisExists(const std::string& key)
    {
        if (!RedisPool::Instance().IsInitialized()) return false;
        try
        {
            auto value = RedisPool::Instance().Get(key);
            return value.has_value();
        }
        catch (const std::exception&)
        {
            return false;
        }
    }

    uint32_t DbActiveListingCount(DBConnection& conn, uint64_t seller_id)
    {
        const std::string sql = "SELECT COUNT(*) FROM trade_listings WHERE seller_id=" +
                                std::to_string(seller_id) + " AND status=0";
        if (!conn.Query(sql)) return 0;
        uint32_t count = 0;
        if (conn.NextRow())
        {
            count = static_cast<uint32_t>(ReadU64(conn.GetRow(), 0));
        }
        conn.FreeResult();
        return count;
    }

    // 取货币行并加锁；行不存在时补零值行
    bool LockGold(DBConnection& conn, uint64_t steam_id, uint64_t& gold)
    {
        if (!conn.Execute("INSERT IGNORE INTO player_currency (steam_id) VALUES (" +
                          std::to_string(steam_id) + ")"))
        {
            return false;
        }
        const std::string sql = "SELECT gold FROM player_currency WHERE steam_id=" +
                                std::to_string(steam_id) + " FOR UPDATE";
        if (!conn.Query(sql)) return false;
        bool found = false;
        if (conn.NextRow())
        {
            gold = ReadU64(conn.GetRow(), 0);
            found = true;
        }
        conn.FreeResult();
        return found;
    }

    bool MoveInventoryToBuyer(DBConnection& conn, uint64_t seller_id, uint64_t buyer_id,
                              const std::string& instance_id)
    {
        const std::string remove = "DELETE FROM player_inventory WHERE instance_id='" +
                                   conn.EscapeString(instance_id) + "'";
        if (!conn.Execute(remove)) return false;

        const std::string used_sql = "SELECT slot_index FROM player_inventory WHERE steam_id=" +
                                     std::to_string(buyer_id) + " AND bag_type=" +
                                     std::to_string(kTradeBagType) + " ORDER BY slot_index";
        if (!conn.Query(used_sql)) return false;
        std::vector<uint32_t> used;
        while (conn.NextRow())
        {
            used.push_back(static_cast<uint32_t>(ReadU64(conn.GetRow(), 0)));
        }
        conn.FreeResult();

        uint32_t slot = 0;
        for (uint32_t index : used)
        {
            if (index > slot) break;
            if (index == slot) ++slot;
        }
        if (slot >= kTradeBagCapacity) return false;

        std::ostringstream insert;
        insert << "INSERT INTO player_inventory (steam_id, bag_type, slot_index, instance_id, update_time)"
               << " VALUES (" << buyer_id << "," << kTradeBagType << "," << slot << ",'"
               << conn.EscapeString(instance_id) << "'," << TimeUtil::NowSeconds() << ")";
        (void)seller_id;
        return conn.Execute(insert.str());
    }

    // 调 ItemService 锁定/解锁托管实例；返回 0 表示成功
    int32_t CallItemLock(uint64_t steam_id, const std::string& instance_id, const std::string& biz_id,
                         bool lock)
    {
        auto client = ServiceClient::Instance().GetClient("ItemService");
        if (!client)
        {
            LOG_ERROR("ItemService 通道不可用，无法{}托管: instance={}", lock ? "锁定" : "解锁",
                      instance_id);
            return ErrorCode::SERVICE_UNAVAILABLE;
        }

        grpc::ClientContext context;
        SteamIdentity::ApplyInternalMetadata(context, steam_id);
        context.set_deadline(std::chrono::system_clock::now() + std::chrono::milliseconds(2000));

        auto stub = ::ItemService::ItemService::NewStub(client->GetChannel());
        if (lock)
        {
            ::ItemService::LockInstanceRequest request;
            ::ItemService::LockInstanceResponse response;
            request.set_steam_id(steam_id);
            request.set_instance_id(instance_id);
            request.set_biz_id(biz_id);
            request.set_biz_type(1);
            const grpc::Status status = stub->LockInstance(&context, request, &response);
            return status.ok() ? response.error_code() : ErrorCode::FAILED;
        }

        ::ItemService::UnlockInstanceRequest request;
        ::ItemService::UnlockInstanceResponse response;
        request.set_steam_id(steam_id);
        request.set_instance_id(instance_id);
        request.set_biz_id(biz_id);
        request.set_biz_type(1);
        const grpc::Status status = stub->UnlockInstance(&context, request, &response);
        return status.ok() ? response.error_code() : ErrorCode::FAILED;
    }

    // 购买重放：挂单已售出时按 trade_history 还原结果，保证同一结算单号只成交一次
    bool LoadSoldTrade(DBConnection& conn, uint64_t listing_id, uint32_t price, uint32_t& tax,
                       uint64_t& seller_id)
    {
        const std::string sql = "SELECT tax, seller_id FROM trade_history WHERE listing_id=" +
                                std::to_string(listing_id) + " ORDER BY id LIMIT 1";
        if (!conn.Query(sql)) return false;
        bool found = false;
        if (conn.NextRow())
        {
            MYSQL_ROW row = conn.GetRow();
            tax = static_cast<uint32_t>(ReadU64(row, 0));
            seller_id = ReadU64(row, 1);
            found = true;
        }
        conn.FreeResult();
        (void)price;
        return found;
    }
} // namespace

TradingServiceImpl::TradingServiceImpl() = default;
TradingServiceImpl::~TradingServiceImpl() = default;

grpc::Status TradingServiceImpl::CreateListing(
    grpc::ServerContext* context,
    const ::TradingService::CreateListingRequest* request,
    ::TradingService::CreateListingResponse* response)
{
    const uint64_t seller_id = request->seller_steam_id();

    LOG_INFO("CreateListing request: seller={} item={} instance={} price={}", seller_id,
             request->item_id(), request->instance_id(), request->price());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, seller_id);
    if (!identity.ok()) return identity;

    auto& trading = TradingManager::Instance();
    if (request->instance_id().empty() || request->price() < trading.MinPrice() ||
        request->price() > trading.MaxPrice())
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }
    if (!trading.IsItemTradeable(request->item_id()))
    {
        response->set_error_code(ErrorCode::TRADE_ITEM_NOT_ALLOWED);
        return grpc::Status::OK;
    }

    const std::string idem_key =
        "trade:create:" + std::to_string(seller_id) + ":" +
        (request->trade_id().empty() ? request->instance_id() + ":" + std::to_string(request->price())
                                     : request->trade_id());
    auto guard = IdempotencyStore::LockKey(idem_key);
    std::string cached;
    if (IdempotencyStore::Lookup(idem_key, cached))
    {
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_listing_id(std::strtoull(cached.c_str(), nullptr, 10));
        return grpc::Status::OK;
    }

    // 限额：同时挂单 5 件、每日 10 次、冷却 5 分钟
    if (RedisExists(CooldownKey(seller_id)))
    {
        response->set_error_code(ErrorCode::TRADE_LIMIT_EXCEEDED);
        return grpc::Status::OK;
    }

    {
        auto conn = DatabasePool::Instance().GetConnection();
        if (!conn)
        {
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }
        long long active = RedisGetLong(ActiveKey(seller_id));
        if (active <= 0)
        {
            active = DbActiveListingCount(*conn, seller_id);
            if (RedisPool::Instance().IsInitialized())
            {
                try
                {
                    RedisPool::Instance().Set(ActiveKey(seller_id), std::to_string(active),
                                              std::chrono::seconds(7 * 86400));
                }
                catch (const std::exception& e)
                {
                    LOG_WARN("初始化挂单计数失败: {}", e.what());
                }
            }
        }
        if (active >= static_cast<long long>(trading.MaxActiveListings()))
        {
            response->set_error_code(ErrorCode::TRADE_LIMIT_EXCEEDED);
            return grpc::Status::OK;
        }

        const long long daily = RedisGetLong(DailyKey(seller_id));
        if (daily >= static_cast<long long>(trading.DailyLimit()))
        {
            response->set_error_code(ErrorCode::TRADE_LIMIT_EXCEEDED);
            return grpc::Status::OK;
        }
    }

    const uint64_t listing_id = trading.NextListingId();

    // 先托管：ItemService 校验拥有关系与实例状态（已锁定/已消耗会拒绝）
    const int32_t lock_code = CallItemLock(seller_id, request->instance_id(),
                                           std::to_string(listing_id), true);
    if (lock_code != ErrorCode::SUCCESS)
    {
        response->set_error_code(lock_code);
        return grpc::Status::OK;
    }

    const uint64_t now = TimeUtil::NowSeconds();
    {
        auto conn = DatabasePool::Instance().GetConnection();
        if (!conn)
        {
            CallItemLock(seller_id, request->instance_id(), std::to_string(listing_id), false);
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }

        SqlTransaction transaction(conn.get());
        if (!transaction.Begin())
        {
            CallItemLock(seller_id, request->instance_id(), std::to_string(listing_id), false);
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }

        std::ostringstream listing_sql;
        listing_sql << "INSERT INTO trade_listings (listing_id, seller_id, item_id, price, create_time,"
                       " expire_time, status) VALUES ("
                    << listing_id << "," << seller_id << "," << request->item_id() << ","
                    << request->price() << "," << now << ","
                    << (now + trading.ListingTtlSeconds()) << ",0)";
        if (!conn->Execute(listing_sql.str()))
        {
            transaction.Rollback();
            CallItemLock(seller_id, request->instance_id(), std::to_string(listing_id), false);
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }

        std::ostringstream escrow_sql;
        escrow_sql << "INSERT INTO trade_escrow (escrow_id, listing_id, seller_id, buyer_id, instance_id,"
                      " item_id, quantity, currency_type, currency_amount, escrow_state, create_time,"
                      " release_time) VALUES ('"
                   << conn->EscapeString("esc:" + std::to_string(listing_id)) << "'," << listing_id << ","
                   << seller_id << ",0,'" << conn->EscapeString(request->instance_id()) << "',"
                   << request->item_id() << ",1,'gold'," << request->price() << ",0," << now << ",0)";
        if (!conn->Execute(escrow_sql.str()) || !transaction.Commit())
        {
            transaction.Rollback();
            CallItemLock(seller_id, request->instance_id(), std::to_string(listing_id), false);
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }
    }

    // 挂单成功后才消耗每日次数与写入冷却，失败请求不占用额度
    RedisIncr(DailyKey(seller_id), 1, 2 * 86400);
    RedisIncr(ActiveKey(seller_id), 1, 7 * 86400);
    if (RedisPool::Instance().IsInitialized())
    {
        try
        {
            RedisPool::Instance().Set(CooldownKey(seller_id), std::to_string(now),
                                      std::chrono::seconds(trading.CooldownSeconds()));
        }
        catch (const std::exception& e)
        {
            LOG_WARN("写入上架冷却失败: {}", e.what());
        }
    }

    IdempotencyStore::Save(idem_key, std::to_string(listing_id), kIdempotencyTtlSeconds);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_listing_id(listing_id);
    LOG_INFO("上架成功 listing={} seller={} instance={} price={}", listing_id, seller_id,
             request->instance_id(), request->price());
    return grpc::Status::OK;
}

grpc::Status TradingServiceImpl::CancelListing(
    grpc::ServerContext* context,
    const ::TradingService::CancelListingRequest* request,
    ::TradingService::CancelListingResponse* response)
{
    const uint64_t seller_id = request->seller_steam_id();

    LOG_INFO("CancelListing request: seller={} listing={}", seller_id, request->listing_id());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, seller_id);
    if (!identity.ok()) return identity;

    auto conn = DatabasePool::Instance().GetConnection();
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

    const std::string listing_sql =
        "SELECT seller_id, status FROM trade_listings WHERE listing_id=" +
        std::to_string(request->listing_id()) + " FOR UPDATE";
    if (!conn->Query(listing_sql) || !conn->NextRow())
    {
        conn->FreeResult();
        transaction.Rollback();
        response->set_error_code(ErrorCode::TRADE_LISTING_INVALID);
        return grpc::Status::OK;
    }
    MYSQL_ROW listing_row = conn->GetRow();
    const uint64_t owner = ReadU64(listing_row, 0);
    const uint32_t status = static_cast<uint32_t>(ReadU64(listing_row, 1));
    conn->FreeResult();

    if (owner != seller_id)
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::TRADE_LISTING_INVALID);
        return grpc::Status::OK;
    }
    if (status == kTradeSold)
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::TRADE_LISTING_INVALID);
        return grpc::Status::OK;
    }
    if (status == kTradeCancelled)
    {
        // 重复下架幂等返回
        transaction.Rollback();
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_escrow_state(kEscrowReturned);
        return grpc::Status::OK;
    }

    const std::string escrow_sql =
        "SELECT instance_id FROM trade_escrow WHERE listing_id=" +
        std::to_string(request->listing_id()) + " AND escrow_state=0 FOR UPDATE";
    if (!conn->Query(escrow_sql) || !conn->NextRow())
    {
        conn->FreeResult();
        transaction.Rollback();
        response->set_error_code(ErrorCode::TRADE_LISTING_INVALID);
        return grpc::Status::OK;
    }
    const std::string instance_id = ReadText(conn->GetRow(), 0);
    conn->FreeResult();

    const uint64_t now = TimeUtil::NowSeconds();
    std::ostringstream update;
    update << "UPDATE trade_listings SET status=2 WHERE listing_id=" << request->listing_id();
    std::ostringstream escrow_update;
    escrow_update << "UPDATE trade_escrow SET escrow_state=2, release_time=" << now
                  << " WHERE listing_id=" << request->listing_id() << " AND escrow_state=0";
    if (!conn->Execute(update.str()) || !conn->Execute(escrow_update.str()) || !transaction.Commit())
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    // 托管退回原主：清掉实例锁定状态
    const int32_t unlock_code =
        CallItemLock(seller_id, instance_id, std::to_string(request->listing_id()), false);
    if (unlock_code != ErrorCode::SUCCESS)
    {
        LOG_WARN("下架后解托管失败 listing={} code={}", request->listing_id(), unlock_code);
    }

    RedisIncr(ActiveKey(seller_id), -1, 7 * 86400);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_escrow_state(kEscrowReturned);
    LOG_INFO("下架成功 listing={} instance={} 已退回卖家", request->listing_id(), instance_id);
    return grpc::Status::OK;
}

grpc::Status TradingServiceImpl::GetListings(
    grpc::ServerContext* context,
    const ::TradingService::GetListingsRequest* request,
    ::TradingService::GetListingsResponse* response)
{
    (void)context;
    (void)request;

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string sql =
        "SELECT l.listing_id, l.seller_id, l.item_id, l.price, l.status, l.create_time,"
        " COALESCE(e.instance_id,'') FROM trade_listings l"
        " LEFT JOIN trade_escrow e ON e.listing_id = l.listing_id"
        " WHERE l.status=0 ORDER BY l.create_time DESC LIMIT 200";
    if (!conn->Query(sql))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    while (conn->NextRow())
    {
        MYSQL_ROW row = conn->GetRow();
        if (!row) continue;
        auto* info = response->add_listings();
        info->set_listing_id(ReadU64(row, 0));
        info->set_seller_steam_id(ReadU64(row, 1));
        info->set_item_id(static_cast<uint32_t>(ReadU64(row, 2)));
        info->set_price(static_cast<uint32_t>(ReadU64(row, 3)));
        info->set_status(static_cast<uint32_t>(ReadU64(row, 4)));
        info->set_create_time(ReadU64(row, 5));
        info->set_instance_id(ReadText(row, 6));
    }
    conn->FreeResult();

    response->set_error_code(ErrorCode::SUCCESS);
    return grpc::Status::OK;
}

grpc::Status TradingServiceImpl::PurchaseItem(
    grpc::ServerContext* context,
    const ::TradingService::PurchaseItemRequest* request,
    ::TradingService::PurchaseItemResponse* response)
{
    const uint64_t buyer_id = request->buyer_steam_id();

    LOG_INFO("PurchaseItem request: buyer={} listing={} settlement={}", buyer_id, request->listing_id(),
             request->settlement_id());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, buyer_id);
    if (!identity.ok()) return identity;

    const std::string idem_key = "trade:purchase:" + std::to_string(buyer_id) + ":" +
                                 (request->settlement_id().empty()
                                      ? std::to_string(request->listing_id())
                                      : request->settlement_id());
    auto guard = IdempotencyStore::LockKey(idem_key);
    std::string cached;
    if (IdempotencyStore::Lookup(idem_key, cached))
    {
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_tax_amount(static_cast<uint32_t>(std::strtoul(cached.c_str(), nullptr, 10)));
        return grpc::Status::OK;
    }

    auto& trading = TradingManager::Instance();
    auto conn = DatabasePool::Instance().GetConnection();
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

    // 锁挂单行
    const std::string listing_sql =
        "SELECT seller_id, item_id, price, status FROM trade_listings WHERE listing_id=" +
        std::to_string(request->listing_id()) + " FOR UPDATE";
    if (!conn->Query(listing_sql) || !conn->NextRow())
    {
        conn->FreeResult();
        transaction.Rollback();
        response->set_error_code(ErrorCode::TRADE_LISTING_INVALID);
        return grpc::Status::OK;
    }
    MYSQL_ROW row = conn->GetRow();
    const uint64_t seller_id = ReadU64(row, 0);
    const uint32_t item_id = static_cast<uint32_t>(ReadU64(row, 1));
    const uint32_t price = static_cast<uint32_t>(ReadU64(row, 2));
    const uint32_t status = static_cast<uint32_t>(ReadU64(row, 3));
    conn->FreeResult();

    if (status == kTradeSold)
    {
        uint32_t tax = 0;
        uint64_t history_seller = 0;
        const bool found = LoadSoldTrade(*conn, request->listing_id(), price, tax, history_seller);
        transaction.Rollback();
        if (!found)
        {
            response->set_error_code(ErrorCode::TRADE_LISTING_INVALID);
            return grpc::Status::OK;
        }
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_tax_amount(tax);
        response->set_tax_rate(trading.TaxRateFor(item_id));
        response->set_seller_income(price - tax);
        response->set_trade_id(request->settlement_id());
        IdempotencyStore::Save(idem_key, std::to_string(tax), kIdempotencyTtlSeconds);
        return grpc::Status::OK;
    }
    if (status != kTradeActive)
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::TRADE_LISTING_INVALID);
        return grpc::Status::OK;
    }
    if (seller_id == buyer_id)
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }
    if (request->price() != 0 && request->price() != price)
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    // 锁托管并取实例
    const std::string escrow_sql =
        "SELECT escrow_id, instance_id FROM trade_escrow WHERE listing_id=" +
        std::to_string(request->listing_id()) + " AND escrow_state=0 FOR UPDATE";
    if (!conn->Query(escrow_sql) || !conn->NextRow())
    {
        conn->FreeResult();
        transaction.Rollback();
        response->set_error_code(ErrorCode::TRADE_LISTING_INVALID);
        return grpc::Status::OK;
    }
    row = conn->GetRow();
    const std::string escrow_id = ReadText(row, 0);
    const std::string instance_id = ReadText(row, 1);
    conn->FreeResult();

    // 行锁校验买卖双方余额
    uint64_t buyer_gold = 0;
    uint64_t seller_gold = 0;
    if (!LockGold(*conn, buyer_id, buyer_gold) || !LockGold(*conn, seller_id, seller_gold))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }
    if (buyer_gold < price)
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::CURRENCY_INSUFFICIENT);
        return grpc::Status::OK;
    }

    const uint32_t tax = trading.CalculateTax(item_id, price);
    const uint64_t net = static_cast<uint64_t>(price) - tax;
    const uint64_t now = TimeUtil::NowSeconds();
    const std::string trade_id =
        request->settlement_id().empty() ? "trade:" + std::to_string(request->listing_id())
                                         : request->settlement_id();

    std::ostringstream buyer_sql;
    buyer_sql << "UPDATE player_currency SET gold=" << (buyer_gold - price)
              << ", version=version+1, last_update_time=" << now << " WHERE steam_id=" << buyer_id;
    std::ostringstream seller_sql;
    seller_sql << "UPDATE player_currency SET gold=" << (seller_gold + net)
               << ", version=version+1, last_update_time=" << now << " WHERE steam_id=" << seller_id;
    if (!conn->Execute(buyer_sql.str()) || !conn->Execute(seller_sql.str()))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    // 转移道具：实例归属改买家并解除托管状态，背包槽位随之迁移
    std::ostringstream item_sql;
    item_sql << "UPDATE item_instance SET steam_id=" << buyer_id << ", status=" << kInstanceInBag
             << ", update_time=" << now << " WHERE instance_id='" << conn->EscapeString(instance_id)
             << "' AND steam_id=" << seller_id << " AND status=" << kInstanceEscrow;
    if (!conn->Execute(item_sql.str()) || conn->GetAffectedRows() == 0)
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::TRADE_LISTING_INVALID);
        return grpc::Status::OK;
    }
    if (!MoveInventoryToBuyer(*conn, seller_id, buyer_id, instance_id))
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    std::ostringstream escrow_update;
    escrow_update << "UPDATE trade_escrow SET escrow_state=1, buyer_id=" << buyer_id
                  << ", release_time=" << now << " WHERE escrow_id='"
                  << conn->EscapeString(escrow_id) << "' AND escrow_state=0";
    std::ostringstream listing_update;
    listing_update << "UPDATE trade_listings SET status=1 WHERE listing_id="
                   << request->listing_id() << " AND status=0";
    if (!conn->Execute(escrow_update.str()) || !conn->Execute(listing_update.str()) ||
        conn->GetAffectedRows() == 0)
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::TRADE_LISTING_INVALID);
        return grpc::Status::OK;
    }

    std::ostringstream history_sql;
    history_sql << "INSERT INTO trade_history (listing_id, seller_id, buyer_id, item_id, price,"
                   " trade_time, tax) VALUES ("
                << request->listing_id() << "," << seller_id << "," << buyer_id << "," << item_id << ","
                << price << "," << now << "," << tax << ")";
    std::ostringstream tax_sql;
    tax_sql << "INSERT INTO trade_tax_detail (trade_id, listing_id, seller_id, buyer_id, gross_price,"
                " tax_rate, tax_amount, net_amount, currency_type, create_time) VALUES ('"
             << conn->EscapeString(trade_id) << "'," << request->listing_id() << "," << seller_id << ","
             << buyer_id << "," << price << "," << trading.TaxRateFor(item_id) << "," << tax << ","
             << net << ",'gold'," << now << ")";
    if (!conn->Execute(history_sql.str()) || !conn->Execute(tax_sql.str()) || !transaction.Commit())
    {
        transaction.Rollback();
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    RedisIncr(ActiveKey(seller_id), -1, 7 * 86400);
    IdempotencyStore::Save(idem_key, std::to_string(tax), kIdempotencyTtlSeconds);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_tax_amount(tax);
    response->set_tax_rate(trading.TaxRateFor(item_id));
    response->set_seller_income(net);
    response->set_trade_id(trade_id);
    LOG_INFO("成交 listing={} seller={} buyer={} price={} tax={} net={}", request->listing_id(),
             seller_id, buyer_id, price, tax, net);
    return grpc::Status::OK;
}
