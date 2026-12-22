-- V2 契约增量 3：邮件与塔门（可重复执行）。
-- 覆盖：item_mail、mail_attachment、tower_gate_unlock 三张表。
-- 约束：不修改 DataLayer/MySQL/schema.sql，也不改动既有表结构。
-- 执行：mysql -u <user> -p endless_tower < 003_item_mail_tower_gate.sql

-- 邮件主体。expires_at 为 30 天过期时间，与 SEASON_MATERIAL_EXPIRED 相互独立，不折算。
CREATE TABLE IF NOT EXISTS item_mail (
    mail_id VARCHAR(64) NOT NULL,
    steam_id BIGINT UNSIGNED NOT NULL,
    sender VARCHAR(64) NOT NULL DEFAULT '',
    title VARCHAR(128) NOT NULL DEFAULT '',
    body VARCHAR(1024) NOT NULL DEFAULT '',
    mail_type TINYINT UNSIGNED NOT NULL DEFAULT 0,
    claimed TINYINT(1) NOT NULL DEFAULT 0,
    revoked TINYINT(1) NOT NULL DEFAULT 0,
    idempotency_key VARCHAR(96) NOT NULL DEFAULT '',
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    expires_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    claimed_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (mail_id),
    KEY idx_mail_steam_created (steam_id, created_at),
    KEY idx_mail_expires_at (expires_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 邮件附件。granted_instance_id 记录领取后生成的实例，便于幂等与流水追溯。
CREATE TABLE IF NOT EXISTS mail_attachment (
    attachment_id VARCHAR(64) NOT NULL,
    mail_id VARCHAR(64) NOT NULL,
    item_id INT UNSIGNED NOT NULL DEFAULT 0,
    count INT UNSIGNED NOT NULL DEFAULT 0,
    bound TINYINT(1) NOT NULL DEFAULT 0,
    container TINYINT UNSIGNED NOT NULL DEFAULT 1,
    season_id VARCHAR(64) NOT NULL DEFAULT '',
    expires_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    granted_instance_id VARCHAR(64) NOT NULL DEFAULT '',
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (attachment_id),
    KEY idx_attachment_mail (mail_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 塔门解锁。碎片唯一键 (steam_id, tower_id, gate_id)。
CREATE TABLE IF NOT EXISTS tower_gate_unlock (
    steam_id BIGINT UNSIGNED NOT NULL,
    tower_id VARCHAR(64) NOT NULL,
    gate_id INT UNSIGNED NOT NULL,
    current_fragments INT UNSIGNED NOT NULL DEFAULT 0,
    required_fragments INT UNSIGNED NOT NULL DEFAULT 0,
    unlocked TINYINT(1) NOT NULL DEFAULT 0,
    unlocked_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    updated_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (steam_id, tower_id, gate_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
