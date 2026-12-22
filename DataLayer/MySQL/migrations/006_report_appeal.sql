-- 006：8008 举报 / 申诉增量（可重复执行）
-- 仅补 report_ticket 的反馈时限、自动处罚、申诉字段，并给同局去重加索引；
-- 既有 report_ticket / report_evidence 结构不改。

SET @dbname = DATABASE();
SET @tbl = 'report_ticket';

SET @col = 'respond_deadline';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND COLUMN_NAME = @col) = 0,
    'ALTER TABLE report_ticket ADD COLUMN respond_deadline BIGINT UNSIGNED NOT NULL DEFAULT 0 AFTER updated_at',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

SET @col = 'punishment_type';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND COLUMN_NAME = @col) = 0,
    'ALTER TABLE report_ticket ADD COLUMN punishment_type TINYINT UNSIGNED NOT NULL DEFAULT 0 AFTER respond_deadline',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

SET @col = 'punishment_until';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND COLUMN_NAME = @col) = 0,
    'ALTER TABLE report_ticket ADD COLUMN punishment_until BIGINT UNSIGNED NOT NULL DEFAULT 0 AFTER punishment_type',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

SET @col = 'appeal_id';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND COLUMN_NAME = @col) = 0,
    'ALTER TABLE report_ticket ADD COLUMN appeal_id VARCHAR(96) NOT NULL DEFAULT '''' AFTER punishment_until',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

SET @col = 'appeal_reason';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND COLUMN_NAME = @col) = 0,
    'ALTER TABLE report_ticket ADD COLUMN appeal_reason VARCHAR(512) NOT NULL DEFAULT '''' AFTER appeal_id',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

SET @col = 'appeal_status';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND COLUMN_NAME = @col) = 0,
    'ALTER TABLE report_ticket ADD COLUMN appeal_status TINYINT UNSIGNED NOT NULL DEFAULT 0 AFTER appeal_reason',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

SET @col = 'appealed_at';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND COLUMN_NAME = @col) = 0,
    'ALTER TABLE report_ticket ADD COLUMN appealed_at BIGINT UNSIGNED NOT NULL DEFAULT 0 AFTER appeal_status',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

SET @idx = 'idx_report_run';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.STATISTICS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND INDEX_NAME = @idx) = 0,
    'ALTER TABLE report_ticket ADD INDEX idx_report_run (reporter_id, run_id, suspect_id)',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
