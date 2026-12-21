-- ============================================================
-- 003_seed_open_world.sql
-- V2 开放世界最小可运行种子数据：
--   * 4 个区域 + 4 个开放世界分区
--   * 32 座塔、32 个塔实例入口、每塔 10 个关卡
--   * 基础道具/塔之石/掉落表/合成配方
--   * 4 棵区域共享天赋树（每棵 7 个节点）
--
-- 特性：INSERT IGNORE，可重复执行，不覆盖运营已改过的数据。
-- 执行：mysql -u root -p < 003_seed_open_world.sql
-- 注意：塔名、数值为占位基线，正式内容由策划配置表覆盖。
-- ============================================================

USE endless_tower;

-- ------------------------------------------------------------
-- 1. 区域与开放世界分区
-- ------------------------------------------------------------
INSERT IGNORE INTO world_zone
(zone_id, parent_id, zone_type, code, name, level_min, level_max, max_players, world_server_group, unlock_condition_json, version, is_active)
VALUES
(1,   0, 1, 'REGION_01', '晨曦原野', 1,  25,  200, 'world-cn-01', NULL, 1, 1),
(2,   0, 1, 'REGION_02', '灰烬峡谷', 26, 50,  200, 'world-cn-01', JSON_OBJECT('clear_tower_id', 8),  1, 1),
(3,   0, 1, 'REGION_03', '苍穹回廊', 51, 75,  200, 'world-cn-02', JSON_OBJECT('clear_tower_id', 16), 1, 1),
(4,   0, 1, 'REGION_04', '星陨深渊', 76, 100, 200, 'world-cn-02', JSON_OBJECT('clear_tower_id', 24), 1, 1),
(101, 1, 2, 'ZONE_01_01', '晨曦原野·塔群', 1,  25,  100, 'world-cn-01', NULL, 1, 1),
(102, 2, 2, 'ZONE_02_01', '灰烬峡谷·塔群', 26, 50,  100, 'world-cn-01', NULL, 1, 1),
(103, 3, 2, 'ZONE_03_01', '苍穹回廊·塔群', 51, 75,  100, 'world-cn-02', NULL, 1, 1),
(104, 4, 2, 'ZONE_04_01', '星陨深渊·塔群', 76, 100, 100, 'world-cn-02', NULL, 1, 1);

-- ------------------------------------------------------------
-- 2. 基础道具模板
-- ------------------------------------------------------------
INSERT IGNORE INTO item_template
(item_id, code, name, category, rarity, max_stack, bind_type, tradable, equip_slot, required_level, base_modifiers_json, description, icon, version, is_active)
VALUES
(1001, 'MAT_TOWER_SHARD',  '塔之碎片',       2, 1, 999, 0, 1, 0, 1, NULL, '塔内常见的强化材料。', 'icon_mat_shard', 1, 1),
(1002, 'MAT_STONE_DUST',   '石屑',           2, 1, 999, 0, 1, 0, 1, NULL, '塔之石打磨后的粉末。', 'icon_mat_dust', 1, 1),
(1003, 'MAT_TEMPERED_CORE','淬炼心核',       2, 2, 999, 0, 1, 0, 1, NULL, 'BOSS 层掉落的稀有材料。', 'icon_mat_core', 1, 1),
(2001, 'EQ_TOWER_GUARD',   '塔卫胸甲',       3, 2, 1,   2, 1, 2, 1,
       JSON_ARRAY(JSON_OBJECT('attr_id','defense','modifier_type',1,'value',12)),
       '守卫塔门的基础胸甲。', 'icon_eq_chest', 1, 1),
(3001, 'STONE_ATTACK_01',  '锋锐之石',       4, 2, 1,   1, 1, 0, 1, NULL, '镶嵌后提升攻击类天赋点。', 'icon_stone_atk', 1, 1),
(3002, 'STONE_DEFENSE_01', '磐固之石',       4, 2, 1,   1, 1, 0, 1, NULL, '镶嵌后提升防御类天赋点。', 'icon_stone_def', 1, 1),
(3003, 'STONE_UTILITY_01', '疾风之石',       4, 2, 1,   1, 1, 0, 1, NULL, '镶嵌后提升辅助类天赋点。', 'icon_stone_util', 1, 1),
(4001, 'FRAG_SKILL_COMMON','技能碎片·通用',  5, 1, 999, 0, 1, 0, 1, NULL, '用于合成基础技能。', 'icon_frag_skill', 1, 1),
(5001, 'CONSUME_REVIVE',   '复活币',         1, 1, 99,  1, 1, 0, 1, NULL, '塔内复活消耗品。', 'icon_consume_revive', 1, 1);

-- ------------------------------------------------------------
-- 3. 32 座塔
-- ------------------------------------------------------------
INSERT IGNORE INTO tower_definition
(tower_id, code, name, zone_id, theme, level_min, level_max, max_stage, unlock_type, unlock_value,
 stone_slots, talent_tree_id, drop_profile_id, difficulty_tiers_json, version, is_active)
VALUES
(1,  'TOWER_01', '晨光之塔', 101, 1, 1,  25,  10, 1, 0,  3, 101, 1,  NULL, 1, 1),
(2,  'TOWER_02', '岩心之塔', 101, 1, 1,  25,  10, 2, 1,  3, 101, 2,  NULL, 1, 1),
(3,  'TOWER_03', '风语之塔', 101, 1, 1,  25,  10, 2, 2,  3, 101, 3,  NULL, 1, 1),
(4,  'TOWER_04', '溪流之塔', 101, 1, 1,  25,  10, 2, 3,  3, 101, 4,  NULL, 1, 1),
(5,  'TOWER_05', '苔庭之塔', 101, 1, 1,  25,  10, 2, 4,  3, 101, 5,  NULL, 1, 1),
(6,  'TOWER_06', '蜂巢之塔', 101, 1, 1,  25,  10, 2, 5,  3, 101, 6,  NULL, 1, 1),
(7,  'TOWER_07', '断崖之塔', 101, 1, 1,  25,  10, 2, 6,  3, 101, 7,  NULL, 1, 1),
(8,  'TOWER_08', '守望之塔', 101, 1, 1,  25,  10, 2, 7,  3, 101, 8,  NULL, 1, 1),
(9,  'TOWER_09', '灰烬之塔', 102, 2, 26, 50,  10, 2, 8,  4, 102, 9,  NULL, 1, 1),
(10, 'TOWER_10', '熔渣之塔', 102, 2, 26, 50,  10, 2, 9,  4, 102, 10, NULL, 1, 1),
(11, 'TOWER_11', '铁砧之塔', 102, 2, 26, 50,  10, 2, 10, 4, 102, 11, NULL, 1, 1),
(12, 'TOWER_12', '焦土之塔', 102, 2, 26, 50,  10, 2, 11, 4, 102, 12, NULL, 1, 1),
(13, 'TOWER_13', '烟囱之塔', 102, 2, 26, 50,  10, 2, 12, 4, 102, 13, NULL, 1, 1),
(14, 'TOWER_14', '熔炉之塔', 102, 2, 26, 50,  10, 2, 13, 4, 102, 14, NULL, 1, 1),
(15, 'TOWER_15', '黑曜之塔', 102, 2, 26, 50,  10, 2, 14, 4, 102, 15, NULL, 1, 1),
(16, 'TOWER_16', '火种之塔', 102, 2, 26, 50,  10, 2, 15, 4, 102, 16, NULL, 1, 1),
(17, 'TOWER_17', '云阶之塔', 103, 3, 51, 75,  10, 2, 16, 5, 103, 17, NULL, 1, 1),
(18, 'TOWER_18', '星桥之塔', 103, 3, 51, 75,  10, 2, 17, 5, 103, 18, NULL, 1, 1),
(19, 'TOWER_19', '雷池之塔', 103, 3, 51, 75,  10, 2, 18, 5, 103, 19, NULL, 1, 1),
(20, 'TOWER_20', '风眼之塔', 103, 3, 51, 75,  10, 2, 19, 5, 103, 20, NULL, 1, 1),
(21, 'TOWER_21', '浮岛之塔', 103, 3, 51, 75,  10, 2, 20, 5, 103, 21, NULL, 1, 1),
(22, 'TOWER_22', '虹光之塔', 103, 3, 51, 75,  10, 2, 21, 5, 103, 22, NULL, 1, 1),
(23, 'TOWER_23', '苍穹之塔', 103, 3, 51, 75,  10, 2, 22, 5, 103, 23, NULL, 1, 1),
(24, 'TOWER_24', '天穹之塔', 103, 3, 51, 75,  10, 2, 23, 5, 103, 24, NULL, 1, 1),
(25, 'TOWER_25', '深渊之塔', 104, 4, 76, 100, 10, 2, 24, 6, 104, 25, NULL, 1, 1),
(26, 'TOWER_26', '虚空之塔', 104, 4, 76, 100, 10, 2, 25, 6, 104, 26, NULL, 1, 1),
(27, 'TOWER_27', '星陨之塔', 104, 4, 76, 100, 10, 2, 26, 6, 104, 27, NULL, 1, 1),
(28, 'TOWER_28', '永夜之塔', 104, 4, 76, 100, 10, 2, 27, 6, 104, 28, NULL, 1, 1),
(29, 'TOWER_29', '骸骨之塔', 104, 4, 76, 100, 10, 2, 28, 6, 104, 29, NULL, 1, 1),
(30, 'TOWER_30', '低语之塔', 104, 4, 76, 100, 10, 2, 29, 6, 104, 30, NULL, 1, 1),
(31, 'TOWER_31', '终焉之塔', 104, 4, 76, 100, 10, 2, 30, 6, 104, 31, NULL, 1, 1),
(32, 'TOWER_32', '无尽之塔', 104, 4, 76, 100, 10, 2, 31, 6, 104, 32, NULL, 1, 1);

-- 难度档与规则配置（仅填充 NULL，便于运营后续覆盖）。
UPDATE tower_definition
SET difficulty_tiers_json = JSON_ARRAY(
    JSON_OBJECT('difficulty', 1, 'name', '普通', 'power_bp', 10000),
    JSON_OBJECT('difficulty', 2, 'name', '困难', 'power_bp', 15000),
    JSON_OBJECT('difficulty', 3, 'name', '噩梦', 'power_bp', 22000))
WHERE difficulty_tiers_json IS NULL;

UPDATE tower_definition
SET rule_config_json = CASE zone_id
    WHEN 101 THEN JSON_OBJECT('talent_point_per_stage', 1, 'slot_unlock_stages', JSON_ARRAY(1, 3, 5))
    WHEN 102 THEN JSON_OBJECT('talent_point_per_stage', 1, 'slot_unlock_stages', JSON_ARRAY(1, 3, 5, 7))
    WHEN 103 THEN JSON_OBJECT('talent_point_per_stage', 1, 'slot_unlock_stages', JSON_ARRAY(1, 3, 5, 7, 9))
    WHEN 104 THEN JSON_OBJECT('talent_point_per_stage', 1, 'slot_unlock_stages', JSON_ARRAY(1, 2, 4, 6, 8, 10))
    ELSE rule_config_json
END
WHERE rule_config_json IS NULL;

-- 塔在世界中的摆放：每区域 8 座，网格排列，坐标单位为米。
INSERT IGNORE INTO world_tower_placement
(tower_id, zone_id, pos_x, pos_y, pos_z, radius, entrance_id, is_active)
SELECT tower_id,
       zone_id,
       ((tower_id - 1) % 8) * 2000.0,
       0.0,
       ((tower_id - 1) DIV 8) * 2000.0,
       300.0,
       CONCAT('ENTRANCE_', LPAD(tower_id, 2, '0')),
       1
FROM tower_definition;

-- 每塔 10 层：5 层精英、10 层 BOSS，其余普通。
INSERT IGNORE INTO tower_stage
(tower_id, stage, stage_type, difficulty, recommended_power, boss_id, drop_table_id, is_active)
SELECT t.tower_id,
       s.n,
       CASE WHEN s.n = 10 THEN 3 WHEN s.n % 5 = 0 THEN 2 ELSE 1 END,
       1,
       1000 + t.tower_id * 100 + s.n * 50,
       CASE WHEN s.n = 10 THEN t.tower_id * 100 + 10 ELSE 0 END,
       t.tower_id,
       1
FROM tower_definition t
CROSS JOIN (
    SELECT 1 AS n UNION ALL SELECT 2 UNION ALL SELECT 3 UNION ALL SELECT 4 UNION ALL SELECT 5
    UNION ALL SELECT 6 UNION ALL SELECT 7 UNION ALL SELECT 8 UNION ALL SELECT 9 UNION ALL SELECT 10
) s;

-- ------------------------------------------------------------
-- 4. 掉落表：每塔一张，5 条基础掉落
-- ------------------------------------------------------------
INSERT IGNORE INTO drop_table
(drop_table_id, code, name, roll_mode, roll_count, luck_bonus_bp, version, is_active)
SELECT tower_id,
       CONCAT('DROP_TOWER_', LPAD(tower_id, 2, '0')),
       CONCAT(name, '掉落'),
       1,
       3,
       0,
       1,
       1
FROM tower_definition;

INSERT IGNORE INTO drop_table_entry
(drop_table_id, item_id, weight, min_quantity, max_quantity, rarity_min, rarity_max, bind_type, is_guaranteed, pity_group)
SELECT t.tower_id, e.item_id, e.weight, e.min_quantity, e.max_quantity,
       e.rarity_min, e.rarity_max, e.bind_type, e.is_guaranteed, e.pity_group
FROM tower_definition t
CROSS JOIN (
    SELECT 1001 AS item_id, 1000 AS weight, 1 AS min_quantity, 3 AS max_quantity,
           1 AS rarity_min, 1 AS rarity_max, 0 AS bind_type, 0 AS is_guaranteed, '' AS pity_group
    UNION ALL SELECT 1003, 120, 1, 1, 2, 3, 0, 0, ''
    UNION ALL SELECT 3001,  60, 1, 1, 2, 4, 1, 0, 'STONE_ATTACK'
    UNION ALL SELECT 3002,  60, 1, 1, 2, 4, 1, 0, 'STONE_DEFENSE'
    UNION ALL SELECT 3003,  60, 1, 1, 2, 4, 1, 0, 'STONE_UTILITY'
    UNION ALL SELECT 2001,  20, 1, 1, 4, 4, 1, 0, ''
) e;

-- 世界怪物掉落示例（source_type=4 MONSTER，source_id=1）。
INSERT IGNORE INTO drop_binding
(source_type, source_id, difficulty_min, difficulty_max, drop_table_id, weight, is_active)
VALUES (4, 1, 0, 255, 1, 100, 1);

-- ------------------------------------------------------------
-- 5. 塔之石模板与词条池
-- ------------------------------------------------------------
INSERT IGNORE INTO tower_stone_template
(stone_template_id, item_id, stone_type, talent_point_value, affix_pool_id, socket_restriction_json, version)
VALUES
(1, 3001, 1, 1, 1, JSON_OBJECT('allow_tower_theme', JSON_ARRAY(1,2,3,4)), 1),
(2, 3002, 2, 1, 2, JSON_OBJECT('allow_tower_theme', JSON_ARRAY(1,2,3,4)), 1),
(3, 3003, 3, 1, 3, JSON_OBJECT('allow_tower_theme', JSON_ARRAY(1,2,3,4)), 1);

INSERT IGNORE INTO stone_affix_entry
(pool_id, affix_id, weight, value_min, value_max, rarity_min, rarity_max)
VALUES
(1, 'attack_flat',    100, 5.0,   15.0,  1, 5),
(1, 'crit_rate_bp',    50, 100.0, 300.0, 2, 5),
(2, 'defense_flat',   100, 5.0,   15.0,  1, 5),
(2, 'max_hp_percent',  50, 100.0, 300.0, 2, 5),
(3, 'move_speed_bp',  100, 100.0, 300.0, 1, 5),
(3, 'drop_rate_bp',    50, 100.0, 500.0, 2, 5);

-- ------------------------------------------------------------
-- 6. 4 棵区域共享天赋树，每棵 7 个节点
-- ------------------------------------------------------------
INSERT IGNORE INTO tower_talent_tree (tree_id, tower_id, version, is_active)
VALUES (101, 0, 1, 1), (102, 0, 1, 1), (103, 0, 1, 1), (104, 0, 1, 1);

INSERT IGNORE INTO tower_talent_node
(node_id, tree_id, tier, name, node_type, max_rank, point_cost, prerequisite_json,
 required_stone_type, modifiers_json, description, pos_x, pos_y)
VALUES
-- tree 101
(10101, 101, 1, '力量淬炼', 1, 3, 1, NULL, 0,
 JSON_ARRAY(JSON_OBJECT('attr_id','attack_flat','modifier_type',1,'value',4)),
 '每级提升 4 点攻击。', 0, 0),
(10102, 101, 1, '守护意志', 1, 3, 1, NULL, 2,
 JSON_ARRAY(JSON_OBJECT('attr_id','defense_flat','modifier_type',1,'value',4)),
 '每级提升 4 点防御。', 100, 0),
(10103, 101, 1, '灵巧步伐', 1, 3, 1, NULL, 3,
 JSON_ARRAY(JSON_OBJECT('attr_id','move_speed_bp','modifier_type',2,'value',100)),
 '每级提升 1% 移速。', 200, 0),
(10104, 101, 2, '破甲', 2, 2, 2, JSON_ARRAY(10101), 1,
 JSON_ARRAY(JSON_OBJECT('attr_id','armor_pen_bp','modifier_type',2,'value',200)),
 '每级提升 2% 破甲。', 0, 100),
(10105, 101, 2, '元素亲和', 2, 2, 2, JSON_ARRAY(10102), 4,
 JSON_ARRAY(JSON_OBJECT('attr_id','element_damage_bp','modifier_type',2,'value',200)),
 '每级提升 2% 元素伤害。', 100, 100),
(10106, 101, 2, '战利品嗅觉', 2, 2, 2, JSON_ARRAY(10103), 0,
 JSON_ARRAY(JSON_OBJECT('attr_id','drop_rate_bp','modifier_type',2,'value',500)),
 '每级提升 5% 掉落率。', 200, 100),
(10107, 101, 3, '塔心共鸣', 3, 1, 3, JSON_ARRAY(10104, 10105), 0,
 JSON_ARRAY(JSON_OBJECT('attr_id','all_damage_bp','modifier_type',2,'value',800)),
 '终极节点：全伤害 +8%。', 100, 200),
-- tree 102
(10201, 102, 1, '力量淬炼', 1, 3, 1, NULL, 0,
 JSON_ARRAY(JSON_OBJECT('attr_id','attack_flat','modifier_type',1,'value',6)),
 '每级提升 6 点攻击。', 0, 0),
(10202, 102, 1, '守护意志', 1, 3, 1, NULL, 2,
 JSON_ARRAY(JSON_OBJECT('attr_id','defense_flat','modifier_type',1,'value',6)),
 '每级提升 6 点防御。', 100, 0),
(10203, 102, 1, '灵巧步伐', 1, 3, 1, NULL, 3,
 JSON_ARRAY(JSON_OBJECT('attr_id','move_speed_bp','modifier_type',2,'value',100)),
 '每级提升 1% 移速。', 200, 0),
(10204, 102, 2, '破甲', 2, 2, 2, JSON_ARRAY(10201), 1,
 JSON_ARRAY(JSON_OBJECT('attr_id','armor_pen_bp','modifier_type',2,'value',250)),
 '每级提升 2.5% 破甲。', 0, 100),
(10205, 102, 2, '元素亲和', 2, 2, 2, JSON_ARRAY(10202), 4,
 JSON_ARRAY(JSON_OBJECT('attr_id','element_damage_bp','modifier_type',2,'value',250)),
 '每级提升 2.5% 元素伤害。', 100, 100),
(10206, 102, 2, '战利品嗅觉', 2, 2, 2, JSON_ARRAY(10203), 0,
 JSON_ARRAY(JSON_OBJECT('attr_id','drop_rate_bp','modifier_type',2,'value',500)),
 '每级提升 5% 掉落率。', 200, 100),
(10207, 102, 3, '塔心共鸣', 3, 1, 3, JSON_ARRAY(10204, 10205), 0,
 JSON_ARRAY(JSON_OBJECT('attr_id','all_damage_bp','modifier_type',2,'value',1000)),
 '终极节点：全伤害 +10%。', 100, 200),
-- tree 103
(10301, 103, 1, '力量淬炼', 1, 3, 1, NULL, 0,
 JSON_ARRAY(JSON_OBJECT('attr_id','attack_flat','modifier_type',1,'value',8)),
 '每级提升 8 点攻击。', 0, 0),
(10302, 103, 1, '守护意志', 1, 3, 1, NULL, 2,
 JSON_ARRAY(JSON_OBJECT('attr_id','defense_flat','modifier_type',1,'value',8)),
 '每级提升 8 点防御。', 100, 0),
(10303, 103, 1, '灵巧步伐', 1, 3, 1, NULL, 3,
 JSON_ARRAY(JSON_OBJECT('attr_id','move_speed_bp','modifier_type',2,'value',100)),
 '每级提升 1% 移速。', 200, 0),
(10304, 103, 2, '破甲', 2, 2, 2, JSON_ARRAY(10301), 1,
 JSON_ARRAY(JSON_OBJECT('attr_id','armor_pen_bp','modifier_type',2,'value',300)),
 '每级提升 3% 破甲。', 0, 100),
(10305, 103, 2, '元素亲和', 2, 2, 2, JSON_ARRAY(10302), 4,
 JSON_ARRAY(JSON_OBJECT('attr_id','element_damage_bp','modifier_type',2,'value',300)),
 '每级提升 3% 元素伤害。', 100, 100),
(10306, 103, 2, '战利品嗅觉', 2, 2, 2, JSON_ARRAY(10303), 0,
 JSON_ARRAY(JSON_OBJECT('attr_id','drop_rate_bp','modifier_type',2,'value',500)),
 '每级提升 5% 掉落率。', 200, 100),
(10307, 103, 3, '塔心共鸣', 3, 1, 3, JSON_ARRAY(10304, 10305), 0,
 JSON_ARRAY(JSON_OBJECT('attr_id','all_damage_bp','modifier_type',2,'value',1200)),
 '终极节点：全伤害 +12%。', 100, 200),
-- tree 104
(10401, 104, 1, '力量淬炼', 1, 3, 1, NULL, 0,
 JSON_ARRAY(JSON_OBJECT('attr_id','attack_flat','modifier_type',1,'value',10)),
 '每级提升 10 点攻击。', 0, 0),
(10402, 104, 1, '守护意志', 1, 3, 1, NULL, 2,
 JSON_ARRAY(JSON_OBJECT('attr_id','defense_flat','modifier_type',1,'value',10)),
 '每级提升 10 点防御。', 100, 0),
(10403, 104, 1, '灵巧步伐', 1, 3, 1, NULL, 3,
 JSON_ARRAY(JSON_OBJECT('attr_id','move_speed_bp','modifier_type',2,'value',100)),
 '每级提升 1% 移速。', 200, 0),
(10404, 104, 2, '破甲', 2, 2, 2, JSON_ARRAY(10401), 1,
 JSON_ARRAY(JSON_OBJECT('attr_id','armor_pen_bp','modifier_type',2,'value',350)),
 '每级提升 3.5% 破甲。', 0, 100),
(10405, 104, 2, '元素亲和', 2, 2, 2, JSON_ARRAY(10402), 4,
 JSON_ARRAY(JSON_OBJECT('attr_id','element_damage_bp','modifier_type',2,'value',350)),
 '每级提升 3.5% 元素伤害。', 100, 100),
(10406, 104, 2, '战利品嗅觉', 2, 2, 2, JSON_ARRAY(10403), 0,
 JSON_ARRAY(JSON_OBJECT('attr_id','drop_rate_bp','modifier_type',2,'value',500)),
 '每级提升 5% 掉落率。', 200, 100),
(10407, 104, 3, '塔心共鸣', 3, 1, 3, JSON_ARRAY(10404, 10405), 0,
 JSON_ARRAY(JSON_OBJECT('attr_id','all_damage_bp','modifier_type',2,'value',1500)),
 '终极节点：全伤害 +15%。', 100, 200);

-- ------------------------------------------------------------
-- 7. 合成配方
-- ------------------------------------------------------------
INSERT IGNORE INTO synthesis_recipe
(recipe_id, code, name, category, result_item_id, result_quantity, result_quality_rule_json,
 currency_type, currency_cost, required_level, success_rate_bp, version, is_active)
VALUES
(1, 'SYN_STONE_ATTACK',  '合成·锋锐之石', 4, 3001, 1,
 JSON_OBJECT('quality_roll', TRUE, 'min_rarity', 2, 'max_rarity', 4), 1, 100, 1, 10000, 1, 1),
(2, 'SYN_STONE_DEFENSE', '合成·磐固之石', 4, 3002, 1,
 JSON_OBJECT('quality_roll', TRUE, 'min_rarity', 2, 'max_rarity', 4), 1, 200, 1, 10000, 1, 1),
(3, 'SYN_STONE_UTILITY', '合成·疾风之石', 4, 3003, 1,
 JSON_OBJECT('quality_roll', TRUE, 'min_rarity', 2, 'max_rarity', 4), 1, 150, 1, 10000, 1, 1),
(4, 'SYN_TEMPERED_CORE', '合成·淬炼心核', 2, 1003, 1,
 NULL, 1, 50, 1, 10000, 1, 1);

INSERT IGNORE INTO synthesis_recipe_material
(recipe_id, item_id, quantity, consume_on_fail)
VALUES
(1, 1001, 5, 1), (1, 1002, 2, 1),
(2, 1001, 5, 1), (2, 1003, 1, 1),
(3, 1001, 5, 1), (3, 4001, 3, 1),
(4, 1002, 10, 1);

-- ------------------------------------------------------------
-- 8. 存量玩家补基础行（幂等）
-- ------------------------------------------------------------
INSERT IGNORE INTO player_inventory (steam_id, bag_capacity, version, updated_time_ms)
SELECT steam_id, 60, 0, UNIX_TIMESTAMP() * 1000 FROM player_character;

INSERT IGNORE INTO player_wallet (steam_id, gold, crystal, season_point, version, updated_time_ms)
SELECT steam_id, 0, 0, 0, 0, UNIX_TIMESTAMP() * 1000 FROM player_character;

-- ------------------------------------------------------------
-- 9. 旧单塔进度映射（可选，默认不执行）
-- 旧 player_tower_progress 的 floor 与新 stage 不是同一量纲，需策划确认后再启用。
-- ------------------------------------------------------------
-- INSERT IGNORE INTO player_tower_unlock (steam_id, tower_id, unlock_time_ms, source_type)
-- SELECT steam_id, 1, last_save_time * 1000, 9 FROM player_tower_progress;
-- INSERT IGNORE INTO player_tower_clear
-- (steam_id, tower_id, difficulty, highest_stage, clear_count, total_attempts, best_time_ms, first_clear_time_ms, last_clear_time_ms)
-- SELECT steam_id, 1, 1, LEAST(highest_floor, 10), 0, 0, 0, 0, last_save_time * 1000
-- FROM player_tower_progress;
