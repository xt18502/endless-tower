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

-- 空 run_id 统一存 NULL：唯一索引对 NULL 自动放行，非对局举报不参与同局去重。
-- 002 建表时 run_id 为 NOT NULL，这里幂等调整为可空，并把历史空串归一为 NULL。
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND COLUMN_NAME = 'run_id'
       AND IS_NULLABLE = 'NO') > 0,
    'ALTER TABLE report_ticket MODIFY COLUMN run_id VARCHAR(64) NULL DEFAULT NULL',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

UPDATE report_ticket SET run_id = NULL WHERE run_id = '';

-- 同局去重：同一 run 内同一举报人对同一被举报人只允许一张工单。
-- 用唯一索引作为并发兜底；服务层撞唯一键时会收敛到已有工单。
-- 旧版 006 建过非唯一索引 idx_report_run，存在则先删除，统一收敛到 uk_report_run。
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.STATISTICS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND INDEX_NAME = 'idx_report_run') > 0,
    'ALTER TABLE report_ticket DROP INDEX idx_report_run',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

SET @idx = 'uk_report_run';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.STATISTICS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND INDEX_NAME = @idx) = 0,
    'ALTER TABLE report_ticket ADD UNIQUE INDEX uk_report_run (run_id, reporter_id, suspect_id)',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
