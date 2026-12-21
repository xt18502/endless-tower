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

-- ============================================================
-- V2 开放世界契约（追加段）
-- 原则：
--   1. 上面 13 张既有表逐字未改，本段只追加新表，不 ALTER、不 DROP；
--   2. 新增表时间统一为 epoch 毫秒，列名后缀 _time_ms；既有表保持秒级 *_time；
--   3. 服务间不建物理外键，引用完整性由所属服务保证；
--   4. 表归属见《开放世界服务边界与共享契约（V2）》。
-- 迁移：既有库请执行 migrations/002_open_world_contract.sql（与本段等价）。
-- ============================================================

CREATE TABLE IF NOT EXISTS schema_migration (
    version VARCHAR(32) NOT NULL PRIMARY KEY,
    description VARCHAR(255) NOT NULL DEFAULT '',
    applied_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- ------------------------------------------------------------
-- ItemService（8004）：道具模板 / 实例 / 背包 / 装备 / 钱包
-- ------------------------------------------------------------

CREATE TABLE IF NOT EXISTS item_template (
    item_id INT UNSIGNED NOT NULL PRIMARY KEY,
    code VARCHAR(64) NOT NULL,
    name VARCHAR(128) NOT NULL,
    category TINYINT UNSIGNED NOT NULL COMMENT '1消耗品 2材料 3装备 4塔之石 5技能碎片 6任务 7货币类',
    rarity TINYINT UNSIGNED NOT NULL DEFAULT 1,
    max_stack INT UNSIGNED NOT NULL DEFAULT 1,
    bind_type TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0不绑定 1拾取绑定 2装备绑定',
    tradable TINYINT(1) NOT NULL DEFAULT 0,
    equip_slot TINYINT UNSIGNED NOT NULL DEFAULT 0,
    required_level INT UNSIGNED NOT NULL DEFAULT 1,
    base_modifiers_json JSON DEFAULT NULL,
    description VARCHAR(512) NOT NULL DEFAULT '',
    icon VARCHAR(128) NOT NULL DEFAULT '',
    version INT UNSIGNED NOT NULL DEFAULT 1,
    is_active TINYINT(1) NOT NULL DEFAULT 1,
    UNIQUE KEY uk_item_code (code),
    INDEX idx_category_rarity (category, rarity),
    INDEX idx_active (is_active)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 物品实例：owner + location 四元组唯一，既防重复上架，也防复制。
CREATE TABLE IF NOT EXISTS item_instance (
    instance_uid CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL PRIMARY KEY,
    item_id INT UNSIGNED NOT NULL,
    owner_steam_id BIGINT UNSIGNED NOT NULL,
    quantity INT UNSIGNED NOT NULL DEFAULT 1,
    rarity TINYINT UNSIGNED NOT NULL DEFAULT 1,
    bind_state TINYINT UNSIGNED NOT NULL DEFAULT 0,
    location_type TINYINT UNSIGNED NOT NULL DEFAULT 1 COMMENT '见 ItemLocation',
    location_ref VARCHAR(64) CHARACTER SET ascii COLLATE ascii_bin NOT NULL DEFAULT '',
    location_slot INT UNSIGNED NOT NULL DEFAULT 0,
    item_level INT UNSIGNED NOT NULL DEFAULT 1,
    affix_json JSON DEFAULT NULL,
    source_type VARCHAR(32) NOT NULL DEFAULT '',
    source_id VARCHAR(64) NOT NULL DEFAULT '',
    create_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    version INT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_item_location (owner_steam_id, location_type, location_ref, location_slot),
    INDEX idx_owner_item (owner_steam_id, item_id, location_type),
    INDEX idx_owner_loc (owner_steam_id, location_type, location_slot),
    INDEX idx_item_id (item_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_inventory (
    steam_id BIGINT UNSIGNED NOT NULL PRIMARY KEY,
    bag_capacity SMALLINT UNSIGNED NOT NULL DEFAULT 60,
    version INT UNSIGNED NOT NULL DEFAULT 0,
    updated_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_wallet (
    steam_id BIGINT UNSIGNED NOT NULL PRIMARY KEY,
    gold BIGINT UNSIGNED NOT NULL DEFAULT 0,
    crystal BIGINT UNSIGNED NOT NULL DEFAULT 0,
    season_point BIGINT UNSIGNED NOT NULL DEFAULT 0,
    version INT UNSIGNED NOT NULL DEFAULT 0,
    updated_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 货币流水：只追加，不改余额；(op_id, steam_id, currency_type) 幂等。
CREATE TABLE IF NOT EXISTS wallet_transaction (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    op_id CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    steam_id BIGINT UNSIGNED NOT NULL,
    currency_type TINYINT UNSIGNED NOT NULL,
    delta BIGINT NOT NULL,
    balance_after BIGINT UNSIGNED NOT NULL DEFAULT 0,
    reason SMALLINT UNSIGNED NOT NULL DEFAULT 0,
    ref_id VARCHAR(64) NOT NULL DEFAULT '',
    create_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_op_steam_currency (op_id, steam_id, currency_type),
    INDEX idx_steam_time (steam_id, create_time_ms)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 跨服务写操作的幂等信封：先占位 PENDING，完成后回填结果。
CREATE TABLE IF NOT EXISTS asset_operation (
    op_id CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL PRIMARY KEY,
    steam_id BIGINT UNSIGNED NOT NULL,
    op_type SMALLINT UNSIGNED NOT NULL,
    status TINYINT UNSIGNED NOT NULL DEFAULT 1 COMMENT '1PENDING 2SUCCEEDED 3FAILED',
    request_hash CHAR(64) CHARACTER SET ascii COLLATE ascii_bin NOT NULL DEFAULT '',
    result_json JSON DEFAULT NULL,
    create_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    finish_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    INDEX idx_steam_time (steam_id, create_time_ms),
    INDEX idx_status (status)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 塔之石模板：item_template 的 1:1 扩展，归 ItemService 以保证发奖时能独立生成词条。
CREATE TABLE IF NOT EXISTS tower_stone_template (
    stone_template_id INT UNSIGNED NOT NULL PRIMARY KEY,
    item_id INT UNSIGNED NOT NULL,
    stone_type TINYINT UNSIGNED NOT NULL DEFAULT 1,
    talent_point_value INT UNSIGNED NOT NULL DEFAULT 0,
    affix_pool_id INT UNSIGNED NOT NULL DEFAULT 0,
    socket_restriction_json JSON DEFAULT NULL,
    version INT UNSIGNED NOT NULL DEFAULT 1,
    UNIQUE KEY uk_stone_item (item_id),
    INDEX idx_stone_type (stone_type)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS stone_affix_entry (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    pool_id INT UNSIGNED NOT NULL,
    affix_id VARCHAR(64) NOT NULL,
    weight INT UNSIGNED NOT NULL DEFAULT 100,
    value_min DECIMAL(12,4) NOT NULL DEFAULT 0,
    value_max DECIMAL(12,4) NOT NULL DEFAULT 0,
    rarity_min TINYINT UNSIGNED NOT NULL DEFAULT 1,
    rarity_max TINYINT UNSIGNED NOT NULL DEFAULT 5,
    UNIQUE KEY uk_pool_affix (pool_id, affix_id),
    INDEX idx_pool (pool_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- ------------------------------------------------------------
-- ItemService（8004）：掉落
-- ------------------------------------------------------------

CREATE TABLE IF NOT EXISTS drop_table (
    drop_table_id INT UNSIGNED NOT NULL PRIMARY KEY,
    code VARCHAR(64) NOT NULL,
    name VARCHAR(128) NOT NULL DEFAULT '',
    roll_mode TINYINT UNSIGNED NOT NULL DEFAULT 1 COMMENT '1独立 2不放回 3保底+随机',
    roll_count SMALLINT UNSIGNED NOT NULL DEFAULT 1,
    luck_bonus_bp INT UNSIGNED NOT NULL DEFAULT 0,
    version INT UNSIGNED NOT NULL DEFAULT 1,
    is_active TINYINT(1) NOT NULL DEFAULT 1,
    UNIQUE KEY uk_drop_code (code)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS drop_table_entry (
    entry_id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    drop_table_id INT UNSIGNED NOT NULL,
    item_id INT UNSIGNED NOT NULL,
    weight INT UNSIGNED NOT NULL DEFAULT 100,
    min_quantity INT UNSIGNED NOT NULL DEFAULT 1,
    max_quantity INT UNSIGNED NOT NULL DEFAULT 1,
    rarity_min TINYINT UNSIGNED NOT NULL DEFAULT 1,
    rarity_max TINYINT UNSIGNED NOT NULL DEFAULT 5,
    bind_type TINYINT UNSIGNED NOT NULL DEFAULT 0,
    is_guaranteed TINYINT(1) NOT NULL DEFAULT 0,
    pity_group VARCHAR(32) NOT NULL DEFAULT '',
    condition_json JSON DEFAULT NULL,
    UNIQUE KEY uk_drop_entry (drop_table_id, item_id, pity_group),
    INDEX idx_drop_table (drop_table_id),
    INDEX idx_item (item_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS drop_binding (
    binding_id INT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    source_type TINYINT UNSIGNED NOT NULL,
    source_id INT UNSIGNED NOT NULL,
    difficulty_min TINYINT UNSIGNED NOT NULL DEFAULT 0,
    difficulty_max TINYINT UNSIGNED NOT NULL DEFAULT 255,
    drop_table_id INT UNSIGNED NOT NULL,
    weight INT UNSIGNED NOT NULL DEFAULT 100,
    is_active TINYINT(1) NOT NULL DEFAULT 1,
    UNIQUE KEY uk_binding (source_type, source_id, difficulty_min, difficulty_max),
    INDEX idx_drop_table (drop_table_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_drop_pity (
    steam_id BIGINT UNSIGNED NOT NULL,
    pity_group VARCHAR(32) NOT NULL,
    counter INT UNSIGNED NOT NULL DEFAULT 0,
    last_drop_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    version INT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (steam_id, pity_group)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS drop_grant (
    grant_id CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL PRIMARY KEY,
    op_id CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    steam_id BIGINT UNSIGNED NOT NULL,
    source_type TINYINT UNSIGNED NOT NULL,
    source_id INT UNSIGNED NOT NULL DEFAULT 0,
    tower_instance_uid CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL DEFAULT '',
    stage SMALLINT UNSIGNED NOT NULL DEFAULT 0,
    difficulty TINYINT UNSIGNED NOT NULL DEFAULT 0,
    seed BIGINT UNSIGNED NOT NULL DEFAULT 0,
    status TINYINT UNSIGNED NOT NULL DEFAULT 1,
    create_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_op_id (op_id),
    INDEX idx_steam_time (steam_id, create_time_ms),
    INDEX idx_instance (tower_instance_uid)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS drop_grant_item (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    grant_id CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    item_instance_uid CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    item_id INT UNSIGNED NOT NULL,
    quantity INT UNSIGNED NOT NULL DEFAULT 1,
    rarity TINYINT UNSIGNED NOT NULL DEFAULT 1,
    INDEX idx_grant (grant_id),
    INDEX idx_instance (item_instance_uid)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- ------------------------------------------------------------
-- ItemService（8004）：合成
-- ------------------------------------------------------------

CREATE TABLE IF NOT EXISTS synthesis_recipe (
    recipe_id INT UNSIGNED NOT NULL PRIMARY KEY,
    code VARCHAR(64) NOT NULL,
    name VARCHAR(128) NOT NULL DEFAULT '',
    category TINYINT UNSIGNED NOT NULL DEFAULT 2,
    result_item_id INT UNSIGNED NOT NULL,
    result_quantity INT UNSIGNED NOT NULL DEFAULT 1,
    result_quality_rule_json JSON DEFAULT NULL,
    currency_type TINYINT UNSIGNED NOT NULL DEFAULT 0,
    currency_cost BIGINT UNSIGNED NOT NULL DEFAULT 0,
    required_level INT UNSIGNED NOT NULL DEFAULT 1,
    success_rate_bp INT UNSIGNED NOT NULL DEFAULT 10000,
    version INT UNSIGNED NOT NULL DEFAULT 1,
    is_active TINYINT(1) NOT NULL DEFAULT 1,
    UNIQUE KEY uk_recipe_code (code),
    INDEX idx_category (category)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS synthesis_recipe_material (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    recipe_id INT UNSIGNED NOT NULL,
    item_id INT UNSIGNED NOT NULL,
    quantity INT UNSIGNED NOT NULL DEFAULT 1,
    consume_on_fail TINYINT(1) NOT NULL DEFAULT 1,
    UNIQUE KEY uk_recipe_item (recipe_id, item_id),
    INDEX idx_recipe (recipe_id),
    INDEX idx_item (item_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS synthesis_record (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    op_id CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    steam_id BIGINT UNSIGNED NOT NULL,
    recipe_id INT UNSIGNED NOT NULL,
    craft_count INT UNSIGNED NOT NULL DEFAULT 1,
    success TINYINT(1) NOT NULL DEFAULT 1,
    result_json JSON DEFAULT NULL,
    create_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_op_id (op_id),
    INDEX idx_steam_time (steam_id, create_time_ms)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- ------------------------------------------------------------
-- WorldTowerService（8003）：世界 / 32 塔 / 实例
-- ------------------------------------------------------------

-- 自引用：zone_type=1 区域，2 开放世界分区，3 POI。
CREATE TABLE IF NOT EXISTS world_zone (
    zone_id SMALLINT UNSIGNED NOT NULL PRIMARY KEY,
    parent_id SMALLINT UNSIGNED NOT NULL DEFAULT 0,
    zone_type TINYINT UNSIGNED NOT NULL DEFAULT 1,
    code VARCHAR(64) NOT NULL,
    name VARCHAR(128) NOT NULL,
    level_min INT UNSIGNED NOT NULL DEFAULT 1,
    level_max INT UNSIGNED NOT NULL DEFAULT 1,
    max_players SMALLINT UNSIGNED NOT NULL DEFAULT 0,
    world_server_group VARCHAR(64) NOT NULL DEFAULT '',
    unlock_condition_json JSON DEFAULT NULL,
    version INT UNSIGNED NOT NULL DEFAULT 1,
    is_active TINYINT(1) NOT NULL DEFAULT 1,
    UNIQUE KEY uk_zone_code (code),
    INDEX idx_parent (parent_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS world_tower_placement (
    placement_id INT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    tower_id TINYINT UNSIGNED NOT NULL,
    zone_id SMALLINT UNSIGNED NOT NULL,
    pos_x DECIMAL(12,3) NOT NULL DEFAULT 0,
    pos_y DECIMAL(12,3) NOT NULL DEFAULT 0,
    pos_z DECIMAL(12,3) NOT NULL DEFAULT 0,
    radius DECIMAL(10,3) NOT NULL DEFAULT 0,
    entrance_id VARCHAR(64) NOT NULL DEFAULT '',
    is_active TINYINT(1) NOT NULL DEFAULT 1,
    UNIQUE KEY uk_tower (tower_id),
    INDEX idx_zone (zone_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS tower_definition (
    tower_id TINYINT UNSIGNED NOT NULL PRIMARY KEY COMMENT '1-32',
    code VARCHAR(32) NOT NULL,
    name VARCHAR(128) NOT NULL,
    zone_id SMALLINT UNSIGNED NOT NULL,
    theme TINYINT UNSIGNED NOT NULL DEFAULT 1,
    level_min INT UNSIGNED NOT NULL DEFAULT 1,
    level_max INT UNSIGNED NOT NULL DEFAULT 1,
    max_stage SMALLINT UNSIGNED NOT NULL DEFAULT 10,
    unlock_type TINYINT UNSIGNED NOT NULL DEFAULT 1 COMMENT '1默认 2前置塔 3等级 4道具',
    unlock_value INT UNSIGNED NOT NULL DEFAULT 0,
    unlock_config_json JSON DEFAULT NULL,
    stone_slots TINYINT UNSIGNED NOT NULL DEFAULT 3,
    talent_tree_id INT UNSIGNED NOT NULL DEFAULT 0,
    drop_profile_id INT UNSIGNED NOT NULL DEFAULT 0,
    difficulty_tiers_json JSON DEFAULT NULL,
    rule_config_json JSON DEFAULT NULL,
    version INT UNSIGNED NOT NULL DEFAULT 1,
    is_active TINYINT(1) NOT NULL DEFAULT 1,
    UNIQUE KEY uk_tower_code (code),
    INDEX idx_zone (zone_id),
    INDEX idx_active (is_active)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS tower_stage (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    tower_id TINYINT UNSIGNED NOT NULL,
    stage SMALLINT UNSIGNED NOT NULL,
    stage_type TINYINT UNSIGNED NOT NULL DEFAULT 1,
    difficulty TINYINT UNSIGNED NOT NULL DEFAULT 1,
    recommended_power INT UNSIGNED NOT NULL DEFAULT 0,
    boss_id INT UNSIGNED NOT NULL DEFAULT 0,
    drop_table_id INT UNSIGNED NOT NULL DEFAULT 0,
    clear_condition_json JSON DEFAULT NULL,
    config_json JSON DEFAULT NULL,
    is_active TINYINT(1) NOT NULL DEFAULT 1,
    UNIQUE KEY uk_tower_stage_diff (tower_id, stage, difficulty)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_world_unlock (
    steam_id BIGINT UNSIGNED NOT NULL,
    zone_id SMALLINT UNSIGNED NOT NULL,
    unlock_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    source_type TINYINT UNSIGNED NOT NULL DEFAULT 1,
    PRIMARY KEY (steam_id, zone_id),
    INDEX idx_zone (zone_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_tower_unlock (
    steam_id BIGINT UNSIGNED NOT NULL,
    tower_id TINYINT UNSIGNED NOT NULL,
    unlock_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    source_type TINYINT UNSIGNED NOT NULL DEFAULT 1,
    PRIMARY KEY (steam_id, tower_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_tower_clear (
    steam_id BIGINT UNSIGNED NOT NULL,
    tower_id TINYINT UNSIGNED NOT NULL,
    difficulty TINYINT UNSIGNED NOT NULL DEFAULT 1,
    highest_stage SMALLINT UNSIGNED NOT NULL DEFAULT 0,
    clear_count INT UNSIGNED NOT NULL DEFAULT 0,
    total_attempts INT UNSIGNED NOT NULL DEFAULT 0,
    best_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    first_clear_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    last_clear_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (steam_id, tower_id, difficulty),
    INDEX idx_tower_rank (tower_id, difficulty, highest_stage DESC, best_time_ms ASC)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS tower_instance (
    instance_uid CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL PRIMARY KEY,
    tower_id TINYINT UNSIGNED NOT NULL,
    owner_steam_id BIGINT UNSIGNED NOT NULL,
    party_id CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL DEFAULT '',
    mode TINYINT UNSIGNED NOT NULL DEFAULT 1,
    state TINYINT UNSIGNED NOT NULL DEFAULT 1 COMMENT '1CREATED 2ACTIVE 3CLEARED 4FAILED 5CLOSED 6EXPIRED',
    difficulty TINYINT UNSIGNED NOT NULL DEFAULT 1,
    seed BIGINT UNSIGNED NOT NULL DEFAULT 0,
    current_stage SMALLINT UNSIGNED NOT NULL DEFAULT 1,
    max_stage SMALLINT UNSIGNED NOT NULL DEFAULT 10,
    world_server_id INT UNSIGNED NOT NULL DEFAULT 0,
    world_server_endpoint VARCHAR(128) NOT NULL DEFAULT '',
    session_token_hash CHAR(64) CHARACTER SET ascii COLLATE ascii_bin NOT NULL DEFAULT '',
    create_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    start_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    expire_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    close_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    version INT UNSIGNED NOT NULL DEFAULT 0,
    INDEX idx_owner_state (owner_steam_id, state),
    INDEX idx_state_expire (state, expire_time_ms),
    INDEX idx_tower (tower_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS tower_instance_participant (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    instance_uid CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    steam_id BIGINT UNSIGNED NOT NULL,
    role TINYINT UNSIGNED NOT NULL DEFAULT 1,
    result TINYINT UNSIGNED NOT NULL DEFAULT 0,
    contribution INT UNSIGNED NOT NULL DEFAULT 0,
    join_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    leave_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_instance_steam (instance_uid, steam_id),
    INDEX idx_steam (steam_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS tower_instance_stage (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    instance_uid CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    stage SMALLINT UNSIGNED NOT NULL,
    state TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0LOCKED 1ACTIVE 2CLEARED 3FAILED',
    attempt_count SMALLINT UNSIGNED NOT NULL DEFAULT 0,
    combat_digest VARCHAR(64) NOT NULL DEFAULT '',
    start_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    clear_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_instance_stage (instance_uid, stage)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- ------------------------------------------------------------
-- WorldTowerService（8003）：塔天赋
-- ------------------------------------------------------------

CREATE TABLE IF NOT EXISTS tower_talent_tree (
    tree_id INT UNSIGNED NOT NULL PRIMARY KEY,
    tower_id TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0表示区域共享树',
    version INT UNSIGNED NOT NULL DEFAULT 1,
    is_active TINYINT(1) NOT NULL DEFAULT 1,
    INDEX idx_tower (tower_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS tower_talent_node (
    node_id INT UNSIGNED NOT NULL PRIMARY KEY,
    tree_id INT UNSIGNED NOT NULL,
    tier SMALLINT UNSIGNED NOT NULL DEFAULT 1,
    name VARCHAR(128) NOT NULL,
    node_type TINYINT UNSIGNED NOT NULL DEFAULT 1,
    max_rank TINYINT UNSIGNED NOT NULL DEFAULT 1,
    point_cost TINYINT UNSIGNED NOT NULL DEFAULT 1,
    prerequisite_json JSON DEFAULT NULL,
    required_stone_type TINYINT UNSIGNED NOT NULL DEFAULT 0,
    modifiers_json JSON DEFAULT NULL,
    description VARCHAR(512) NOT NULL DEFAULT '',
    pos_x SMALLINT NOT NULL DEFAULT 0,
    pos_y SMALLINT NOT NULL DEFAULT 0,
    INDEX idx_tree_tier (tree_id, tier)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_tower_talent (
    steam_id BIGINT UNSIGNED NOT NULL,
    tower_id TINYINT UNSIGNED NOT NULL,
    node_id INT UNSIGNED NOT NULL,
    rank TINYINT UNSIGNED NOT NULL DEFAULT 1,
    update_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (steam_id, tower_id, node_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS player_tower_talent_state (
    steam_id BIGINT UNSIGNED NOT NULL,
    tower_id TINYINT UNSIGNED NOT NULL,
    tree_id INT UNSIGNED NOT NULL DEFAULT 0,
    total_points INT UNSIGNED NOT NULL DEFAULT 0,
    spent_points INT UNSIGNED NOT NULL DEFAULT 0,
    respec_count INT UNSIGNED NOT NULL DEFAULT 0,
    version INT UNSIGNED NOT NULL DEFAULT 0,
    last_calc_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (steam_id, tower_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- ------------------------------------------------------------
-- Trading（8006）/ Season（8005）的 V2 侧表（不改既有表）
-- ------------------------------------------------------------

-- 新挂单与物品实例的关联；旧 trade_listings.item_id 继续保留给历史挂单。
CREATE TABLE IF NOT EXISTS trade_listing_asset (
    listing_id BIGINT UNSIGNED NOT NULL PRIMARY KEY,
    item_instance_uid CHAR(26) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    quantity INT UNSIGNED NOT NULL DEFAULT 1,
    escrow_state TINYINT UNSIGNED NOT NULL DEFAULT 1 COMMENT '1托管 2已结算 3已退回',
    create_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    update_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    INDEX idx_instance (item_instance_uid),
    INDEX idx_escrow (escrow_state)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS season_tower_score (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    season_id INT UNSIGNED NOT NULL,
    tower_id TINYINT UNSIGNED NOT NULL,
    steam_id BIGINT UNSIGNED NOT NULL,
    best_stage SMALLINT UNSIGNED NOT NULL DEFAULT 0,
    best_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    score BIGINT UNSIGNED NOT NULL DEFAULT 0,
    update_time_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
    UNIQUE KEY uk_season_tower_steam (season_id, tower_id, steam_id),
    INDEX idx_rank (season_id, tower_id, score DESC)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

INSERT IGNORE INTO schema_migration (version, description, applied_time_ms)
VALUES ('002_open_world_contract', 'V2 open world item/drop/synthesis/tower contracts', UNIX_TIMESTAMP() * 1000);