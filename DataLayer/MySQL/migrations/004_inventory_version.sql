-- V2 P0：背包版本（ConsumeItems 乐观锁），可重复执行。
-- 执行：mysql -u <user> -p endless_tower < 004_inventory_version.sql

CREATE TABLE IF NOT EXISTS player_inventory_version (
    steam_id BIGINT UNSIGNED NOT NULL,
    version BIGINT UNSIGNED NOT NULL DEFAULT 0,
    updated_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (steam_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
