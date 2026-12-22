-- 007：8008 管理面（可重复执行）
-- 1) admin_idempotency：管理面幂等记录，主键 (service_account, idempotency_key)
-- 2) report_ticket.report_id：管理面 proto report_id 对应的数字工单号

CREATE TABLE IF NOT EXISTS admin_idempotency (
    service_account VARCHAR(64) NOT NULL,
    idempotency_key VARCHAR(64) NOT NULL,
    rpc_name VARCHAR(64) NOT NULL DEFAULT '',
    request_hash CHAR(64) NOT NULL DEFAULT '',
    response_blob TEXT NOT NULL,
    created_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    expires_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    PRIMARY KEY (service_account, idempotency_key),
    KEY idx_expires (expires_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

SET @dbname = DATABASE();
SET @tbl = 'report_ticket';

SET @col = 'report_id';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND COLUMN_NAME = @col) = 0,
    'ALTER TABLE report_ticket ADD COLUMN report_id BIGINT UNSIGNED NULL DEFAULT NULL AFTER ticket_id',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

SET @idx = 'uk_report_numeric';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.STATISTICS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND INDEX_NAME = @idx) = 0,
    'ALTER TABLE report_ticket ADD UNIQUE INDEX uk_report_numeric (report_id)',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
