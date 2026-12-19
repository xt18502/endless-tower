#pragma once

// 数据层统一初始化入口。
//
// 背景：8 个微服务共用同一套 MySQL/Redis 配置与连接池，之前只有 ItemService 自己初始化，
// 其余服务首次访问数据库时连接池是空的（DatabasePool::GetConnection 返回 nullptr），
// 表现为“查不到数据”而不是报错。这里把初始化收敛到 Common，由 ServiceRunner 统一调用，
// 各服务不再重复写一份连接池初始化。
//
// 凭据：优先读环境变量（ENDLESS_TOWER_MYSQL_* / ENDLESS_TOWER_REDIS_*），
// 配置文件里的明文只用于本地开发，不允许把密码写进代码。
namespace DataLayer
{
    // 幂等：进程内只尝试一次，重复调用返回缓存结果
    bool EnsureInitialized();

    bool DatabaseReady();
    bool RedisReady();
}
