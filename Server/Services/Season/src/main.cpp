#include "SeasonServiceImpl.h"

#include "ConfigManager.h"
#include "CommonDef.h"
#include "Logger.h"
#include "SeasonManager.h"
#include "SeasonResetOrchestrator.h"
#include "ServiceRunner.h"

#include <cstdlib>
#include <string>

int main(int argc, char** argv)
{
    static SeasonServiceImpl service;

    ServiceOptions options;
    options.name = "SeasonService";
    options.default_port = ServicePort::SEASON;
    options.register_services = [](grpc::ServerBuilder& builder) {
        builder.RegisterService(&service);
    };

    // 赛季结束的定时器在配置里没有独立进程，开发/演练环境用环境变量触发一次同步编排：
    //   ENDLESS_TOWER_SEASON_RESET_ON_START=1
    //   ENDLESS_TOWER_SEASON_RESET_SEASON_ID=<赛季ID，缺省取配置 current_season_id>
    // 编排失败不影响服务启动，进度保留在 season:reset:{season_id}:progress，可重启续跑。
    options.on_started = [] {
        SeasonManager::Instance().Initialize();

        const char* enabled = std::getenv("ENDLESS_TOWER_SEASON_RESET_ON_START");
        if (enabled == nullptr || std::string(enabled) != "1")
        {
            return;
        }

        uint32_t season_id = ConfigManager::Instance().GetUint32("season", "current_season_id", 1);
        if (const char* env = std::getenv("ENDLESS_TOWER_SEASON_RESET_SEASON_ID");
            env != nullptr && *env != '\0')
        {
            season_id = static_cast<uint32_t>(std::strtoul(env, nullptr, 10));
        }

        LOG_INFO("启动时触发赛季重置编排: season_id={}", season_id);
        std::string error;
        if (SeasonResetOrchestrator::Instance().Run(season_id, error))
        {
            LOG_INFO("赛季重置编排完成: season_id={}", season_id);
        }
        else
        {
            LOG_ERROR("赛季重置编排失败: {}（进度已保留，可修复后重跑）", error);
        }
    };

    return ServiceRunner::Run(options, argc, argv);
}
