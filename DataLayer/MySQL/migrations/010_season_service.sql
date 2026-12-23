-- 010：8005 SeasonService 榜单表（可重复执行）
-- 背景：schema.sql 只有 season_tasks（玩家任务进度），没有赛季榜单表；
--       本迁移新增 season_leaderboard，不改 schema.sql，也不改 001–009。
-- 边界：8005 只读榜单；榜单行由榜单写入方/对账任务落表，本服务不编造、不补写。
-- 执行：mysql -u <user> -p endless_tower < 010_season_service.sql

CREATE TABLE IF NOT EXISTS season_leaderboard (
    season_id INT UNSIGNED NOT NULL,
    steam_id BIGINT UNSIGNED NOT NULL,
    player_name VARCHAR(128) NOT NULL DEFAULT '',
    floor_reached INT UNSIGNED NOT NULL DEFAULT 0,
    ranked_seed BIGINT UNSIGNED NOT NULL DEFAULT 0,
    score INT UNSIGNED NOT NULL DEFAULT 0,
    update_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (season_id, steam_id),
    KEY idx_season_leaderboard_rank (season_id, floor_reached DESC, ranked_seed ASC, steam_id ASC)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
