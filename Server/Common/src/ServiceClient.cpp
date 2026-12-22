#include "ServiceClient.h"
#include "Logger.h"

ServiceClient& ServiceClient::Instance()
{
    static ServiceClient instance;
    return instance;
}

void ServiceClient::Initialize()
{
    std::lock_guard<std::mutex> lock(mutex_);

    addresses_ = {
        {"CharacterGrowthService", "127.0.0.1:8001"},
        {"SkillSystemService", "127.0.0.1:8002"},
        {"TowerClimbService", "127.0.0.1:8003"},
        // V2：共鸣能力并入 8002，8004 改为道具服务
        {"SkillResonanceService", "127.0.0.1:8002"},
        {"ItemService", "127.0.0.1:8004"},
        {"SeasonService", "127.0.0.1:8005"},
        {"TradingService", "127.0.0.1:8006"},
        {"SteamService", "127.0.0.1:8007"},
        {"AntiCheatService", "127.0.0.1:8008"}
    };

    for (const auto& [name, addr] : addresses_)
    {
        clients_[name] = std::make_shared<GrpcClient>(addr);
        LOG_INFO("Service client initialized: {} -> {}", name, addr);
    }
}

void ServiceClient::Shutdown()
{
    std::lock_guard<std::mutex> lock(mutex_);
    clients_.clear();
    LOG_INFO("All service clients shutdown");
}

std::shared_ptr<GrpcClient> ServiceClient::GetClient(const std::string& service_name)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = clients_.find(service_name);
    if (it != clients_.end())
    {
        return it->second;
    }
    LOG_WARN("Service client not found: {}", service_name);
    return nullptr;
}

void ServiceClient::SetServiceAddress(const std::string& service_name, const std::string& address)
{
    std::lock_guard<std::mutex> lock(mutex_);
    addresses_[service_name] = address;
    clients_[service_name] = std::make_shared<GrpcClient>(address);
    LOG_INFO("Service address updated: {} -> {}", service_name, address);
}