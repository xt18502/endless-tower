-- ItemService V2 独立迁移（8004）。
-- 约束：不修改 DataLayer/MySQL/schema.sql，也不改动任何既有表；本文件只新增道具域的表。
-- 执行：mysql -u <user> -p endless_tower < 001_item_service_v2.sql

CREATE TABLE IF NOT EXISTS item_instance (
    instance_id VARCHAR(64) NOT NULL,
    steam_id BIGINT UNSIGNED NOT NULL,
    item_id INT UNSIGNED NOT NULL,
    count INT UNSIGNED NOT NULL DEFAULT 0,
    bound TINYINT(1) NOT NULL DEFAULT 0,
    slot_index INT NOT NULL DEFAULT -1,
    version INT UNSIGNED NOT NULL DEFAULT 1,
    acquired_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    source VARCHAR(32) NOT NULL DEFAULT '',
    run_id VARCHAR(64) NOT NULL DEFAULT '',
    drop_uid VARCHAR(96) NOT NULL DEFAULT '',
    PRIMARY KEY (instance_id),
    UNIQUE KEY uk_drop_uid (drop_uid),
    KEY idx_steam (steam_id),
    KEY idx_steam_slot (steam_id, slot_index),
    KEY idx_steam_run (steam_id, run_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS item_ledger (
    ledger_id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    steam_id BIGINT UNSIGNED NOT NULL,
    instance_id VARCHAR(64) NOT NULL DEFAULT '',
    item_id INT UNSIGNED NOT NULL DEFAULT 0,
    delta INT NOT NULL DEFAULT 0,
    reason VARCHAR(32) NOT NULL DEFAULT '',
    run_id VARCHAR(64) NOT NULL DEFAULT '',
    drop_uid VARCHAR(96) NOT NULL DEFAULT '',
    idempotency_key VARCHAR(96) NOT NULL DEFAULT '',
    version INT UNSIGNED NOT NULL DEFAULT 0,
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    KEY idx_steam_ledger (steam_id, ledger_id),
    KEY idx_run (run_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS item_run_snapshot (
    run_id VARCHAR(64) NOT NULL,
    steam_id BIGINT UNSIGNED NOT NULL,
    snapshot_sha CHAR(64) NOT NULL DEFAULT '',
    result_sig CHAR(64) NOT NULL DEFAULT '',
    drops_json TEXT NOT NULL,
    committed TINYINT(1) NOT NULL DEFAULT 0,
    rolled_back TINYINT(1) NOT NULL DEFAULT 0,
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    committed_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (run_id),
    UNIQUE KEY uk_run_steam (run_id, steam_id),
    KEY idx_steam (steam_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS item_idempotency (
    idempotency_key VARCHAR(96) NOT NULL,
    operation VARCHAR(32) NOT NULL DEFAULT '',
    result_json TEXT NOT NULL,
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (idempotency_key)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
