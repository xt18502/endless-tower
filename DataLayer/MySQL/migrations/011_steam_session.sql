-- 011：8007 SteamService 本地会话表（可重复执行）
-- 背景：8007 需要把 Steam 会话校验结果落本地表，避免每次请求都依赖 Steamworks SDK；
--       仓库没有 SDK，网关未配置时 8007 返回 SERVICE_UNAVAILABLE，不伪造 valid=true。
-- 边界：只新增 steam_session；成就/榜/云存档复用 schema.sql 已有的
--       player_achievements / steam_leaderboards / player_cloud_saves。
-- 执行：mysql -u <user> -p endless_tower < 011_steam_session.sql

CREATE TABLE IF NOT EXISTS steam_session (
    steam_id BIGINT UNSIGNED NOT NULL,
    token_hash CHAR(64) NOT NULL,
    issued_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    expires_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    last_seen_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    revoked TINYINT(1) NOT NULL DEFAULT 0,
    PRIMARY KEY (steam_id, token_hash),
    KEY idx_steam_session_expiry (expires_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
