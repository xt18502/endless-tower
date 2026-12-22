-- 8003 匹配域（可重复执行）。
-- 表：match_ticket（排队票据，跨 Run 保留）、match_found（匹配结果）。
-- 依赖：player_blocklist / matchmaking_restriction / tower_gate_unlock / player_tower_progress（002 与 schema.sql 已建）。
-- 执行：mysql -u <user> -p endless_tower < 005_matchmaking.sql

CREATE TABLE IF NOT EXISTS match_ticket (
    ticket_id VARCHAR(64) NOT NULL,
    steam_id BIGINT UNSIGNED NOT NULL,
    tower_id VARCHAR(64) NOT NULL DEFAULT '',
    tower_floor INT UNSIGNED NOT NULL DEFAULT 0,
    start_floor INT UNSIGNED NOT NULL DEFAULT 0,
    mode TINYINT UNSIGNED NOT NULL DEFAULT 0,
    party_id VARCHAR(64) NOT NULL DEFAULT '',
    party_size TINYINT UNSIGNED NOT NULL DEFAULT 1,
    power_score INT UNSIGNED NOT NULL DEFAULT 0,
    selected_tags VARCHAR(255) NOT NULL DEFAULT '',
    status TINYINT NOT NULL DEFAULT 0,
    match_id VARCHAR(64) NOT NULL DEFAULT '',
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    expires_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    cancelled_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (ticket_id),
    KEY idx_match_ticket_steam (steam_id, status),
    KEY idx_match_ticket_queue (tower_id, mode, party_size, status, created_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS match_found (
    match_id VARCHAR(64) NOT NULL,
    ticket_id VARCHAR(64) NOT NULL DEFAULT '',
    tower_id VARCHAR(64) NOT NULL DEFAULT '',
    tower_floor INT UNSIGNED NOT NULL DEFAULT 0,
    steam_ids VARCHAR(255) NOT NULL DEFAULT '',
    status TINYINT NOT NULL DEFAULT 0,
    run_id VARCHAR(64) NOT NULL DEFAULT '',
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    confirm_deadline BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (match_id),
    KEY idx_match_found_ticket (ticket_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
