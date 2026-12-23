-- 012：8006 steam_item_id 补发补偿（可重复执行，增量于 001–011）
-- 背景：早期发放的 steam_item_id=0，接入 Steamworks 后需要补发并回填（清单 §8-3）。
-- 1) cosmetic_inventory 增加补发状态列：尝试次数 / 最近尝试时间 / 最近失败原因（可查）；
-- 2) 增加补发扫描索引 (state, steam_item_id, steam_id, grant_id)。
-- 执行：mysql -u <user> -p endless_tower < 012_cosmetic_steam_backfill.sql

SET @dbname = DATABASE();
SET @tbl = 'cosmetic_inventory';

SET @col = 'backfill_attempts';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND COLUMN_NAME = @col) = 0,
    'ALTER TABLE cosmetic_inventory ADD COLUMN backfill_attempts INT UNSIGNED NOT NULL DEFAULT 0 AFTER last_synced_at',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

SET @col = 'last_backfill_at';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND COLUMN_NAME = @col) = 0,
    'ALTER TABLE cosmetic_inventory ADD COLUMN last_backfill_at BIGINT UNSIGNED NOT NULL DEFAULT 0 AFTER backfill_attempts',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

SET @col = 'last_backfill_error';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND COLUMN_NAME = @col) = 0,
    'ALTER TABLE cosmetic_inventory ADD COLUMN last_backfill_error VARCHAR(255) NOT NULL DEFAULT '''' AFTER last_backfill_at',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

SET @idx = 'idx_cosmetic_backfill_pending';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.STATISTICS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND INDEX_NAME = @idx) = 0,
    'ALTER TABLE cosmetic_inventory ADD INDEX idx_cosmetic_backfill_pending (state, steam_item_id, steam_id, grant_id)',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
