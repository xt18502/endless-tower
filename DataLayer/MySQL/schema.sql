CREATE DATABASE IF NOT EXISTS endless_tower CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
USE endless_tower;

CREATE TABLE IF NOT EXISTS player_character (
    steam_id BIGINT UNSIGNED PRIMARY KEY,
    base_level INT UNSIGNED NOT NULL DEFAULT 1,
    season_level INT UNSIGNED NOT NULL DEFAULT 0,
    available_points INT UNSIGNED NOT NULL DEFAULT 0,
    strength INT UNSIGNED NOT NULL DEFAULT 0,
    agility INT UNSIGNED NOT NULL DEFAULT 0,
    intelligence INT UNSIGNED NOT NULL DEFAULT 0,
    constitution INT UNSIGNED NOT NULL DEFAULT 0,
    total_attribute_points INT UNSIGNED NOT NULL DEFAULT 0,
    last_update_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    INDEX idx_base_level (base_level),
    INDEX idx_season_level (season_level)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_skills (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    steam_id BIGINT UNSIGNED NOT NULL,
    skill_id INT UNSIGNED NOT NULL,
    level INT UNSIGNED NOT NULL DEFAULT 1,
    proficiency INT UNSIGNED NOT NULL DEFAULT 0,
    is_equipped TINYINT(1) NOT NULL DEFAULT 0,
    slot_index INT UNSIGNED NOT NULL DEFAULT 0,
    unlock_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_steam_skill (steam_id, skill_id),
    INDEX idx_steam_id (steam_id),
    INDEX idx_skill_id (skill_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_proficiency (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    steam_id BIGINT UNSIGNED NOT NULL,
    skill_id INT UNSIGNED NOT NULL,
    proficiency_level INT UNSIGNED NOT NULL DEFAULT 1,
    current_exp INT UNSIGNED NOT NULL DEFAULT 0,
    mastery_unlocked TINYINT(1) NOT NULL DEFAULT 0,
    last_update_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_steam_skill (steam_id, skill_id),
    INDEX idx_steam_id (steam_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_tower_progress (
    steam_id BIGINT UNSIGNED PRIMARY KEY,
    current_floor INT UNSIGNED NOT NULL DEFAULT 1,
    highest_floor INT UNSIGNED NOT NULL DEFAULT 0,
    total_play_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    total_defeats INT UNSIGNED NOT NULL DEFAULT 0,
    last_save_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    in_progress TINYINT(1) NOT NULL DEFAULT 0,
    INDEX idx_highest_floor (highest_floor)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_resonance (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    steam_id BIGINT UNSIGNED NOT NULL,
    resonance_id INT UNSIGNED NOT NULL,
    unlocked TINYINT(1) NOT NULL DEFAULT 0,
    unlock_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_steam_resonance (steam_id, resonance_id),
    INDEX idx_steam_id (steam_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS season_tasks (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    steam_id BIGINT UNSIGNED NOT NULL,
    season_id INT UNSIGNED NOT NULL,
    task_id INT UNSIGNED NOT NULL,
    task_name VARCHAR(255) NOT NULL,
    task_type INT UNSIGNED NOT NULL,
    target_value INT UNSIGNED NOT NULL DEFAULT 0,
    progress INT UNSIGNED NOT NULL DEFAULT 0,
    completed TINYINT(1) NOT NULL DEFAULT 0,
    reward_id INT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_steam_task (steam_id, season_id, task_id),
    INDEX idx_steam_season (steam_id, season_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS trade_listings (
    listing_id BIGINT UNSIGNED PRIMARY KEY,
    seller_id BIGINT UNSIGNED NOT NULL,
    item_id INT UNSIGNED NOT NULL,
    price INT UNSIGNED NOT NULL,
    create_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    expire_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    status TINYINT UNSIGNED NOT NULL DEFAULT 0,
    INDEX idx_seller (seller_id),
    INDEX idx_status (status),
    INDEX idx_expire_time (expire_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS trade_history (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    listing_id BIGINT UNSIGNED NOT NULL,
    seller_id BIGINT UNSIGNED NOT NULL,
    buyer_id BIGINT UNSIGNED NOT NULL,
    item_id INT UNSIGNED NOT NULL,
    price INT UNSIGNED NOT NULL,
    trade_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    tax INT UNSIGNED NOT NULL DEFAULT 0,
    INDEX idx_seller (seller_id),
    INDEX idx_buyer (buyer_id),
    INDEX idx_trade_time (trade_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_achievements (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    steam_id BIGINT UNSIGNED NOT NULL,
    achievement_id VARCHAR(64) NOT NULL,
    unlocked TINYINT(1) NOT NULL DEFAULT 0,
    unlock_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_steam_achievement (steam_id, achievement_id),
    INDEX idx_steam_id (steam_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS steam_leaderboards (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    steam_id BIGINT UNSIGNED NOT NULL,
    leaderboard_name VARCHAR(64) NOT NULL,
    score INT NOT NULL DEFAULT 0,
    update_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_steam_leaderboard (steam_id, leaderboard_name),
    INDEX idx_leaderboard_score (leaderboard_name, score DESC)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_cloud_saves (
    steam_id BIGINT UNSIGNED PRIMARY KEY,
    save_data LONGTEXT NOT NULL,
    update_time BIGINT UNSIGNED NOT NULL DEFAULT 0
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_anti_cheat_status (
    steam_id BIGINT UNSIGNED PRIMARY KEY,
    is_suspicious TINYINT(1) NOT NULL DEFAULT 0,
    violation_count INT UNSIGNED NOT NULL DEFAULT 0,
    last_check_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    banned TINYINT(1) NOT NULL DEFAULT 0,
    ban_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    ban_reason VARCHAR(255) NOT NULL DEFAULT '',
    INDEX idx_suspicious (is_suspicious),
    INDEX idx_banned (banned)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS violation_records (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    steam_id BIGINT UNSIGNED NOT NULL,
    violation_type TINYINT UNSIGNED NOT NULL,
    severity INT UNSIGNED NOT NULL DEFAULT 1,
    evidence TEXT NOT NULL,
    report_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    confirmed TINYINT(1) NOT NULL DEFAULT 0,
    confirm_time BIGINT UNSIGNED NOT NULL DEFAULT 0,
    INDEX idx_steam_id (steam_id),
    INDEX idx_violation_type (violation_type),
    INDEX idx_report_time (report_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;