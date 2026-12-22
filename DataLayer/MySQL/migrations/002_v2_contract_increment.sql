-- V2 契约增量迁移（可重复执行）。
-- 覆盖：item_instance 增列 + 过期索引；突破/技能变体/赛季材料/拉黑/匹配限制/举报/证据 7 张新表。
-- 约束：不修改 DataLayer/MySQL/schema.sql，也不改动任何既有表的既有列。
-- 执行：mysql -u <user> -p endless_tower < 002_v2_contract_increment.sql

-- ---------- item_instance 增量列（存在则跳过） ----------
DROP PROCEDURE IF EXISTS et_add_column_if_missing;
DROP PROCEDURE IF EXISTS et_add_index_if_missing;

DELIMITER $$
CREATE PROCEDURE et_add_column_if_missing(IN p_table VARCHAR(64), IN p_column VARCHAR(64), IN p_definition VARCHAR(255))
BEGIN
    IF NOT EXISTS (
        SELECT 1 FROM information_schema.COLUMNS
        WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = p_table AND COLUMN_NAME = p_column
    ) THEN
        SET @et_ddl = CONCAT('ALTER TABLE `', p_table, '` ADD COLUMN `', p_column, '` ', p_definition);
        PREPARE et_stmt FROM @et_ddl;
        EXECUTE et_stmt;
        DEALLOCATE PREPARE et_stmt;
    END IF;
END$$

CREATE PROCEDURE et_add_index_if_missing(IN p_table VARCHAR(64), IN p_index VARCHAR(64), IN p_columns VARCHAR(255))
BEGIN
    IF NOT EXISTS (
        SELECT 1 FROM information_schema.STATISTICS
        WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = p_table AND INDEX_NAME = p_index
    ) THEN
        SET @et_ddl = CONCAT('ALTER TABLE `', p_table, '` ADD INDEX `', p_index, '` (', p_columns, ')');
        PREPARE et_stmt FROM @et_ddl;
        EXECUTE et_stmt;
        DEALLOCATE PREPARE et_stmt;
    END IF;
END$$
DELIMITER ;

-- container: 0=未指定 1=消耗品 2=仓库 3=材料（材料独立容器，不占 20/100 格）
CALL et_add_column_if_missing('item_instance', 'container', 'TINYINT UNSIGNED NOT NULL DEFAULT 0');
CALL et_add_column_if_missing('item_instance', 'season_id', 'VARCHAR(64) NOT NULL DEFAULT ''''');
CALL et_add_column_if_missing('item_instance', 'expires_at', 'BIGINT UNSIGNED NOT NULL DEFAULT 0');

CALL et_add_index_if_missing('item_instance', 'idx_expires_at', '`expires_at`');
CALL et_add_index_if_missing('item_instance', 'idx_steam_container', '`steam_id`, `container`');

DROP PROCEDURE IF EXISTS et_add_column_if_missing;
DROP PROCEDURE IF EXISTS et_add_index_if_missing;

-- ---------- V2 新增表 ----------

-- 8001 突破记录
CREATE TABLE IF NOT EXISTS player_breakthrough (
    steam_id BIGINT UNSIGNED NOT NULL,
    breakthrough_count INT UNSIGNED NOT NULL DEFAULT 0,
    base_level INT UNSIGNED NOT NULL DEFAULT 1,
    last_target_level INT UNSIGNED NOT NULL DEFAULT 0,
    idempotency_key VARCHAR(96) NOT NULL DEFAULT '',
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    updated_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (steam_id),
    UNIQUE KEY uk_breakthrough_idem (idempotency_key)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 8002 技能变体解锁
CREATE TABLE IF NOT EXISTS skill_variant_unlock (
    steam_id BIGINT UNSIGNED NOT NULL,
    skill_id INT UNSIGNED NOT NULL,
    variant_id INT UNSIGNED NOT NULL,
    unlocked_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (steam_id, skill_id, variant_id),
    KEY idx_skill (skill_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 8005 赛季材料发放（与 MAIL_EXPIRED 相互独立的 SEASON_MATERIAL_EXPIRED）
CREATE TABLE IF NOT EXISTS season_material_grant (
    grant_id BIGINT UNSIGNED AUTO_INCREMENT,
    steam_id BIGINT UNSIGNED NOT NULL,
    season_id VARCHAR(64) NOT NULL DEFAULT '',
    item_id INT UNSIGNED NOT NULL,
    count INT UNSIGNED NOT NULL DEFAULT 0,
    container TINYINT UNSIGNED NOT NULL DEFAULT 3,
    expires_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    expire_reason VARCHAR(32) NOT NULL DEFAULT 'SEASON_MATERIAL_EXPIRED',
    state TINYINT NOT NULL DEFAULT 0,
    idempotency_key VARCHAR(96) NOT NULL DEFAULT '',
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (grant_id),
    UNIQUE KEY uk_season_grant_idem (idempotency_key),
    KEY idx_steam_season (steam_id, season_id),
    KEY idx_expires_at (expires_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 8003 拉黑
CREATE TABLE IF NOT EXISTS player_blocklist (
    owner_steam_id BIGINT UNSIGNED NOT NULL,
    blocked_steam_id BIGINT UNSIGNED NOT NULL,
    reason VARCHAR(255) NOT NULL DEFAULT '',
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (owner_steam_id, blocked_steam_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 8003 匹配限制
CREATE TABLE IF NOT EXISTS matchmaking_restriction (
    restriction_id VARCHAR(64) NOT NULL,
    steam_id BIGINT UNSIGNED NOT NULL,
    reason_code INT UNSIGNED NOT NULL DEFAULT 0,
    start_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    end_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    matchmaking_banned TINYINT(1) NOT NULL DEFAULT 0,
    active TINYINT(1) NOT NULL DEFAULT 1,
    PRIMARY KEY (restriction_id),
    KEY idx_steam_active (steam_id, active),
    KEY idx_end_at (end_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 8008 举报单
CREATE TABLE IF NOT EXISTS report_ticket (
    ticket_id VARCHAR(64) NOT NULL,
    reporter_id BIGINT UNSIGNED NOT NULL,
    suspect_id BIGINT UNSIGNED NOT NULL,
    violation_type INT UNSIGNED NOT NULL DEFAULT 0,
    reason VARCHAR(512) NOT NULL DEFAULT '',
    run_id VARCHAR(64) NOT NULL DEFAULT '',
    status TINYINT NOT NULL DEFAULT 0,
    idempotency_key VARCHAR(96) NOT NULL DEFAULT '',
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    updated_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (ticket_id),
    UNIQUE KEY uk_report_idem (idempotency_key),
    KEY idx_reporter (reporter_id),
    KEY idx_suspect (suspect_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 8008 举报证据引用
CREATE TABLE IF NOT EXISTS report_evidence (
    evidence_id VARCHAR(64) NOT NULL,
    ticket_id VARCHAR(64) NOT NULL,
    evidence_type INT UNSIGNED NOT NULL DEFAULT 0,
    storage_uri VARCHAR(512) NOT NULL DEFAULT '',
    sha256 CHAR(64) NOT NULL DEFAULT '',
    captured_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (evidence_id),
    KEY idx_ticket (ticket_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
