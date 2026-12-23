-- 008：8006 CosmeticService 外观库存镜像（可重复执行）
-- 覆盖：cosmetic_inventory（库存镜像）/ cosmetic_grant（发放·撤销·退款审计与幂等）/
--       market_reconciliation（市场归属对账，只记变化后的持有人）。
-- 边界：外观目录来自 Config/cosmetic_catalog.json，不落库；外观不写 item_instance（道具归 8004）。
-- 执行：mysql -u <user> -p endless_tower < 008_cosmetic_service.sql

-- 库存镜像：每笔发放一行，grant_id 由发放幂等键派生；state 1=OWNED 2=REVOKED
CREATE TABLE IF NOT EXISTS cosmetic_inventory (
    steam_id BIGINT UNSIGNED NOT NULL,
    grant_id VARCHAR(64) NOT NULL,
    cosmetic_id VARCHAR(64) NOT NULL,
    steam_item_id BIGINT UNSIGNED NOT NULL DEFAULT 0,
    state TINYINT UNSIGNED NOT NULL DEFAULT 1,
    acquired_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    updated_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    last_synced_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (steam_id, grant_id),
    KEY idx_cosmetic_inventory_item (steam_id, steam_item_id),
    KEY idx_cosmetic_inventory_state (steam_id, state)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 写接口审计 + 幂等：idempotency_key 唯一，重放读回首次结果（action=grant/revoke/refund）
CREATE TABLE IF NOT EXISTS cosmetic_grant (
    idempotency_key VARCHAR(96) NOT NULL,
    action VARCHAR(16) NOT NULL,
    grant_id VARCHAR(64) NOT NULL,
    steam_id BIGINT UNSIGNED NOT NULL,
    cosmetic_id VARCHAR(64) NOT NULL DEFAULT '',
    run_id VARCHAR(64) NOT NULL DEFAULT '',
    drop_uid VARCHAR(96) NOT NULL DEFAULT '',
    steam_item_id BIGINT UNSIGNED NOT NULL DEFAULT 0,
    state TINYINT UNSIGNED NOT NULL DEFAULT 0,
    reason VARCHAR(255) NOT NULL DEFAULT '',
    external_ref VARCHAR(128) NOT NULL DEFAULT '',
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (idempotency_key),
    KEY idx_cosmetic_grant_grant (grant_id),
    KEY idx_cosmetic_grant_steam (steam_id, created_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 市场归属对账：同 (steam_id, steam_item_id, changed_at) 只记一次；不记录买卖双方，不定价
CREATE TABLE IF NOT EXISTS market_reconciliation (
    steam_id BIGINT UNSIGNED NOT NULL,
    steam_item_id BIGINT UNSIGNED NOT NULL,
    changed_at BIGINT UNSIGNED NOT NULL,
    cosmetic_id VARCHAR(64) NOT NULL DEFAULT '',
    owner_steam_id BIGINT UNSIGNED NOT NULL DEFAULT 0,
    window_start BIGINT UNSIGNED NOT NULL DEFAULT 0,
    window_end BIGINT UNSIGNED NOT NULL DEFAULT 0,
    recorded_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (steam_id, steam_item_id, changed_at),
    KEY idx_market_changed_at (changed_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
