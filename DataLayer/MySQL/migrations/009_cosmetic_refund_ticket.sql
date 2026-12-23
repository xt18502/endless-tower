-- 009：8006 ApplyRefund 按 (steam_id, external_ref) 唯一（可重复执行）
-- 背景：008 已合入，本迁移只做增量，不改 008 与 schema.sql。
-- 1) external_ref 允许 NULL：非退款动作写 NULL，避免唯一键把同一玩家的多次发放/撤销互相顶掉；
-- 2) 历史非退款动作的空串归一为 NULL；
-- 3) 唯一索引 uk_cosmetic_refund_ticket (steam_id, external_ref)：同一退款单号只能落一笔退款，
--    换 idempotency_key 也不能再撤第二笔。
-- 执行：mysql -u <user> -p endless_tower < 009_cosmetic_refund_ticket.sql

SET @dbname = DATABASE();
SET @tbl = 'cosmetic_grant';

-- 1) external_ref 改为可空（MODIFY 可重复执行）
ALTER TABLE cosmetic_grant MODIFY COLUMN external_ref VARCHAR(128) NULL DEFAULT NULL;

-- 2) 历史非退款动作的空串归一为 NULL（重复执行无副作用）
UPDATE cosmetic_grant SET external_ref = NULL
WHERE action <> 'refund' AND external_ref = '';

-- 3) 唯一索引（存在则跳过）
SET @idx = 'uk_cosmetic_refund_ticket';
SET @sql = IF(
    (SELECT COUNT(*) FROM information_schema.STATISTICS
     WHERE TABLE_SCHEMA = @dbname AND TABLE_NAME = @tbl AND INDEX_NAME = @idx) = 0,
    'ALTER TABLE cosmetic_grant ADD UNIQUE KEY uk_cosmetic_refund_ticket (steam_id, external_ref)',
    'DO 0');
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
