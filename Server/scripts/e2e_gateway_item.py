#!/usr/bin/env python3
"""端到端最小验证：WebSocket 取 token -> 转发 gRPC -> 道具发放/扣减幂等 -> 身份校验 -> 赛季重置编排。

覆盖的验收点：
  1. WebSocket 握手（RFC6455）与 auth 消息拿到 JWT；
  2. 用 token 通过网关调用 ItemService.GetCurrency，证明 gRPC 转发链路可用；
  3. GrantItems 同一个幂等键调用两次，只落库一次，operation_id/instance_ids 一致；
  4. ConsumeItems 同一个幂等键调用两次，只扣一次；
  5. 同一幂等键换参数返回 4107；同一请求 id 重放返回 40900；
  6. 身份一致性：请求体 steam_id 与网关注入的 x-steam-id 不一致时被 PERMISSION_DENIED 拒绝；
  7. 赛季重置 9 步编排：第 7 步下游不可达时停在进度 6，数据只更新到第 6 步（可续跑）；
  8. 修复下游后同一 season_id 续跑：不重复执行已完成步骤，从第 7 步跑到第 9 步；
  9. 重复执行编排只生效一次（数据哨兵不被二次重置，领奖单不重复生成）；
 10. 领奖 ClaimReward 以 claim_id 幂等，重复领取返回同一 delivery_ref；
 11. 角色成长纵切：首次查询自动建档、查询→升级（满级 495 点）→加点→重置，重复请求只生效一次；
 12. 技能系统纵切：列表→装备/卸下→升级→熟练度，重复升级只生效一次；
 13. 爬塔纵切：进度→生成参数→上报布局→Begin/Submit 出结算单→Complete（奖励只发一次）→
     重复结算幂等→伪造/未 Begin 凭据被拒→断点续爬→赛季重置；
 14. 共鸣纵切：列表→解锁（幂等）→装备（3 组上限/重复幂等）→基础/进阶/终极匹配→图鉴；
 15. 赛季积分与排行榜：加分→每日上限截断→赛季/爬塔榜单排序→任务进度发奖→领奖幂等。

依赖：MySQL 与 Redis 已启动，且 schema.sql 已导入；需要 mysql / redis-cli 命令。
凭据可用环境变量覆盖：
  ENDLESS_TOWER_MYSQL_HOST / USER / PASSWORD / DATABASE、ENDLESS_TOWER_REDIS_HOST / PORT
仅使用 Python 标准库（内置手写 protobuf 编解码），不需要 protoc 或 protobuf 包。

用法：
  # 服务已在运行（只跑第 1~5 项）
  python3 scripts/e2e_gateway_item.py --gateway 127.0.0.1:8000

  # 由脚本自己拉起网关与相关服务（覆盖全部验收点）
  python3 scripts/e2e_gateway_item.py --bin-dir out/build/linux-system/bin --start
"""

import argparse
import base64
import hashlib
import json
import os
import socket
import struct
import subprocess
import sys
import time
import uuid

SERVER_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

# 赛季重置编排用的固定测试赛季，脚本每次运行都会清理该赛季的幂等键与赛季状态
SEASON_ID = 1
NEXT_SEASON_ID = SEASON_ID + 1


# --------------------------------------------------------------------------
# 极简 protobuf 编解码（只覆盖 item.proto 里用到的字段类型）
# --------------------------------------------------------------------------
def _varint(value):
    out = bytearray()
    while True:
        chunk = value & 0x7F
        value >>= 7
        if value:
            out.append(chunk | 0x80)
        else:
            out.append(chunk)
            return bytes(out)


def pb_uint(field, value):
    return _varint((field << 3) | 0) + _varint(int(value))


def pb_str(field, text):
    data = text.encode("utf-8")
    return _varint((field << 3) | 2) + _varint(len(data)) + data


def pb_msg(field, payload):
    return _varint((field << 3) | 2) + _varint(len(payload)) + payload


def _read_varint(data, offset):
    result = 0
    shift = 0
    while True:
        if offset >= len(data):
            raise ValueError("varint 越界")
        byte = data[offset]
        offset += 1
        result |= (byte & 0x7F) << shift
        if not byte & 0x80:
            return result, offset
        shift += 7


def pb_parse(data):
    fields = {}
    offset = 0
    while offset < len(data):
        key, offset = _read_varint(data, offset)
        field, wire = key >> 3, key & 0x07
        if wire == 0:
            value, offset = _read_varint(data, offset)
        elif wire == 2:
            length, offset = _read_varint(data, offset)
            value = data[offset:offset + length]
            offset += length
        elif wire == 5:
            value = data[offset:offset + 4]
            offset += 4
        elif wire == 1:
            value = data[offset:offset + 8]
            offset += 8
        else:
            raise ValueError("不支持的 wire type {}".format(wire))
        fields.setdefault(field, []).append(value)
    return fields


def first_uint(fields, field, default=0):
    values = fields.get(field)
    return values[0] if values else default


def first_text(fields, field):
    values = fields.get(field)
    return values[0].decode("utf-8") if values else ""


def text_list(fields, field):
    return [value.decode("utf-8") for value in fields.get(field, [])]


def packed_uints(fields, field):
    # proto3 的 repeated uint32 默认 packed：wire type 2，内容是连续 varint
    result = []
    for payload in fields.get(field, []):
        offset = 0
        while offset < len(payload):
            value, offset = _read_varint(payload, offset)
            result.append(value)
    return result


# --------------------------------------------------------------------------
# 请求/响应消息
# --------------------------------------------------------------------------
def build_grant_request(steam_id, key, source_type, source_ref, items, currencies):
    body = pb_uint(1, steam_id) + pb_str(2, key) + pb_str(3, source_type) + pb_str(4, source_ref)
    for item_id, count, bind_type, expire_time in items:
        item = pb_uint(1, item_id) + pb_uint(2, count) + pb_uint(3, bind_type) + pb_uint(4, expire_time)
        body += pb_msg(5, item)
    for currency_type, amount in currencies:
        body += pb_msg(6, pb_str(1, currency_type) + pb_uint(2, amount))
    return body


def build_consume_request(steam_id, key, source_type, source_ref, items):
    body = pb_uint(1, steam_id) + pb_str(2, key) + pb_str(3, source_type) + pb_str(4, source_ref)
    for item_id, count in items:
        body += pb_msg(5, pb_uint(1, item_id) + pb_uint(2, count))
    return body


def build_currency_request(steam_id, types):
    body = pb_uint(1, steam_id)
    for currency_type in types:
        body += pb_str(2, currency_type)
    return body


def build_inventory_request(steam_id, bag_type=0):
    return pb_uint(1, steam_id) + pb_uint(2, bag_type)


def parse_balances(entries):
    balances = {}
    for entry in entries:
        fields = pb_parse(entry)
        balances[first_text(fields, 1)] = first_uint(fields, 2)
    return balances


def parse_grant_response(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "operation_id": first_text(fields, 2),
        "instance_ids": text_list(fields, 3),
        "balances": parse_balances(fields.get(4, [])),
    }


def parse_consume_response(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "operation_id": first_text(fields, 2),
        "consumed": len(fields.get(3, [])),
    }


def parse_currency_response(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "balances": parse_balances(fields.get(2, [])),
        "version": first_uint(fields, 3),
    }


def parse_inventory_response(data):
    fields = pb_parse(data)
    items = []
    for entry in fields.get(3, []):
        item_fields = pb_parse(entry)
        items.append(
            {
                "instance_id": first_text(item_fields, 1),
                "item_id": first_uint(item_fields, 2),
                "stack_count": first_uint(item_fields, 3),
                "status": first_uint(item_fields, 5),
            }
        )
    return {
        "error_code": first_uint(fields, 1),
        "currencies": parse_balances(fields.get(2, [])),
        "items": items,
        "version": first_uint(fields, 5),
    }


def build_steam_request(steam_id):
    return pb_uint(1, steam_id)


def build_levelup_request(steam_id, current_exp, add_exp):
    return pb_uint(1, steam_id) + pb_uint(2, current_exp) + pb_uint(3, add_exp)


def build_allocate_request(steam_id, attribute_type, points):
    return pb_uint(1, steam_id) + pb_str(2, attribute_type) + pb_uint(3, points)


def parse_player_info(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "steam_id": first_uint(fields, 2),
        "base_level": first_uint(fields, 3),
        "season_level": first_uint(fields, 4),
        "available_points": first_uint(fields, 5),
        "strength": first_uint(fields, 6),
        "agility": first_uint(fields, 7),
        "intelligence": first_uint(fields, 8),
        "constitution": first_uint(fields, 9),
    }


def parse_levelup(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "new_level": first_uint(fields, 2),
        "points_gained": first_uint(fields, 3),
    }


def build_equip_skill_request(steam_id, skill_id, slot_index, equip):
    return (pb_uint(1, steam_id) + pb_uint(2, skill_id) + pb_uint(3, slot_index)
            + pb_uint(4, 1 if equip else 0))


def build_upgrade_skill_request(steam_id, skill_id, current_level):
    return pb_uint(1, steam_id) + pb_uint(2, skill_id) + pb_uint(3, current_level)


def build_proficiency_request(steam_id, skill_id, exp):
    return pb_uint(1, steam_id) + pb_uint(2, skill_id) + pb_uint(3, exp)


def parse_skills(data):
    fields = pb_parse(data)
    skills = []
    for entry in fields.get(2, []):
        skill = pb_parse(entry)
        skills.append({
            "skill_id": first_uint(skill, 1),
            "level": first_uint(skill, 2),
            "proficiency": first_uint(skill, 3),
            "is_equipped": first_uint(skill, 4) == 1,
            "slot_index": first_uint(skill, 5),
        })
    return {"error_code": first_uint(fields, 1), "skills": skills}


def parse_upgrade_skill(data):
    fields = pb_parse(data)
    return {"error_code": first_uint(fields, 1), "new_level": first_uint(fields, 2)}


def parse_proficiency(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "proficiency_level": first_uint(fields, 2),
        "current_exp": first_uint(fields, 3),
    }


def build_tower_progress_request(steam_id):
    return pb_uint(1, steam_id)


def build_generate_floor_request(steam_id, floor_number, pcg_version):
    return pb_uint(1, steam_id) + pb_uint(2, floor_number) + pb_uint(4, pcg_version)


def build_report_layout_request(steam_id, floor_number, floor_seed, layout_digest):
    return (pb_uint(1, steam_id) + pb_uint(2, floor_number) + pb_uint(3, floor_seed)
            + pb_str(4, layout_digest))


def build_complete_floor_request(steam_id, floor_number, settlement_id, is_retry=False):
    return (pb_uint(1, steam_id) + pb_uint(2, floor_number) + pb_str(3, settlement_id)
            + pb_uint(4, 1 if is_retry else 0))


def build_save_progress_request(steam_id, current_floor):
    return pb_uint(1, steam_id) + pb_uint(2, current_floor)


def parse_tower_progress(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "current_floor": first_uint(fields, 2),
        "highest_floor": first_uint(fields, 3),
        "total_play_time": first_uint(fields, 4),
        "total_defeats": first_uint(fields, 5),
        "in_progress": first_uint(fields, 6) == 1,
    }


def parse_generate_floor(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "floor_number": first_uint(fields, 2),
        "floor_type": first_uint(fields, 3),
        "floor_seed": first_uint(fields, 4),
        "room_count": first_uint(fields, 5),
        "monster_pool": packed_uints(fields, 6),
        "monster_budget": first_uint(fields, 7),
        "elite_count": first_uint(fields, 8),
        "boss_id": first_uint(fields, 9),
        "difficulty": first_uint(fields, 11),
        "params_digest": first_text(fields, 14),
        "pcg_version": first_uint(fields, 15),
        "difficulty_delta": first_uint(fields, 16),
    }


def parse_complete_floor(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "new_floor": first_uint(fields, 2),
        "exp_gained": first_uint(fields, 3),
        "items_gained_count": first_uint(fields, 4),
    }


def build_begin_combat_request(steam_id, floor_number, floor_seed, params_digest, difficulty,
                               pcg_version):
    return (pb_uint(1, steam_id) + pb_uint(2, floor_number) + pb_uint(3, floor_seed)
            + pb_str(4, params_digest) + pb_uint(5, difficulty) + pb_uint(7, pcg_version))


def parse_begin_combat(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "combat_id": first_text(fields, 2),
        "expire_at": first_uint(fields, 3),
        "server_time": first_uint(fields, 4),
    }


def build_submit_combat_request(steam_id, combat_id, floor_number, floor_seed, victory=True,
                                is_retry=False, duration_ms=5000, damage_dealt=1000,
                                damage_taken=0, layout_digest=""):
    return (pb_uint(1, steam_id) + pb_str(2, combat_id) + pb_uint(3, floor_number)
            + pb_uint(4, floor_seed) + pb_uint(5, 1 if victory else 0)
            + pb_uint(6, 1 if is_retry else 0) + pb_uint(7, duration_ms)
            + pb_uint(8, damage_dealt) + pb_uint(9, damage_taken)
            + pb_str(11, layout_digest))


def parse_submit_combat(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "settlement_id": first_text(fields, 2),
        "exp_reward": first_uint(fields, 3),
        "currency_reward": first_uint(fields, 4),
        "floor_advanced": first_uint(fields, 6) == 1,
        "new_floor": first_uint(fields, 7),
    }


def build_get_settlement_request(steam_id, settlement_id):
    return pb_uint(1, steam_id) + pb_str(2, settlement_id)


def parse_get_settlement(data):
    fields = pb_parse(data)
    detail = {}
    values = fields.get(2)
    if values:
        inner = pb_parse(values[0])
        detail = {
            "error_code": first_uint(inner, 1),
            "settlement_id": first_text(inner, 2),
            "exp_reward": first_uint(inner, 3),
            "currency_reward": first_uint(inner, 4),
            "floor_advanced": first_uint(inner, 6) == 1,
            "new_floor": first_uint(inner, 7),
        }
    return {
        "error_code": first_uint(fields, 1),
        "settlement": detail,
        "settle_state": first_uint(fields, 3),
    }


def first_float(fields, field):
    if field not in fields or len(fields[field][0]) != 4:
        return 0.0
    return struct.unpack("<f", fields[field][0])[0]


def build_resonance_profile_request(steam_id, tags=None, skill_level=0):
    payload = pb_uint(1, steam_id)
    for tag in tags or []:
        payload += pb_str(2, tag)
    if skill_level:
        payload += pb_uint(3, skill_level)
    return payload


def parse_check_resonance(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "resonance_type": first_uint(fields, 2),
        "bonus_effect": first_float(fields, 3),
    }


def parse_resonance_bonus(data):
    fields = pb_parse(data)
    return {"error_code": first_uint(fields, 1), "total_bonus": first_float(fields, 2)}


def build_unlock_resonance_request(steam_id, resonance_id, idempotency_key=""):
    payload = pb_uint(1, steam_id) + pb_uint(2, resonance_id)
    if idempotency_key:
        payload += pb_str(3, idempotency_key)
    return payload


def parse_unlock_resonance(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "resonance_id": first_uint(fields, 2),
        "unlocked": first_uint(fields, 3) == 1,
        "reset_state": first_uint(fields, 4),
    }


def build_equip_resonance_request(steam_id, resonance_id, slot_index, priority, equip=True):
    return (pb_uint(1, steam_id) + pb_uint(2, resonance_id) + pb_uint(3, slot_index)
            + pb_uint(4, priority) + pb_uint(5, 1 if equip else 0))


def parse_equip_resonance(data):
    fields = pb_parse(data)
    return {"error_code": first_uint(fields, 1), "equipped_count": first_uint(fields, 2)}


def parse_resonance_list(data):
    fields = pb_parse(data)
    entries = []
    for entry in fields.get(2, []):
        info = pb_parse(entry)
        entries.append({
            "resonance_id": first_uint(info, 1),
            "resonance_type": first_uint(info, 2),
            "unlocked": first_uint(info, 3) == 1,
        })
    return {"error_code": first_uint(fields, 1), "resonances": entries}


def parse_resonance_codex(data):
    fields = pb_parse(data)
    entries = []
    for entry in fields.get(2, []):
        info = pb_parse(entry)
        entries.append({
            "codex_id": first_uint(info, 1),
            "resonance_level": first_uint(info, 2),
            "unlocked": first_uint(info, 3) == 1,
            "tags": text_list(info, 4),
            "season_id": first_uint(info, 5),
        })
    return {"error_code": first_uint(fields, 1), "entries": entries}


def build_add_points_request(steam_id, season_id, amount, source_type, source_ref):
    payload = pb_uint(1, steam_id) + pb_uint(2, season_id)
    # int32 负数按补码编码（varint 使用无符号表示）
    payload += pb_uint(3, amount if amount >= 0 else amount & 0xFFFFFFFFFFFFFFFF)
    payload += pb_str(4, source_type) + pb_str(5, source_ref)
    return payload


def parse_add_points(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "points": first_uint(fields, 2),
        "daily": first_uint(fields, 3),
        "weekly": first_uint(fields, 4),
        "rank": first_uint(fields, 5),
    }


def build_leaderboard_request(leaderboard_type, limit):
    return pb_uint(1, leaderboard_type) + pb_uint(2, limit)


def parse_leaderboard(data):
    fields = pb_parse(data)
    entries = []
    for entry in fields.get(2, []):
        info = pb_parse(entry)
        entries.append({
            "steam_id": first_uint(info, 1),
            "rank": first_uint(info, 3),
            "floor_reached": first_uint(info, 4),
            "score": first_uint(info, 5),
        })
    return {"error_code": first_uint(fields, 1), "entries": entries}


def build_update_task_progress_request(steam_id, season_id, task_id, delta):
    return (pb_uint(1, steam_id) + pb_uint(2, season_id) + pb_uint(3, task_id) + pb_uint(4, delta))


def parse_update_task_progress(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "task_id": first_uint(fields, 2),
        "progress": first_uint(fields, 3),
        "completed": first_uint(fields, 4) == 1,
        "points_awarded": first_uint(fields, 5),
    }


def parse_current_season(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "season_id": first_uint(fields, 2),
        "season_state": first_uint(fields, 7),
        "remaining_seconds": first_uint(fields, 8),
        "current_points": first_uint(fields, 9),
        "daily_points": first_uint(fields, 10),
        "weekly_points": first_uint(fields, 11),
        "rank_no": first_uint(fields, 12),
        "tier": first_uint(fields, 13),
    }


def parse_season_tasks(data):
    fields = pb_parse(data)
    tasks = []
    for entry in fields.get(2, []):
        info = pb_parse(entry)
        tasks.append({
            "task_id": first_uint(info, 1),
            "target_value": first_uint(info, 4),
            "progress": first_uint(info, 5),
            "completed": first_uint(info, 6) == 1,
        })
    return {"error_code": first_uint(fields, 1), "tasks": tasks}


def build_create_listing_request(seller_id, item_id, price, instance_id, trade_id):
    return (pb_uint(1, seller_id) + pb_uint(2, item_id) + pb_uint(3, price)
            + pb_str(4, instance_id) + pb_str(5, trade_id))


def parse_create_listing(data):
    fields = pb_parse(data)
    return {"error_code": first_uint(fields, 1), "listing_id": first_uint(fields, 2)}


def build_cancel_listing_request(listing_id, seller_id):
    return pb_uint(1, listing_id) + pb_uint(2, seller_id)


def parse_cancel_listing(data):
    fields = pb_parse(data)
    return {"error_code": first_uint(fields, 1), "escrow_state": first_uint(fields, 2)}


def build_purchase_request(listing_id, buyer_id, price, settlement_id):
    return (pb_uint(1, listing_id) + pb_uint(2, buyer_id) + pb_uint(3, price)
            + pb_str(4, settlement_id))


def parse_purchase(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "tax_amount": first_uint(fields, 2),
        "tax_rate": first_uint(fields, 3),
        "seller_income": first_uint(fields, 4),
        "trade_id": first_text(fields, 5),
    }


def parse_listings(data):
    fields = pb_parse(data)
    listings = []
    for entry in fields.get(2, []):
        info = pb_parse(entry)
        listings.append({
            "listing_id": first_uint(info, 1),
            "seller_id": first_uint(info, 2),
            "item_id": first_uint(info, 3),
            "price": first_uint(info, 4),
            "status": first_uint(info, 5),
            "instance_id": first_text(info, 6),
        })
    return {"error_code": first_uint(fields, 1), "listings": listings}


def build_season_request(steam_id, season_id):
    return pb_uint(1, steam_id) + pb_uint(2, season_id)


def build_claim_request(steam_id, season_id, reward_id, claim_id):
    return (pb_uint(1, steam_id) + pb_uint(2, season_id) + pb_uint(3, reward_id)
            + pb_str(4, claim_id))


def parse_error_code(data):
    return first_uint(pb_parse(data), 1)


def parse_claim_response(data):
    fields = pb_parse(data)
    return {
        "error_code": first_uint(fields, 1),
        "claim_state": first_uint(fields, 2),
        "delivery_ref": first_text(fields, 3),
    }


# --------------------------------------------------------------------------
# WebSocket 客户端
# --------------------------------------------------------------------------
class WebSocketClient:
    def __init__(self, host, port, path="/", timeout=10.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.settimeout(timeout)
        self.buffer = b""

        key = base64.b64encode(os.urandom(16)).decode()
        request = (
            "GET {} HTTP/1.1\r\n"
            "Host: {}:{}\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            "Sec-WebSocket-Key: {}\r\n"
            "Sec-WebSocket-Version: 13\r\n\r\n"
        ).format(path, host, port, key)
        self.sock.sendall(request.encode())

        head = b""
        while b"\r\n\r\n" not in head:
            chunk = self.sock.recv(1024)
            if not chunk:
                raise ConnectionError("握手阶段连接被关闭")
            head += chunk
        header_part, _, rest = head.partition(b"\r\n\r\n")
        self.buffer = rest

        status_line = header_part.split(b"\r\n", 1)[0].decode(errors="replace")
        if "101" not in status_line:
            raise ConnectionError("WebSocket 握手失败: " + status_line)

        expected = base64.b64encode(hashlib.sha1((key + WS_GUID).encode()).digest()).decode()
        headers = {}
        for line in header_part.split(b"\r\n")[1:]:
            if b":" in line:
                name, value = line.split(b":", 1)
                headers[name.strip().lower()] = value.strip()
        actual = headers.get(b"sec-websocket-accept", b"").decode()
        if actual != expected:
            raise ConnectionError("Sec-WebSocket-Accept 校验失败")

    def close(self):
        try:
            self._send_frame(0x8, struct.pack(">H", 1000))
        except OSError:
            pass
        try:
            self.sock.close()
        except OSError:
            pass

    def _recv_exact(self, size):
        while len(self.buffer) < size:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise ConnectionError("连接已关闭")
            self.buffer += chunk
        data, self.buffer = self.buffer[:size], self.buffer[size:]
        return data

    def _send_frame(self, opcode, payload):
        header = bytearray([0x80 | opcode])
        length = len(payload)
        if length < 126:
            header.append(0x80 | length)
        elif length < 65536:
            header.append(0x80 | 126)
            header += struct.pack(">H", length)
        else:
            header.append(0x80 | 127)
            header += struct.pack(">Q", length)
        mask = os.urandom(4)
        header += mask
        masked = bytes(byte ^ mask[index % 4] for index, byte in enumerate(payload))
        self.sock.sendall(bytes(header) + masked)

    def send_text(self, text):
        self._send_frame(0x1, text.encode())

    def recv_text(self):
        message = b""
        while True:
            first, second = self._recv_exact(2)
            opcode = first & 0x0F
            masked = bool(second & 0x80)
            length = second & 0x7F
            if length == 126:
                length = struct.unpack(">H", self._recv_exact(2))[0]
            elif length == 127:
                length = struct.unpack(">Q", self._recv_exact(8))[0]
            mask = self._recv_exact(4) if masked else b""
            payload = self._recv_exact(length)
            if masked:
                payload = bytes(byte ^ mask[index % 4] for index, byte in enumerate(payload))

            if opcode == 0x8:
                raise ConnectionError("服务端关闭连接")
            if opcode == 0x9:
                self._send_frame(0xA, payload)
                continue
            if opcode == 0xA:
                continue
            message += payload
            if first & 0x80:
                return message.decode("utf-8", errors="replace")


# --------------------------------------------------------------------------
# 断言与流程
# --------------------------------------------------------------------------
class Checker:
    def __init__(self):
        self.failures = []

    def check(self, condition, description, detail=""):
        if condition:
            print("  PASS  {}".format(description))
        else:
            print("  FAIL  {}  {}".format(description, detail))
            self.failures.append(description)
        return condition


def call(client, service, method, payload, wait=True, path=None):
    request_id = str(uuid.uuid4())
    message = {
        "type": "call",
        "id": request_id,
        "service": service,
        "method": method,
        "payload": base64.b64encode(payload).decode(),
        "ts": int(time.time() * 1000),
    }
    if path:
        message["path"] = path
    client.send_text(json.dumps(message))
    if not wait:
        return request_id
    while True:
        response = json.loads(client.recv_text())
        if response.get("id") != request_id:
            continue
        if response.get("type") == "error":
            return {"error": response}
        return {"payload": base64.b64decode(response["payload"]), "elapsed_ms": response.get("elapsed_ms")}


def wait_port(host, port, timeout):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            with socket.create_connection((host, port), timeout=1):
                return True
        except OSError:
            time.sleep(0.2)
    return False


def http_get(host, port, path):
    with socket.create_connection((host, port), timeout=5) as sock:
        sock.sendall(("GET {} HTTP/1.1\r\nHost: {}:{}\r\nConnection: close\r\n\r\n"
                      .format(path, host, port)).encode())
        data = b""
        while True:
            chunk = sock.recv(4096)
            if not chunk:
                break
            data += chunk
    head, _, body = data.partition(b"\r\n\r\n")
    return head.decode(errors="replace"), body


def start_service(binary, config, log_dir, extra_env=None):
    os.makedirs(log_dir, exist_ok=True)
    log_path = os.path.join(log_dir, os.path.basename(binary) + ".out")
    log_file = open(log_path, "wb")
    env = os.environ.copy()
    # 配置文件里的 MySQL 凭据只是占位，脚本拉起的服务统一用环境变量覆盖
    cfg = mysql_env()
    env.setdefault("ENDLESS_TOWER_MYSQL_HOST", cfg["host"])
    env.setdefault("ENDLESS_TOWER_MYSQL_USER", cfg["user"])
    env.setdefault("ENDLESS_TOWER_MYSQL_PASSWORD", cfg["password"])
    env.setdefault("ENDLESS_TOWER_MYSQL_DATABASE", cfg["database"])
    if extra_env:
        env.update(extra_env)
    process = subprocess.Popen([binary, "--config", config], stdout=log_file, stderr=subprocess.STDOUT, env=env)
    return process, log_file, log_path


def stop_process(entry):
    process, log_file, _ = entry
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            process.kill()
    try:
        log_file.close()
    except OSError:
        pass


# --------------------------------------------------------------------------
# MySQL / Redis 辅助（只用于造数据与校验编排结果）
# --------------------------------------------------------------------------
def mysql_env():
    return {
        "host": os.environ.get("ENDLESS_TOWER_MYSQL_HOST", "127.0.0.1"),
        "user": os.environ.get("ENDLESS_TOWER_MYSQL_USER", "endless"),
        "password": os.environ.get("ENDLESS_TOWER_MYSQL_PASSWORD", "EndlessDev123"),
        "database": os.environ.get("ENDLESS_TOWER_MYSQL_DATABASE", "endless_tower"),
    }


def mysql_exec(sql):
    cfg = mysql_env()
    env = os.environ.copy()
    env["MYSQL_PWD"] = cfg["password"]
    command = ["mysql", "-h", cfg["host"], "-u", cfg["user"], "-N", "-B", "-e", sql, cfg["database"]]
    proc = subprocess.run(command, capture_output=True, text=True, env=env)
    if proc.returncode != 0:
        raise RuntimeError("mysql 执行失败: {}".format(proc.stderr.strip()))
    return proc.stdout.strip()


def mysql_scalar(sql):
    output = mysql_exec(sql)
    return output.splitlines()[0].strip() if output else ""


def redis_cli(*args):
    host = os.environ.get("ENDLESS_TOWER_REDIS_HOST", "127.0.0.1")
    port = os.environ.get("ENDLESS_TOWER_REDIS_PORT", "6379")
    return subprocess.run(["redis-cli", "-h", host, "-p", port, *args], capture_output=True, text=True)


def redis_delete(pattern):
    keys = redis_cli("--scan", "--pattern", pattern).stdout.split()
    if keys:
        redis_cli("DEL", *keys)


def redis_get(key):
    return redis_cli("GET", key).stdout.strip()


def season_progress(season_id):
    raw = redis_get("season:reset:{}:progress".format(season_id))
    if not raw:
        return {}
    try:
        return json.loads(raw)
    except json.JSONDecodeError:
        return {}


def wait_season_progress(season_id, expected_state, timeout):
    deadline = time.time() + timeout
    while time.time() < deadline:
        progress = season_progress(season_id)
        if progress.get("state") == expected_state:
            return progress
        time.sleep(0.3)
    return season_progress(season_id)


def write_season_config(path, main_config, resonance_target):
    with open(main_config, "r", encoding="utf-8") as handle:
        config = json.load(handle)
    config.setdefault("season", {})["current_season_id"] = SEASON_ID
    config["season"].setdefault("services", {})["SkillResonanceService"] = resonance_target
    with open(path, "w", encoding="utf-8") as handle:
        json.dump(config, handle, ensure_ascii=False, indent=2)
    return path


def seed_season_fixtures(steam_a, steam_b, steam_c):
    """写入赛季重置测试夹具：参与者 A/B + 非参与者 C。

    A 的赛季巅峰等级 100（等级保值 10%），B 为 500（上限 50%）；
    爬塔进度、赛季技能、图鉴赛季标记都设成“重置前”的状态，便于逐步断言。
    """
    now = int(time.time())
    statements = [
        "DELETE FROM player_character WHERE steam_id IN ({0},{1},{2})".format(steam_a, steam_b, steam_c),
        "DELETE FROM player_skills WHERE steam_id IN ({0},{1})".format(steam_a, steam_b),
        "DELETE FROM player_proficiency WHERE steam_id IN ({0},{1})".format(steam_a, steam_b),
        "DELETE FROM player_tower_progress WHERE steam_id IN ({0},{1})".format(steam_a, steam_b),
        "DELETE FROM resonance_codex WHERE steam_id IN ({0},{1})".format(steam_a, steam_b),
        "DELETE FROM season_points WHERE season_id IN ({0},{1})".format(SEASON_ID, NEXT_SEASON_ID),
        "DELETE FROM season_reward_claims WHERE season_id IN ({0},{1})".format(SEASON_ID, NEXT_SEASON_ID),
        "INSERT INTO player_character (steam_id, base_level, season_level, available_points, strength,"
        " agility, intelligence, constitution, total_attribute_points, last_update_time) VALUES"
        " ({0},30,100,10,5,5,5,5,20,{3}), ({1},20,500,5,3,3,3,3,12,{3}),"
        " ({2},15,20,0,1,1,1,1,4,{3})".format(steam_a, steam_b, steam_c, now),
        "INSERT INTO player_skills (steam_id, skill_id, level, proficiency, is_equipped, slot_index,"
        " unlock_time) VALUES ({0},5001,5,300,1,1,{2}), ({0},1001,3,50,1,2,{2}),"
        " ({1},5001,4,200,0,0,{2})".format(steam_a, steam_b, now),
        "INSERT INTO player_proficiency (steam_id, skill_id, proficiency_level, current_exp,"
        " mastery_unlocked, last_update_time) VALUES ({0},5001,3,500,1,{1})".format(steam_a, now),
        "INSERT INTO player_tower_progress (steam_id, current_floor, highest_floor, total_play_time,"
        " total_defeats, last_save_time, in_progress) VALUES"
        " ({0},37,37,1000,3,{2},1), ({1},12,12,500,1,{2},1)".format(steam_a, steam_b, now),
        "INSERT INTO resonance_codex (steam_id, codex_id, resonance_level, skill_tag_set, unlocked,"
        " season_id, unlock_time, update_time) VALUES"
        " ({0},1,2,'fire,aoe',1,{2},{3},{3}), ({1},2,1,'ice',1,{2},{3},{3})".format(
            steam_a, steam_b, SEASON_ID, now),
        "INSERT INTO season_points (steam_id, season_id, points, daily_points, weekly_points, rank_no,"
        " peak_level, highest_floor, reset_state, update_time) VALUES"
        " ({0},{2},1000,0,0,0,100,37,0,{3}), ({1},{2},500,0,0,0,500,12,0,{3})".format(
            steam_a, steam_b, SEASON_ID, now),
    ]
    mysql_exec(";\n".join(statements))


def main():
    parser = argparse.ArgumentParser(description="Gateway -> gRPC -> ItemService 端到端验证")
    parser.add_argument("--gateway", default="127.0.0.1:8000", help="网关地址 host:port")
    parser.add_argument("--steam-id", type=int, default=76561198000000001)
    parser.add_argument("--bin-dir", default="", help="传了就用脚本拉起 Gateway 与 ItemService")
    parser.add_argument("--config", default=os.path.join(SERVER_DIR, "Config", "service_config.json"))
    parser.add_argument("--start", action="store_true", help="与 --bin-dir 配合，显式启用自动拉起")
    parser.add_argument("--keep-running", action="store_true", help="脚本结束后不杀自动拉起的进程")
    args = parser.parse_args()

    checker = Checker()
    processes = []
    start_mode = bool(args.bin_dir and args.start)
    log_dir = os.path.join(SERVER_DIR, "logs", "e2e")
    other_steam_id = args.steam_id + 1
    bystander_steam_id = args.steam_id + 2

    if start_mode:
        # 赛季重置涉及玩家维度数据，先清理本脚本的测试夹具，保证重复运行结论一致
        redis_delete("season:reset:*")
        redis_delete("season:state:*")
        redis_delete("season:points:*")
        redis_delete("season:current_id")
        redis_delete("item:idem:{}:season:reset:*".format(args.steam_id))
        redis_delete("item:idem:{}:season:reset:*".format(other_steam_id))
        seed_season_fixtures(args.steam_id, other_steam_id, bystander_steam_id)

        for name in ("ItemService", "CharacterGrowthService", "SkillSystemService", "TowerClimbService",
                     "SkillResonanceService", "TradingService", "Gateway", "SeasonService"):
            binary = os.path.join(args.bin_dir, name)
            if not os.access(binary, os.X_OK):
                print("FAIL: 找不到可执行文件 {}".format(binary))
                return 1
            process, log_file, log_path = start_service(binary, args.config, log_dir)
            processes.append((process, log_file, log_path))
            print("启动 {} (pid {})，日志 {}".format(name, process.pid, log_path))

        for port_number in (8000, 8001, 8002, 8003, 8004, 8005, 8006, 8009):
            if not wait_port("127.0.0.1", port_number, 20):
                print("FAIL: 服务未在 20s 内监听 {}，请检查日志".format(port_number))
                for entry in processes:
                    stop_process(entry)
                return 1

    host, _, port_text = args.gateway.partition(":")
    port = int(port_text or "8000")

    try:
        print("== 1. 健康检查 ==")
        head, body = http_get(host, port, "/healthz")
        checker.check("200" in head or "503" in head, "/healthz 返回 JSON 健康状态", head.splitlines()[:1])
        try:
            health = json.loads(body.decode())
            item_entry = health.get("services", {}).get("ItemService", {})
            checker.check(item_entry.get("tcp") == "up", "ItemService 探活为 up", item_entry)
        except json.JSONDecodeError:
            checker.check(False, "/healthz 返回合法 JSON", body[:120])

        print("== 2. 未登录调用应被拒绝 ==")
        anonymous = WebSocketClient(host, port)
        hello = json.loads(anonymous.recv_text())
        checker.check(hello.get("type") == "hello", "收到 hello 帧", hello)
        denied = call(anonymous, "ItemService", "GetCurrency", build_currency_request(args.steam_id, []))
        checker.check(denied.get("error", {}).get("code") == 40100, "未登录调用返回 40100", denied)
        anonymous.close()

        print("== 3. WebSocket 握手 + auth 拿 token ==")
        client = WebSocketClient(host, port)
        hello = json.loads(client.recv_text())
        checker.check(hello.get("type") == "hello", "收到 hello 帧", hello)

        client.send_text(json.dumps({"type": "auth", "ticket": "mock:{}".format(args.steam_id)}))
        auth = json.loads(client.recv_text())
        checker.check(auth.get("type") == "auth_ok", "auth 成功", auth)
        token = auth.get("token", "")
        checker.check(token.count(".") == 2, "拿到 JWT", token[:24])
        if not token:
            return 1

        # 用握手期 token 的第二种接入方式
        token_client = WebSocketClient(host, port, path="/?token=" + token)
        token_hello = json.loads(token_client.recv_text())
        checker.check(token_hello.get("authenticated") is True, "握手携带 token 直接认证", token_hello)
        token_client.close()

        print("== 4. 经网关转发 gRPC：GetCurrency ==")
        baseline = call(client, "ItemService", "GetCurrency", build_currency_request(args.steam_id, []))
        checker.check("error" not in baseline, "GetCurrency 调用成功", baseline)
        before = parse_currency_response(baseline["payload"]) if "payload" in baseline else {"balances": {}}
        checker.check(before["error_code"] == 0, "GetCurrency error_code=0", before)
        gold_before = before["balances"].get("gold", 0)

        # 记录基线，断言一律看增量，保证重复运行脚本时结论不受历史数据影响
        baseline_inventory = parse_inventory_response(
            call(client, "ItemService", "GetInventory", build_inventory_request(args.steam_id))["payload"])
        stack_before = sum(item["stack_count"] for item in baseline_inventory["items"]
                           if item["item_id"] == 1001)

        print("== 5. GrantItems 幂等（同一个 settlement_id 发两次）==")
        run_tag = str(int(time.time()))
        grant_key = "settlement:e2e:" + run_tag
        grant_payload = build_grant_request(
            args.steam_id, grant_key, "爬塔", "settlement:" + run_tag,
            items=[(1001, 2, 0, 0), (2001, 1, 1, 0)],
            currencies=[("gold", 500)],
        )
        first = call(client, "ItemService", "GrantItems", grant_payload)
        checker.check("error" not in first, "第一次发奖返回 result", first)
        first_result = parse_grant_response(first["payload"])
        checker.check(first_result["error_code"] == 0, "第一次发奖 error_code=0", first_result)
        checker.check(len(first_result["instance_ids"]) == 2, "生成 2 个道具实例", first_result["instance_ids"])

        second = call(client, "ItemService", "GrantItems", grant_payload)
        second_result = parse_grant_response(second["payload"])
        checker.check(second_result["error_code"] == 0, "重复发奖 error_code=0", second_result)
        checker.check(second_result["operation_id"] == first_result["operation_id"],
                      "重复发奖返回同一 operation_id",
                      (first_result["operation_id"], second_result["operation_id"]))
        checker.check(second_result["instance_ids"] == first_result["instance_ids"],
                      "重复发奖返回同一批 instance_ids", second_result["instance_ids"])

        print("== 6. 校验只落库一次 ==")
        inventory = call(client, "ItemService", "GetInventory", build_inventory_request(args.steam_id))
        snapshot = parse_inventory_response(inventory["payload"])
        checker.check(snapshot["error_code"] == 0, "GetInventory error_code=0", snapshot["error_code"])
        gold_after = snapshot["currencies"].get("gold", 0)
        checker.check(gold_after == gold_before + 500, "金币只增加一次 500",
                      (gold_before, gold_after))
        stack_total = sum(item["stack_count"] for item in snapshot["items"] if item["item_id"] == 1001)
        checker.check(stack_total == stack_before + 2, "道具 1001 只增加 2（未重复发放）",
                      (stack_before, stack_total))

        print("== 7. 同一幂等键换参数应返回 4107 ==")
        conflict_payload = build_grant_request(
            args.steam_id, grant_key, "爬塔", "settlement:" + run_tag,
            items=[(1001, 9, 0, 0)], currencies=[],
        )
        conflict = call(client, "ItemService", "GrantItems", conflict_payload)
        conflict_result = parse_grant_response(conflict["payload"])
        checker.check(conflict_result["error_code"] == 4107, "参数不一致返回 4107", conflict_result["error_code"])

        print("== 8. 请求 id 重放应被网关拒绝 ==")
        replay_id = str(uuid.uuid4())
        replay_message = {
            "type": "call",
            "id": replay_id,
            "service": "ItemService",
            "method": "GetCurrency",
            "payload": base64.b64encode(build_currency_request(args.steam_id, [])).decode(),
        }
        client.send_text(json.dumps(replay_message))
        json.loads(client.recv_text())
        client.send_text(json.dumps(replay_message))
        replay = json.loads(client.recv_text())
        checker.check(replay.get("type") == "error" and replay.get("code") == 40900,
                      "重放请求返回 40900", replay)

        print("== 9. ConsumeItems 幂等（同一个 craft 单号扣两次）==")
        consume_key = "craft:e2e:" + run_tag
        consume_payload = build_consume_request(
            args.steam_id, consume_key, "合成", "craft:" + run_tag, items=[(1001, 1)]
        )
        consume_first = parse_consume_response(call(client, "ItemService", "ConsumeItems", consume_payload)["payload"])
        checker.check(consume_first["error_code"] == 0, "第一次扣道具成功", consume_first)
        consume_second = parse_consume_response(call(client, "ItemService", "ConsumeItems", consume_payload)["payload"])
        checker.check(consume_second["error_code"] == 0, "重复扣道具返回成功（幂等）", consume_second)
        checker.check(consume_second["operation_id"] == consume_first["operation_id"],
                      "重复扣道具 operation_id 一致", (consume_first, consume_second))

        inventory_after = parse_inventory_response(
            call(client, "ItemService", "GetInventory", build_inventory_request(args.steam_id))["payload"])
        stack_after = sum(item["stack_count"] for item in inventory_after["items"] if item["item_id"] == 1001)
        checker.check(stack_after == stack_before + 1, "道具 1001 只被扣减一次",
                      (stack_before, stack_after))

        print("== 10. 道具不足应返回 4102 ==")
        insufficient_payload = build_consume_request(
            args.steam_id, "craft:e2e:short:" + run_tag, "合成", "craft:short", items=[(9999, 5)]
        )
        insufficient = parse_consume_response(
            call(client, "ItemService", "ConsumeItems", insufficient_payload)["payload"])
        checker.check(insufficient["error_code"] == 4102, "道具不足返回 4102", insufficient["error_code"])

        if start_mode:
            print("== 11. 身份一致性：请求体冒充其他 steam_id 应被拒绝 ==")
            identity_cases = [
                ("CharacterGrowthService", "GetPlayerInfo", build_steam_request(other_steam_id)),
                ("TowerClimbService", "GetTowerProgress", build_steam_request(other_steam_id)),
                ("SkillSystemService", "GetPlayerSkills", build_steam_request(other_steam_id)),
                ("SkillResonanceService", "GetResonanceList", build_steam_request(other_steam_id)),
                ("SeasonService", "GetSeasonSnapshot",
                 build_season_request(other_steam_id, SEASON_ID)),
                ("ItemService", "GetCurrency", build_currency_request(other_steam_id, [])),
            ]
            for service, method, payload in identity_cases:
                denied = call(client, service, method, payload)
                error = denied.get("error") or {}
                message = str(error.get("message", ""))
                checker.check("error" in denied and ("不一致" in message or "PERMISSION_DENIED" in message),
                              "{} 拒绝越权 steam_id".format(service), error)

            own = call(client, "CharacterGrowthService", "GetPlayerInfo",
                       build_steam_request(args.steam_id))
            checker.check("payload" in own and parse_error_code(own["payload"]) == 0,
                          "本人身份查询正常（对照组）", own)

            print("== 12. 赛季重置编排：第 7 步下游不可达时停在 6 步 ==")
            season_binary = os.path.join(args.bin_dir, "SeasonService")
            # 先停掉常规配置的 Season，再用“第 7 步下游不可达”的配置带环境变量重启
            season_entry = processes[-1]
            stop_process(season_entry)
            processes.remove(season_entry)
            config_dead = write_season_config(os.path.join(log_dir, "season-config-dead.json"),
                                              args.config, "127.0.0.1:18004")
            config_ok = write_season_config(os.path.join(log_dir, "season-config-ok.json"),
                                            args.config, "127.0.0.1:8004")
            reset_env = {
                "ENDLESS_TOWER_SEASON_RESET_ON_START": "1",
                "ENDLESS_TOWER_SEASON_RESET_SEASON_ID": str(SEASON_ID),
            }

            season_entry = start_service(season_binary, config_dead, log_dir, reset_env)
            processes.append(season_entry)
            checker.check(wait_port("127.0.0.1", 8005, 20), "SeasonService 监听 8005")
            progress = wait_season_progress(SEASON_ID, "failed", 40)
            checker.check(progress.get("last_step") == 6,
                          "失败后编排进度停在 6（第 7 步共鸣不可达）", progress)
            checker.check(mysql_scalar(
                "SELECT season_level FROM player_character WHERE steam_id={}".format(args.steam_id)) == "0",
                "第 4 步已清零赛季巅峰等级")
            checker.check(mysql_scalar(
                "SELECT current_floor FROM player_tower_progress WHERE steam_id={}".format(
                    args.steam_id)) == "37",
                "第 8 步未执行，爬塔进度保持 37")
            checker.check(mysql_scalar(
                "SELECT season_id FROM resonance_codex WHERE steam_id={} AND codex_id=1".format(
                    args.steam_id)) == str(SEASON_ID),
                "第 7 步未执行，图鉴赛季标记保持")
            checker.check(mysql_scalar(
                "SELECT current_exp FROM player_proficiency WHERE steam_id={} AND skill_id=5001".format(
                    args.steam_id)) == "0",
                "第 5 步已重置赛季技能熟练度")
            checker.check(mysql_scalar(
                "SELECT season_level FROM player_character WHERE steam_id={}".format(
                    bystander_steam_id)) == "20",
                "非赛季参与者不被重置")
            checker.check(redis_get("season:state:{}".format(SEASON_ID)) == "3",
                          "失败后赛季保持结算中(3)")
            stop_process(season_entry)
            processes.remove(season_entry)

            print("== 13. 续跑：修复路由后从第 7 步继续 ==")
            # 哨兵：已完成步骤若被重复执行，season_level 会被再次清零
            mysql_exec("UPDATE player_character SET season_level=25 WHERE steam_id={}".format(
                args.steam_id))
            season_entry = start_service(season_binary, config_ok, log_dir, reset_env)
            processes.append(season_entry)
            checker.check(wait_port("127.0.0.1", 8005, 20), "SeasonService 重启监听 8005")
            progress = wait_season_progress(SEASON_ID, "completed", 40)
            checker.check(progress.get("last_step") == 9, "续跑完成到第 9 步", progress)
            checker.check(mysql_scalar(
                "SELECT season_level FROM player_character WHERE steam_id={}".format(args.steam_id)) == "25",
                "已完成的第 4 步不重复执行（续跑不回头）")
            checker.check(mysql_scalar(
                "SELECT current_floor FROM player_tower_progress WHERE steam_id={}".format(
                    args.steam_id)) == "1",
                "第 8 步续跑后爬塔进度归 1")
            checker.check(mysql_scalar(
                "SELECT season_id FROM resonance_codex WHERE steam_id={} AND codex_id=1".format(
                    args.steam_id)) == "0",
                "第 7 步续跑后图鉴赛季标记清零")
            claim_total = int(mysql_scalar(
                "SELECT COUNT(*) FROM season_reward_claims WHERE season_id={}".format(SEASON_ID)))
            checker.check(claim_total >= 2, "第 3 步按排名生成领奖单", claim_total)
            checker.check(redis_get("season:state:{}".format(SEASON_ID)) == "4", "旧赛季已重置(4)")
            checker.check(redis_get("season:state:{}".format(NEXT_SEASON_ID)) == "1", "新赛季已开启(1)")
            checker.check(int(mysql_scalar(
                "SELECT COUNT(*) FROM season_points WHERE season_id={}".format(NEXT_SEASON_ID))) >= 2,
                "新赛季为参与者初始化积分行")

            print("== 14. 重复执行只生效一次 ==")
            mysql_exec("UPDATE player_character SET season_level=42 WHERE steam_id={}".format(
                args.steam_id))
            mysql_exec("UPDATE player_tower_progress SET current_floor=9 WHERE steam_id={}".format(
                args.steam_id))
            claims_before = int(mysql_scalar(
                "SELECT COUNT(*) FROM season_reward_claims WHERE season_id={}".format(SEASON_ID)))

            stop_process(season_entry)
            processes.remove(season_entry)
            # 只删编排进度、保留每步幂等键：重跑应全部命中幂等，不产生二次副作用
            redis_cli("DEL", "season:reset:{}:progress".format(SEASON_ID))
            season_entry = start_service(season_binary, config_ok, log_dir, reset_env)
            processes.append(season_entry)
            checker.check(wait_port("127.0.0.1", 8005, 20), "SeasonService 再次启动监听 8005")
            progress = wait_season_progress(SEASON_ID, "completed", 40)
            checker.check(progress.get("last_step") == 9, "重跑编排走完全部步骤", progress)
            checker.check(mysql_scalar(
                "SELECT season_level FROM player_character WHERE steam_id={}".format(args.steam_id)) == "42",
                "重跑不再次清零巅峰等级（幂等命中）")
            checker.check(mysql_scalar(
                "SELECT current_floor FROM player_tower_progress WHERE steam_id={}".format(
                    args.steam_id)) == "9",
                "重跑不再次重置爬塔进度")
            checker.check(redis_cli("HEXISTS", "season:reset:{}:4".format(SEASON_ID),
                                    str(args.steam_id)).stdout.strip() == "1",
                          "第 4 步玩家幂等键已写入 season:reset:{season_id}:4")
            checker.check(int(mysql_scalar(
                "SELECT COUNT(*) FROM season_reward_claims WHERE season_id={}".format(SEASON_ID)))
                == claims_before, "领奖单不重复生成")

            print("== 15. 领奖幂等（ClaimReward 以 claim_id 去重）==")
            instances_before = int(mysql_scalar(
                "SELECT COUNT(*) FROM item_instance WHERE steam_id={} AND item_id=9001".format(
                    args.steam_id)))
            claim_id = "e2e-claim-{}".format(run_tag)
            claim_payload = build_claim_request(args.steam_id, SEASON_ID, 1001, claim_id)
            first_claim = parse_claim_response(
                call(client, "SeasonService", "ClaimReward", claim_payload)["payload"])
            checker.check(first_claim["error_code"] == 0 and first_claim["claim_state"] == 2,
                          "首次领奖成功", first_claim)
            second_claim = parse_claim_response(
                call(client, "SeasonService", "ClaimReward", claim_payload)["payload"])
            checker.check(second_claim["error_code"] == 0, "重复领奖返回成功（幂等）", second_claim)
            checker.check(second_claim["delivery_ref"] != ""
                          and second_claim["delivery_ref"] == first_claim["delivery_ref"],
                          "重复领奖返回同一 delivery_ref", (first_claim, second_claim))
            checker.check(int(mysql_scalar(
                "SELECT COUNT(*) FROM item_instance WHERE steam_id={} AND item_id=9001".format(
                    args.steam_id))) == instances_before + 1,
                "奖励道具只发放一次")
            checker.check(mysql_scalar(
                "SELECT claim_state FROM season_reward_claims WHERE steam_id={} AND season_id={}"
                " AND reward_id=1001".format(args.steam_id, SEASON_ID)) == "2",
                "领奖记录状态回写为已领取(2)")

            stop_process(season_entry)
            processes.remove(season_entry)

            print("== 16. 角色成长纵切：查询→升级→加点→重置（重复请求只生效一次）==")
            growth_steam = args.steam_id + 3
            growth_client = WebSocketClient(host, port)
            json.loads(growth_client.recv_text())
            growth_client.send_text(json.dumps({"type": "auth", "ticket": "mock:{}".format(growth_steam)}))
            growth_auth = json.loads(growth_client.recv_text())
            checker.check(growth_auth.get("type") == "auth_ok",
                          "新角色 {} 登录成功".format(growth_steam), growth_auth)

            mysql_exec("DELETE FROM player_character WHERE steam_id={}".format(growth_steam))
            redis_cli("DEL", "cache:player_character:{}".format(growth_steam))
            redis_delete("levelup:{}:*".format(growth_steam))

            info = parse_player_info(
                call(growth_client, "CharacterGrowthService", "GetPlayerInfo",
                     build_steam_request(growth_steam))["payload"])
            checker.check(info["error_code"] == 0 and info["base_level"] == 1
                          and info["available_points"] == 0,
                          "首次查询自动建档（1 级、0 属性点）", info)
            cache_ttl = redis_cli("TTL", "cache:player_character:{}".format(growth_steam)).stdout.strip()
            checker.check(cache_ttl.isdigit() and int(cache_ttl) > 0,
                          "查询后 cache-aside 回填 Redis（TTL>0）", cache_ttl)

            levelup_payload = build_levelup_request(growth_steam, 0, 10 ** 12)
            levelup = parse_levelup(
                call(growth_client, "CharacterGrowthService", "LevelUp", levelup_payload)["payload"])
            checker.check(levelup["error_code"] == 0 and levelup["new_level"] == 100
                          and levelup["points_gained"] == 495,
                          "升级采用数值基线：1~100 级每级 5 点，满级共 495 点", levelup)
            checker.check(redis_cli("EXISTS", "cache:player_character:{}".format(
                growth_steam)).stdout.strip() == "0", "写操作后缓存已失效（删除而非更新）")

            info = parse_player_info(
                call(growth_client, "CharacterGrowthService", "GetPlayerInfo",
                     build_steam_request(growth_steam))["payload"])
            checker.check(info["base_level"] == 100 and info["available_points"] == 495,
                          "升级后重新查询拿到最新等级与点数", info)

            replay = parse_levelup(
                call(growth_client, "CharacterGrowthService", "LevelUp", levelup_payload)["payload"])
            checker.check(replay["new_level"] == 100 and replay["points_gained"] == 495,
                          "重复升级请求返回同一结果（levelup:* 幂等）", replay)
            info = parse_player_info(
                call(growth_client, "CharacterGrowthService", "GetPlayerInfo",
                     build_steam_request(growth_steam))["payload"])
            checker.check(info["available_points"] == 495,
                          "重复升级请求不重复发放属性点", info)

            for attribute_type, points in (("strength", 200), ("agility", 150)):
                allocated = parse_error_code(
                    call(growth_client, "CharacterGrowthService", "AllocateAttribute",
                         build_allocate_request(growth_steam, attribute_type, points))["payload"])
                checker.check(allocated == 0, "加点 {} {} 点成功".format(attribute_type, points), allocated)

            info = parse_player_info(
                call(growth_client, "CharacterGrowthService", "GetPlayerInfo",
                     build_steam_request(growth_steam))["payload"])
            checker.check(info["strength"] == 200 and info["agility"] == 150
                          and info["available_points"] == 145,
                          "加点后属性与剩余点数正确", info)

            reset_code = parse_error_code(
                call(growth_client, "CharacterGrowthService", "ResetAttribute",
                     build_steam_request(growth_steam))["payload"])
            info = parse_player_info(
                call(growth_client, "CharacterGrowthService", "GetPlayerInfo",
                     build_steam_request(growth_steam))["payload"])
            checker.check(reset_code == 0 and info["available_points"] == 495
                          and info["strength"] == 0 and info["agility"] == 0,
                          "重置后属性清零且点数全额退回", info)

            reset_again = parse_error_code(
                call(growth_client, "CharacterGrowthService", "ResetAttribute",
                     build_steam_request(growth_steam))["payload"])
            info = parse_player_info(
                call(growth_client, "CharacterGrowthService", "GetPlayerInfo",
                     build_steam_request(growth_steam))["payload"])
            checker.check(reset_again == 0 and info["available_points"] == 495,
                          "重复重置只生效一次（点数不翻倍）", info)

            max_levelup = parse_levelup(
                call(growth_client, "CharacterGrowthService", "LevelUp",
                     build_levelup_request(growth_steam, 0, 10 ** 12 + 1))["payload"])
            checker.check(max_levelup["error_code"] != 0 and max_levelup["new_level"] == 100
                          and max_levelup["points_gained"] == 0,
                          "满级后继续升级被拒绝", max_levelup)
            growth_client.close()

            print("== 17. 技能系统纵切：列表→装备→升级→熟练度（重复升级只生效一次）==")
            skill_steam = args.steam_id + 4
            skill_client = WebSocketClient(host, port)
            json.loads(skill_client.recv_text())
            skill_client.send_text(json.dumps({"type": "auth", "ticket": "mock:{}".format(skill_steam)}))
            skill_auth = json.loads(skill_client.recv_text())
            checker.check(skill_auth.get("type") == "auth_ok",
                          "技能用例角色 {} 登录成功".format(skill_steam), skill_auth)

            skill_now = int(time.time())
            mysql_exec("DELETE FROM player_skills WHERE steam_id={}".format(skill_steam))
            mysql_exec("DELETE FROM player_proficiency WHERE steam_id={}".format(skill_steam))
            mysql_exec(
                "INSERT INTO player_skills (steam_id, skill_id, level, proficiency, is_equipped,"
                " slot_index, unlock_time) VALUES ({0},1,1,0,0,0,{1}), ({0},2,1,0,0,0,{1}),"
                " ({0},3,1,0,0,0,{1})".format(skill_steam, skill_now))
            redis_delete("skill:upgrade:{}:*".format(skill_steam))

            listing = parse_skills(
                call(skill_client, "SkillSystemService", "GetPlayerSkills",
                     build_steam_request(skill_steam))["payload"])

            def skill_row(listing_data, skill_id):
                for row in listing_data["skills"]:
                    if row["skill_id"] == skill_id:
                        return row
                return None

            checker.check(listing["error_code"] == 0 and len(listing["skills"]) == 3,
                          "技能列表返回 3 个已拥有技能", listing)
            checker.check(skill_row(listing, 1)["level"] == 1
                          and not skill_row(listing, 1)["is_equipped"],
                          "初始技能 1 级且未装备", skill_row(listing, 1))

            equip_code = parse_error_code(
                call(skill_client, "SkillSystemService", "EquipSkill",
                     build_equip_skill_request(skill_steam, 1, 0, True))["payload"])
            listing = parse_skills(
                call(skill_client, "SkillSystemService", "GetPlayerSkills",
                     build_steam_request(skill_steam))["payload"])
            checker.check(equip_code == 0 and skill_row(listing, 1)["is_equipped"]
                          and skill_row(listing, 1)["slot_index"] == 0,
                          "装备技能到 0 号槽位", skill_row(listing, 1))

            upgrade_payload = build_upgrade_skill_request(skill_steam, 1, 1)
            upgrade = parse_upgrade_skill(
                call(skill_client, "SkillSystemService", "UpgradeSkill", upgrade_payload)["payload"])
            checker.check(upgrade["error_code"] == 0 and upgrade["new_level"] == 2,
                          "技能升级 1→2", upgrade)
            listing = parse_skills(
                call(skill_client, "SkillSystemService", "GetPlayerSkills",
                     build_steam_request(skill_steam))["payload"])
            checker.check(skill_row(listing, 1)["level"] == 2, "升级结果已落库", skill_row(listing, 1))

            replay = parse_upgrade_skill(
                call(skill_client, "SkillSystemService", "UpgradeSkill", upgrade_payload)["payload"])
            listing = parse_skills(
                call(skill_client, "SkillSystemService", "GetPlayerSkills",
                     build_steam_request(skill_steam))["payload"])
            checker.check(replay["error_code"] == 0 and replay["new_level"] == 2
                          and skill_row(listing, 1)["level"] == 2,
                          "重复升级请求只生效一次（skill:upgrade:* 幂等）", replay)
            checker.check(redis_cli("EXISTS", "skill:upgrade:{}:1:1".format(
                skill_steam)).stdout.strip() == "1", "升级幂等键已写入 Redis")

            proficiency = parse_proficiency(
                call(skill_client, "SkillSystemService", "UpdateProficiency",
                     build_proficiency_request(skill_steam, 1, 250))["payload"])
            checker.check(proficiency["error_code"] == 0 and proficiency["proficiency_level"] == 2
                          and proficiency["current_exp"] == 150,
                          "熟练度累加后升到 2 级（余 150 经验）", proficiency)

            proficiency_query = parse_proficiency(
                call(skill_client, "SkillSystemService", "UpdateProficiency",
                     build_proficiency_request(skill_steam, 1, 0))["payload"])
            checker.check(proficiency_query["proficiency_level"] == 2
                          and proficiency_query["current_exp"] == 150,
                          "熟练度查询（exp=0）返回当前等级与经验", proficiency_query)
            listing = parse_skills(
                call(skill_client, "SkillSystemService", "GetPlayerSkills",
                     build_steam_request(skill_steam))["payload"])
            checker.check(skill_row(listing, 1)["proficiency"] == 2,
                          "技能列表同步展示熟练度等级", skill_row(listing, 1))

            unequip_code = parse_error_code(
                call(skill_client, "SkillSystemService", "EquipSkill",
                     build_equip_skill_request(skill_steam, 1, 0, False))["payload"])
            listing = parse_skills(
                call(skill_client, "SkillSystemService", "GetPlayerSkills",
                     build_steam_request(skill_steam))["payload"])
            checker.check(unequip_code == 0 and not skill_row(listing, 1)["is_equipped"],
                          "卸下技能（幂等）", skill_row(listing, 1))

            bad_slot = parse_error_code(
                call(skill_client, "SkillSystemService", "EquipSkill",
                     build_equip_skill_request(skill_steam, 1, 6, True))["payload"])
            checker.check(bad_slot != 0, "槽位越界被拒绝", bad_slot)

            not_owned = parse_error_code(
                call(skill_client, "SkillSystemService", "UpgradeSkill",
                     build_upgrade_skill_request(skill_steam, 99, 1))["payload"])
            checker.check(not_owned != 0, "未拥有的技能不能升级", not_owned)

            mysql_exec("UPDATE player_skills SET level=20 WHERE steam_id={} AND skill_id=1".format(
                skill_steam))
            max_upgrade = parse_upgrade_skill(
                call(skill_client, "SkillSystemService", "UpgradeSkill",
                     build_upgrade_skill_request(skill_steam, 1, 20))["payload"])
            checker.check(max_upgrade["error_code"] != 0 and max_upgrade["new_level"] == 20,
                          "达到技能等级上限后拒绝升级", max_upgrade)
            skill_client.close()

            print("== 18. 爬塔纵切：进度→生成→上报布局→结算→断点续爬→重置 ==")
            tower_steam = args.steam_id + 5
            tower_client = WebSocketClient(host, port)
            json.loads(tower_client.recv_text())
            tower_client.send_text(json.dumps({"type": "auth", "ticket": "mock:{}".format(tower_steam)}))
            tower_auth = json.loads(tower_client.recv_text())
            checker.check(tower_auth.get("type") == "auth_ok",
                          "爬塔用例角色 {} 登录成功".format(tower_steam), tower_auth)

            mysql_exec("DELETE FROM player_tower_progress WHERE steam_id={}".format(tower_steam))
            mysql_exec("DELETE FROM player_character WHERE steam_id={}".format(tower_steam))
            redis_delete("tower:*{}*".format(tower_steam))

            def tower_get_progress():
                return parse_tower_progress(
                    call(tower_client, "TowerClimbService", "GetTowerProgress",
                         build_tower_progress_request(tower_steam))["payload"])

            def tower_call(service_method, payload):
                return call(tower_client, "TowerClimbService", service_method, payload)

            progress = tower_get_progress()
            checker.check(progress["error_code"] == 0 and progress["current_floor"] == 1
                          and progress["highest_floor"] == 0 and not progress["in_progress"],
                          "首次查询进度自动建档（1 层、未进行中）", progress)

            generated = parse_generate_floor(
                tower_call("GenerateFloor", build_generate_floor_request(tower_steam, 1, 1))["payload"])
            expected_seed = (1 * 2654435761) & 0xFFFFFFFF
            checker.check(generated["error_code"] == 0 and generated["floor_seed"] == expected_seed,
                          "生成第 1 层返回确定性种子", generated)
            checker.check(len(generated["monster_pool"]) > 0 and generated["monster_budget"] > 0,
                          "生成参数包含怪物池与怪物预算", generated)
            checker.check(len(generated["params_digest"]) == 64 and generated["pcg_version"] == 1,
                          "生成参数包含参数摘要与 PCG 版本", generated)
            checker.check(generated["difficulty_delta"] == 0 and generated["difficulty"] == 100,
                          "等级=层数时难度偏移为 0", generated)

            bad_seed = parse_error_code(
                tower_call("ReportFloorLayout",
                           build_report_layout_request(tower_steam, 1, expected_seed + 1, "bad"))["payload"])
            checker.check(bad_seed == 4008, "上报布局种子不一致被拒绝(4008)", bad_seed)

            report_code = parse_error_code(
                tower_call("ReportFloorLayout",
                           build_report_layout_request(tower_steam, 1, expected_seed,
                                                       "e2e-layout-digest"))["payload"])
            checker.check(report_code == 0, "上报布局摘要成功", report_code)

            gold_before = 0
            currency = parse_currency_response(
                call(tower_client, "ItemService", "GetCurrency",
                     build_currency_request(tower_steam, ["gold"]))["payload"])
            gold_before = currency["balances"].get("gold", 0)

            # 战斗服务与爬塔同进程：Begin -> Submit 产出 settlement_id -> Complete 消费
            begin = parse_begin_combat(
                call(tower_client, "CombatService", "BeginCombat",
                     build_begin_combat_request(tower_steam, 1, expected_seed,
                                                generated["params_digest"], generated["difficulty"],
                                                1))["payload"])
            checker.check(begin["error_code"] == 0 and begin["combat_id"] != ""
                          and begin["expire_at"] > begin["server_time"],
                          "BeginCombat 生成 combat_id 与过期时间", begin)

            submit = parse_submit_combat(
                call(tower_client, "CombatService", "SubmitCombatResult",
                     build_submit_combat_request(tower_steam, begin["combat_id"], 1, expected_seed,
                                                 True, False, 5000, 1000, 0,
                                                 "e2e-layout-digest"))["payload"])
            settlement_id = submit["settlement_id"]
            checker.check(submit["error_code"] == 0 and len(settlement_id) == 36
                          and submit["currency_reward"] == 50 and submit["exp_reward"] == 100,
                          "SubmitCombatResult 产出 settlement_id 与服务端奖励", submit)

            resubmit = parse_submit_combat(
                call(tower_client, "CombatService", "SubmitCombatResult",
                     build_submit_combat_request(tower_steam, begin["combat_id"], 1, expected_seed,
                                                 True, False, 5000, 1000, 0,
                                                 "e2e-layout-digest"))["payload"])
            checker.check(resubmit["error_code"] == 0 and resubmit["settlement_id"] == settlement_id,
                          "重复 Submit 返回同一 settlement_id（不重复出单）", resubmit)

            completed = parse_complete_floor(
                tower_call("CompleteFloor",
                           build_complete_floor_request(tower_steam, 1, settlement_id))["payload"])
            checker.check(completed["error_code"] == 0 and completed["new_floor"] == 2
                          and completed["exp_gained"] == 100,
                          "结算第 1 层成功并推进到第 2 层", completed)

            replay = parse_complete_floor(
                tower_call("CompleteFloor",
                           build_complete_floor_request(tower_steam, 1, settlement_id))["payload"])
            checker.check(replay["error_code"] == 0 and replay["new_floor"] == 2
                          and replay["items_gained_count"] == completed["items_gained_count"],
                          "重复结算返回同一结果（settlement_id 幂等）", replay)

            currency = parse_currency_response(
                call(tower_client, "ItemService", "GetCurrency",
                     build_currency_request(tower_steam, ["gold"]))["payload"])
            gold_after = currency["balances"].get("gold", 0)
            checker.check(gold_after == gold_before + 50,
                          "首通奖励通过 ItemService 发放且只发一次", (gold_before, gold_after))

            checker.check(redis_cli("EXISTS", "tower:layout:{}:1".format(
                tower_steam)).stdout.strip() == "0", "结算后布局摘要凭据已失效")

            queried = parse_get_settlement(
                call(tower_client, "CombatService", "GetCombatSettlement",
                     build_get_settlement_request(tower_steam, settlement_id))["payload"])
            checker.check(queried["error_code"] == 0
                          and queried["settlement"].get("settlement_id") == settlement_id
                          and queried["settlement"].get("currency_reward") == 50,
                          "GetCombatSettlement 可查询结算单", queried)

            forged = parse_complete_floor(
                tower_call("CompleteFloor",
                           build_complete_floor_request(
                               tower_steam, 1, "00000000-0000-4000-8000-000000000000"))["payload"])
            checker.check(forged["error_code"] == 4010, "伪造 settlement_id 被拒绝(4010)", forged)

            # 用 1 层凭据结算 2 层：该层从未 Begin，属于“未 Begin 直接 Complete”
            not_begun = parse_complete_floor(
                tower_call("CompleteFloor",
                           build_complete_floor_request(tower_steam, 2, settlement_id))["payload"])
            checker.check(not_begun["error_code"] == 4010,
                          "未 Begin 直接 Complete 被拒绝(4010)", not_begun)

            generated2 = parse_generate_floor(
                tower_call("GenerateFloor", build_generate_floor_request(tower_steam, 2, 1))["payload"])
            no_layout_begin = parse_begin_combat(
                call(tower_client, "CombatService", "BeginCombat",
                     build_begin_combat_request(tower_steam, 2, generated2["floor_seed"],
                                                generated2["params_digest"], generated2["difficulty"],
                                                1))["payload"])
            checker.check(no_layout_begin["error_code"] == 4008,
                          "未上报布局不能 BeginCombat(4008)", no_layout_begin)

            empty_settlement = parse_error_code(
                tower_call("CompleteFloor",
                           build_complete_floor_request(tower_steam, 2, ""))["payload"])
            checker.check(empty_settlement == 4010, "缺少结算凭据被拒绝(4010)", empty_settlement)

            save_code = parse_error_code(
                tower_call("SaveProgress", build_save_progress_request(tower_steam, 2))["payload"])
            progress = tower_get_progress()
            checkpoint = redis_get("tower:checkpoint:{}".format(tower_steam))
            checker.check(save_code == 0 and progress["current_floor"] == 2 and progress["in_progress"],
                          "保存断点后进度为第 2 层，in_progress=true", progress)
            checker.check(checkpoint != "" and json.loads(checkpoint).get("floor") == 2
                          and json.loads(checkpoint).get("room") == 0,
                          "层+房间检查点写入 Redis", checkpoint)

            resumed = parse_generate_floor(
                tower_call("GenerateFloor", build_generate_floor_request(tower_steam, 2, 1))["payload"])
            checker.check(resumed["error_code"] == 0 and resumed["floor_number"] == 2
                          and resumed["difficulty_delta"] == 1,
                          "断点续爬生成第 2 层，难度 +1%", resumed)

            skip_floor = parse_error_code(
                tower_call("GenerateFloor", build_generate_floor_request(tower_steam, 5, 1))["payload"])
            checker.check(skip_floor == 4007, "跳层生成被拒绝(4007)", skip_floor)

            # 重置走 SeasonService 编排第 8 步（ResetSeasonProgress 仅限内部调用）
            reset_season_id = 99
            mysql_exec("DELETE FROM season_points WHERE season_id IN ({},{})".format(
                reset_season_id, reset_season_id + 1))
            mysql_exec("DELETE FROM season_reward_claims WHERE season_id IN ({},{})".format(
                reset_season_id, reset_season_id + 1))
            mysql_exec("INSERT INTO season_points (steam_id, season_id, points, update_time)"
                       " VALUES ({},{},100,{})".format(tower_steam, reset_season_id, int(time.time())))
            redis_delete("season:reset:{}:*".format(reset_season_id))
            redis_delete("season:state:{}".format(reset_season_id))
            redis_delete("season:state:{}".format(reset_season_id + 1))

            reset_config = write_season_config(os.path.join(log_dir, "tower-season-config.json"),
                                               args.config, "127.0.0.1:8004")
            reset_entry = start_service(
                os.path.join(args.bin_dir, "SeasonService"), reset_config, log_dir,
                {"ENDLESS_TOWER_SEASON_RESET_ON_START": "1",
                 "ENDLESS_TOWER_SEASON_RESET_SEASON_ID": str(reset_season_id)})
            processes.append(reset_entry)
            checker.check(wait_port("127.0.0.1", 8005, 20), "重置用 SeasonService 监听 8005")
            reset_progress = wait_season_progress(reset_season_id, "completed", 40)
            checker.check(reset_progress.get("last_step") == 9,
                          "赛季编排完成（含第 8 步爬塔重置）", reset_progress)

            progress = tower_get_progress()
            checkpoint = redis_get("tower:checkpoint:{}".format(tower_steam))
            checker.check(progress["current_floor"] == 1 and not progress["in_progress"],
                          "赛季重置后 current_floor=1、in_progress=false", progress)
            checker.check(checkpoint == "", "赛季重置同时清除层+房间检查点", checkpoint)
            checker.check(mysql_scalar(
                "SELECT highest_floor FROM player_tower_progress WHERE steam_id={}".format(
                    tower_steam)) == "1", "全时段最高层保留（不随赛季清空）")

            stop_process(reset_entry)
            processes.remove(reset_entry)
            redis_delete("season:reset:{}:*".format(reset_season_id))
            redis_delete("season:state:*")
            redis_delete("season:current_id")
            tower_client.close()

            print("== 19. 技能共鸣纵切：列表→解锁→装备→基础/进阶/终极→槽位上限→幂等 ==")
            resonance_steam = args.steam_id + 6
            resonance_client = WebSocketClient(host, port)
            json.loads(resonance_client.recv_text())
            resonance_client.send_text(json.dumps({"type": "auth", "ticket": "mock:{}".format(
                resonance_steam)}))
            resonance_auth = json.loads(resonance_client.recv_text())
            checker.check(resonance_auth.get("type") == "auth_ok",
                          "共鸣用例角色 {} 登录成功".format(resonance_steam), resonance_auth)

            res_now = int(time.time())
            mysql_exec("DELETE FROM player_resonance WHERE steam_id={}".format(resonance_steam))
            mysql_exec("DELETE FROM resonance_codex WHERE steam_id={}".format(resonance_steam))
            mysql_exec("DELETE FROM player_skills WHERE steam_id={}".format(resonance_steam))
            mysql_exec("DELETE FROM player_proficiency WHERE steam_id={}".format(resonance_steam))
            mysql_exec(
                "INSERT INTO player_skills (steam_id, skill_id, level, proficiency, is_equipped,"
                " slot_index, unlock_time) VALUES"
                " ({0},1,1,0,1,0,{1}), ({0},2,1,0,0,0,{1}), ({0},3,1,0,0,0,{1}),"
                " ({0},4,1,0,0,0,{1})".format(resonance_steam, res_now))
            redis_delete("resonance:*{}*".format(resonance_steam))

            def resonance_call(method, payload):
                return call(resonance_client, "SkillResonanceService", method, payload)

            def check_resonance_type():
                return parse_check_resonance(
                    resonance_call("CheckResonance",
                                   build_resonance_profile_request(resonance_steam))["payload"])

            listing = parse_resonance_list(
                resonance_call("GetResonanceList",
                               build_resonance_profile_request(resonance_steam))["payload"])
            checker.check(listing["error_code"] == 0 and len(listing["resonances"]) == 4,
                          "共鸣列表返回 4 个配置条目", listing)
            checker.check(all(not entry["unlocked"] for entry in listing["resonances"]),
                          "初始状态全部未解锁", listing["resonances"])

            basic = check_resonance_type()
            checker.check(basic["error_code"] == 0 and basic["resonance_type"] == 1,
                          "单技能（双标签）触发基础共鸣", basic)

            early_ultimate = parse_unlock_resonance(
                resonance_call("UnlockResonance",
                               build_unlock_resonance_request(resonance_steam, 201))["payload"])
            checker.check(early_ultimate["error_code"] == 4115,
                          "条件不满足时解锁终极共鸣被拒(4115)", early_ultimate)

            for skill_id, slot in ((2, 1), (3, 2)):
                equ = parse_error_code(
                    call(resonance_client, "SkillSystemService", "EquipSkill",
                         build_equip_skill_request(resonance_steam, skill_id, slot, True))["payload"])
                checker.check(equ == 0, "装备技能 {} 用于共鸣".format(skill_id), equ)

            advanced = check_resonance_type()
            checker.check(advanced["resonance_type"] == 2,
                          "三技能组合触发进阶共鸣", advanced)

            unlock_advanced = parse_unlock_resonance(
                resonance_call("UnlockResonance",
                               build_unlock_resonance_request(resonance_steam, 101,
                                                              "e2e-res-101-{}".format(run_tag)))["payload"])
            checker.check(unlock_advanced["error_code"] == 0 and unlock_advanced["unlocked"],
                          "解锁进阶共鸣", unlock_advanced)
            replay_unlock = parse_unlock_resonance(
                resonance_call("UnlockResonance",
                               build_unlock_resonance_request(resonance_steam, 101,
                                                              "e2e-res-101-{}".format(run_tag)))["payload"])
            checker.check(replay_unlock["error_code"] == 0 and replay_unlock["reset_state"] == 1,
                          "重复解锁按幂等键返回 reset_state=1", replay_unlock)

            equ4 = parse_error_code(
                call(resonance_client, "SkillSystemService", "EquipSkill",
                     build_equip_skill_request(resonance_steam, 4, 3, True))["payload"])
            checker.check(equ4 == 0, "装备第四技能凑齐终极标签", equ4)

            ultimate = check_resonance_type()
            checker.check(ultimate["resonance_type"] == 3,
                          "三标签一致触发终极共鸣", ultimate)

            for resonance_id in (1, 2, 201):
                unlocked = parse_unlock_resonance(
                    resonance_call("UnlockResonance",
                                   build_unlock_resonance_request(resonance_steam, resonance_id))["payload"])
                checker.check(unlocked["error_code"] == 0,
                              "解锁共鸣 {}".format(resonance_id), unlocked)

            for resonance_id, slot, priority in ((101, 0, 1), (201, 1, 2), (1, 2, 3)):
                equipped = parse_equip_resonance(
                    resonance_call("EquipResonance",
                                   build_equip_resonance_request(resonance_steam, resonance_id, slot,
                                                                 priority))["payload"])
                checker.check(equipped["error_code"] == 0,
                              "装备共鸣 {} 到槽位 {}".format(resonance_id, slot), equipped)

            overflow = parse_equip_resonance(
                resonance_call("EquipResonance",
                               build_equip_resonance_request(resonance_steam, 2, 3, 4))["payload"])
            checker.check(overflow["error_code"] == 4117,
                          "第 4 组共鸣被拒绝(4117)", overflow)

            replay_equip = parse_equip_resonance(
                resonance_call("EquipResonance",
                               build_equip_resonance_request(resonance_steam, 101, 0, 1))["payload"])
            checker.check(replay_equip["error_code"] == 0 and replay_equip["equipped_count"] == 3,
                          "重复装备幂等，槽位仍为 3 组", replay_equip)

            bonus = parse_resonance_bonus(
                resonance_call("GetResonanceBonus",
                               build_resonance_profile_request(resonance_steam))["payload"])
            checker.check(bonus["error_code"] == 0 and abs(bonus["total_bonus"] - 0.86) < 0.001,
                          "常驻增益=0.10+0.25+0.50+等级加成(0.01)", bonus)
            checker.check(redis_get("resonance:buff:{}".format(resonance_steam)) != "",
                          "常驻增益已落 Redis（属性表接入前作为接口）")

            codex = parse_resonance_codex(
                resonance_call("GetResonanceCodex",
                               build_resonance_profile_request(resonance_steam))["payload"])
            codex_ids = {entry["codex_id"] for entry in codex["entries"]}
            checker.check(codex["error_code"] == 0 and {1, 2, 101, 201}.issubset(codex_ids),
                          "图鉴登记全部已解锁共鸣", sorted(codex_ids))
            checker.check(all(entry["unlocked"] and entry["tags"] for entry in codex["entries"]),
                          "图鉴条目带标签快照且未锁定", codex["entries"])
            checker.check(all(entry["season_id"] == 1 for entry in codex["entries"]),
                          "图鉴记录解锁赛季", codex["entries"])

            resonance_client.close()

            print("== 20. 赛季积分与排行榜：加分→上限截断→榜单排序→任务→领奖幂等 ==")
            # 前面的编排用例结束后 Season 被停掉，这里用常规配置重新拉起（不触发重置）
            season_entry = start_service(season_binary, config_ok, log_dir)
            processes.append(season_entry)
            checker.check(wait_port("127.0.0.1", 8005, 20), "SeasonService 以常规配置启动")

            points_player = args.steam_id + 7
            task_player = args.steam_id + 8
            third_player = args.steam_id + 9

            # 复位赛季状态与榜单夹具（前面的编排用例把赛季推进到了结算/已重置）
            redis_cli("SET", "season:current_id", str(SEASON_ID))
            redis_cli("SET", "season:state:{}".format(SEASON_ID), "1")
            redis_cli("DEL", "leaderboard:season:{}".format(SEASON_ID),
                      "leaderboard:tower:{}".format(SEASON_ID))
            for pid in (points_player, task_player, third_player):
                redis_delete("season:points:daily:{}:*".format(pid))
                redis_delete("season:points:weekly:{}:*".format(pid))
                redis_delete("season:points:idem:{}:*".format(pid))
            mysql_exec("DELETE FROM season_points WHERE season_id={}".format(SEASON_ID))
            mysql_exec("DELETE FROM season_tasks WHERE steam_id IN ({},{},{})".format(
                points_player, task_player, third_player))
            mysql_exec(
                "DELETE FROM season_reward_claims WHERE season_id={} AND steam_id IN ({},{},{})".format(
                    SEASON_ID, points_player, task_player, third_player))

            pts_now = int(time.time())
            mysql_exec(
                "INSERT INTO season_points (steam_id, season_id, points, daily_points, weekly_points,"
                " rank_no, peak_level, highest_floor, reset_state, update_time) VALUES"
                " ({0},{3},250,0,0,0,10,40,0,{4}), ({1},{3},100,0,0,0,5,25,0,{4})".format(
                    task_player, third_player, points_player, SEASON_ID, pts_now))
            mysql_exec(
                "INSERT INTO player_tower_progress (steam_id, current_floor, highest_floor,"
                " total_play_time, total_defeats, last_save_time, in_progress) VALUES"
                " ({0},11,10,10,0,{3},0), ({1},41,40,10,0,{3},0), ({2},26,25,10,0,{3},0)"
                " ON DUPLICATE KEY UPDATE highest_floor=VALUES(highest_floor)".format(
                    points_player, task_player, third_player, pts_now))
            mysql_exec(
                "INSERT INTO season_tasks (steam_id, season_id, task_id, task_name, task_type,"
                " target_value, progress, completed, reward_id) VALUES"
                " ({0},{1},9001,'赛季爬塔 2 层',1,2,0,0,1003)".format(task_player, SEASON_ID))

            redis_cli("ZADD", "leaderboard:season:{}".format(SEASON_ID), "250", str(task_player))
            redis_cli("ZADD", "leaderboard:season:{}".format(SEASON_ID), "100", str(third_player))
            redis_cli("ZADD", "leaderboard:tower:{}".format(SEASON_ID), "40", str(task_player))
            redis_cli("ZADD", "leaderboard:tower:{}".format(SEASON_ID), "25", str(third_player))
            redis_cli("ZADD", "leaderboard:tower:{}".format(SEASON_ID), "10", str(points_player))

            points_client = WebSocketClient(host, port)
            json.loads(points_client.recv_text())
            points_client.send_text(json.dumps({"type": "auth", "ticket": "mock:{}".format(
                points_player)}))
            checker.check(json.loads(points_client.recv_text()).get("type") == "auth_ok",
                          "积分用例角色 {} 登录成功".format(points_player))

            task_client = WebSocketClient(host, port)
            json.loads(task_client.recv_text())
            task_client.send_text(json.dumps({"type": "auth", "ticket": "mock:{}".format(
                task_player)}))
            checker.check(json.loads(task_client.recv_text()).get("type") == "auth_ok",
                          "任务用例角色 {} 登录成功".format(task_player))

            raw_first_add = call(points_client, "SeasonService", "AddSeasonPoints",
                                 build_add_points_request(points_player, SEASON_ID, 200, "climb",
                                                          "e2e-pts-a-{}".format(run_tag)))
            checker.check("payload" in raw_first_add, "AddSeasonPoints 网关链路可用", raw_first_add)
            first_add = parse_add_points(raw_first_add.get("payload", b""))
            checker.check(first_add["error_code"] == 0 and first_add["points"] == 200,
                          "首次加分 200 成功", first_add)

            second_add = parse_add_points(
                call(points_client, "SeasonService", "AddSeasonPoints",
                     build_add_points_request(points_player, SEASON_ID, 200, "climb",
                                              "e2e-pts-b-{}".format(run_tag)))["payload"])
            checker.check(second_add["error_code"] == 0 and second_add["points"] == 300,
                          "超出每日上限时截断到 300（只加 100）", second_add)

            third_add = parse_add_points(
                call(points_client, "SeasonService", "AddSeasonPoints",
                     build_add_points_request(points_player, SEASON_ID, 100, "climb",
                                              "e2e-pts-c-{}".format(run_tag)))["payload"])
            checker.check(third_add["error_code"] == 4111,
                          "额度用尽返回 4111", third_add)

            season_board = parse_leaderboard(
                call(points_client, "SeasonService", "GetLeaderboard",
                     build_leaderboard_request(1, 10))["payload"])
            season_order = [entry["steam_id"] for entry in season_board["entries"]]
            checker.check(season_board["error_code"] == 0
                          and season_order[:3] == [points_player, task_player, third_player],
                          "赛季积分榜按分数倒序", season_board["entries"])
            checker.check([entry["rank"] for entry in season_board["entries"][:3]] == [1, 2, 3],
                          "榜单名次连续", season_board["entries"])

            tower_board = parse_leaderboard(
                call(points_client, "SeasonService", "GetLeaderboard",
                     build_leaderboard_request(2, 10))["payload"])
            tower_order = [entry["steam_id"] for entry in tower_board["entries"]]
            checker.check(tower_board["error_code"] == 0
                          and tower_order[:3] == [task_player, third_player, points_player],
                          "爬塔榜按最高层倒序", tower_board["entries"])
            checker.check(tower_board["entries"][0]["floor_reached"] == 40,
                          "爬塔榜带最高层字段", tower_board["entries"][0])

            season_info = parse_current_season(
                call(points_client, "SeasonService", "GetCurrentSeason",
                     build_steam_request(points_player))["payload"])
            checker.check(season_info["current_points"] == 300 and season_info["tier"] == 1,
                          "GetCurrentSeason 返回当前积分与段位", season_info)
            checker.check(season_info["daily_points"] == 300, "返回每日已获积分", season_info)

            task_first = parse_update_task_progress(
                call(task_client, "SeasonService", "UpdateTaskProgress",
                     build_update_task_progress_request(task_player, SEASON_ID, 9001, 1))["payload"])
            checker.check(task_first["error_code"] == 0 and task_first["progress"] == 1
                          and not task_first["completed"], "任务进度 +1 未完成", task_first)

            task_second = parse_update_task_progress(
                call(task_client, "SeasonService", "UpdateTaskProgress",
                     build_update_task_progress_request(task_player, SEASON_ID, 9001, 1))["payload"])
            checker.check(task_second["completed"] and task_second["points_awarded"] == 100,
                          "任务达成发 100 赛季积分", task_second)

            tasks = parse_season_tasks(
                call(task_client, "SeasonService", "GetSeasonTasks",
                     build_season_request(task_player, SEASON_ID))["payload"])
            target_task = next((t for t in tasks["tasks"] if t["task_id"] == 9001), None)
            checker.check(target_task is not None and target_task["completed"]
                          and target_task["progress"] == 2,
                          "GetSeasonTasks 反映任务已完成", tasks["tasks"])

            board_after = parse_leaderboard(
                call(task_client, "SeasonService", "GetLeaderboard",
                     build_leaderboard_request(1, 10))["payload"])
            checker.check(board_after["entries"][0]["steam_id"] == task_player
                          and board_after["entries"][0]["score"] == 350,
                          "任务积分实时进入榜单", board_after["entries"][:2])

            gold_before = int(mysql_scalar(
                "SELECT COALESCE((SELECT gold FROM player_currency WHERE steam_id={}),0)".format(
                    task_player)))
            claim_payload = build_claim_request(task_player, SEASON_ID, 1003,
                                                "e2e-task-claim-{}".format(run_tag))
            first_claim = parse_claim_response(
                call(task_client, "SeasonService", "ClaimReward", claim_payload)["payload"])
            checker.check(first_claim["error_code"] == 0 and first_claim["claim_state"] == 2
                          and first_claim["delivery_ref"] != "", "任务领奖成功", first_claim)
            second_claim = parse_claim_response(
                call(task_client, "SeasonService", "ClaimReward", claim_payload)["payload"])
            checker.check(second_claim["error_code"] == 0
                          and second_claim["delivery_ref"] == first_claim["delivery_ref"],
                          "重复领奖返回同一 delivery_ref", second_claim)

            gold_after = int(mysql_scalar(
                "SELECT COALESCE((SELECT gold FROM player_currency WHERE steam_id={}),0)".format(
                    task_player)))
            checker.check(gold_after - gold_before == 200, "奖励只发放一次（金币 +200）",
                          (gold_before, gold_after))

            points_client.close()
            task_client.close()

            print("== 21. 自由交易：上架托管→购买扣税→重复购买→下架退回→限额 ==")
            seller_id = args.steam_id + 10
            buyer_id = args.steam_id + 11

            for pid in (seller_id, buyer_id):
                redis_delete("trade:*{}*".format(pid))
            mysql_exec("DELETE FROM trade_tax_detail WHERE seller_id IN ({0},{1}) OR buyer_id IN ({0},{1})".format(
                seller_id, buyer_id))
            mysql_exec("DELETE FROM trade_history WHERE seller_id IN ({0},{1}) OR buyer_id IN ({0},{1})".format(
                seller_id, buyer_id))
            mysql_exec("DELETE FROM trade_escrow WHERE seller_id IN ({},{})".format(seller_id, buyer_id))
            mysql_exec("DELETE FROM trade_listings WHERE seller_id IN ({},{})".format(seller_id, buyer_id))
            mysql_exec("DELETE FROM player_currency WHERE steam_id IN ({},{})".format(seller_id, buyer_id))
            mysql_exec("DELETE FROM player_inventory WHERE steam_id IN ({},{})".format(seller_id, buyer_id))
            mysql_exec("DELETE FROM item_instance WHERE steam_id IN ({},{})".format(seller_id, buyer_id))

            seller_client = WebSocketClient(host, port)
            json.loads(seller_client.recv_text())
            seller_client.send_text(json.dumps({"type": "auth", "ticket": "mock:{}".format(seller_id)}))
            checker.check(json.loads(seller_client.recv_text()).get("type") == "auth_ok",
                          "卖家 {} 登录成功".format(seller_id))

            buyer_client = WebSocketClient(host, port)
            json.loads(buyer_client.recv_text())
            buyer_client.send_text(json.dumps({"type": "auth", "ticket": "mock:{}".format(buyer_id)}))
            checker.check(json.loads(buyer_client.recv_text()).get("type") == "auth_ok",
                          "买家 {} 登录成功".format(buyer_id))

            grant_seller = parse_error_code(
                call(seller_client, "ItemService", "GrantItems",
                     build_grant_request(seller_id, "e2e-trade-grant-{}".format(run_tag), "e2e",
                                         "trade-seed", [(9001, 1, 0, 0)] * 5, []))["payload"])
            checker.check(grant_seller == 0, "卖家获得 5 件可交易道具", grant_seller)
            grant_buyer = parse_error_code(
                call(buyer_client, "ItemService", "GrantItems",
                     build_grant_request(buyer_id, "e2e-trade-gold-{}".format(run_tag), "e2e",
                                         "trade-seed", [], [("gold", 2000)]))["payload"])
            checker.check(grant_buyer == 0, "买家获得 2000 金币", grant_buyer)

            instances = mysql_exec(
                "SELECT instance_id FROM item_instance WHERE steam_id={} AND item_id=9001"
                " ORDER BY instance_id".format(seller_id)).splitlines()
            checker.check(len(instances) == 5, "卖家持有 5 个道具实例", instances)

            def create_listing(instance_id, item_id, price, trade_id):
                raw = call(seller_client, "TradingService", "CreateListing",
                           build_create_listing_request(seller_id, item_id, price, instance_id,
                                                        trade_id))
                if "payload" not in raw:
                    raise SystemExit("CreateListing 网关返回错误: {}".format(json.dumps(raw)))
                return parse_create_listing(raw["payload"])

            bad_item = create_listing(instances[0], 9999, 1000, "e2e-bad-{}".format(run_tag))
            checker.check(bad_item["error_code"] == 4120, "非白名单道具上架被拒(4120)", bad_item)

            listing_a = create_listing(instances[0], 9001, 1000, "e2e-list-a-{}".format(run_tag))
            checker.check(listing_a["error_code"] == 0 and listing_a["listing_id"] != 0,
                          "上架成功", listing_a)
            checker.check(int(mysql_scalar(
                "SELECT status FROM item_instance WHERE instance_id='{}'".format(instances[0]))) == 1,
                "上架后道具进入托管锁定")
            checker.check(int(mysql_scalar(
                "SELECT COUNT(*) FROM trade_escrow WHERE listing_id={} AND escrow_state=0".format(
                    listing_a["listing_id"]))) == 1, "托管记录已写入")

            cooldown = create_listing(instances[1], 9001, 1000, "e2e-list-b-{}".format(run_tag))
            checker.check(cooldown["error_code"] == 4118, "5 分钟冷却内再次上架被拒(4118)", cooldown)

            listings = []
            for index in range(1, 5):
                redis_cli("DEL", "trade:cooldown:{}".format(seller_id))
                created = create_listing(instances[index], 9001, 1000,
                                         "e2e-list-{}-{}".format(index, run_tag))
                checker.check(created["error_code"] == 0,
                              "上架第 {} 件道具".format(index + 1), created)
                listings.append(created["listing_id"])

            redis_cli("DEL", "trade:cooldown:{}".format(seller_id))
            overflow = create_listing(instances[0], 9001, 1000, "e2e-list-over-{}".format(run_tag))
            checker.check(overflow["error_code"] == 4118, "同时挂单超过 5 件被拒(4118)", overflow)

            seller_gold_before = int(mysql_scalar(
                "SELECT COALESCE((SELECT gold FROM player_currency WHERE steam_id={}),0)".format(seller_id)))
            buy = parse_purchase(
                call(buyer_client, "TradingService", "PurchaseItem",
                     build_purchase_request(listing_a["listing_id"], buyer_id, 1000,
                                            "e2e-settle-{}".format(run_tag)))["payload"])
            checker.check(buy["error_code"] == 0 and buy["tax_rate"] == 10 and buy["tax_amount"] == 100,
                          "购买成功，史诗道具税率 10%", buy)
            checker.check(buy["seller_income"] == 900, "卖家实收 900", buy)

            buyer_gold = int(mysql_scalar(
                "SELECT gold FROM player_currency WHERE steam_id={}".format(buyer_id)))
            seller_gold = int(mysql_scalar(
                "SELECT gold FROM player_currency WHERE steam_id={}".format(seller_id)))
            checker.check(buyer_gold == 1000, "买家扣款 1000", buyer_gold)
            checker.check(seller_gold - seller_gold_before == 900, "卖家到账 900", seller_gold)
            checker.check(mysql_scalar(
                "SELECT CONCAT(steam_id,'|',status) FROM item_instance WHERE instance_id='{}'".format(
                    instances[0])) == "{}|0".format(buyer_id), "道具归属转移到买家且解除锁定")
            checker.check(int(mysql_scalar(
                "SELECT escrow_state FROM trade_escrow WHERE listing_id={}".format(
                    listing_a["listing_id"]))) == 1, "托管状态置为已成交")
            checker.check(int(mysql_scalar(
                "SELECT COUNT(*) FROM trade_history WHERE listing_id={}".format(
                    listing_a["listing_id"]))) == 1, "成交流水写入一次")
            checker.check(mysql_scalar(
                "SELECT CONCAT(tax_rate,'|',tax_amount,'|',net_amount,'|',currency_type)"
                " FROM trade_tax_detail WHERE listing_id={}".format(listing_a["listing_id"]))
                == "10|100|900|gold", "税费明细正确（10%/100/900）")

            replay = parse_purchase(
                call(buyer_client, "TradingService", "PurchaseItem",
                     build_purchase_request(listing_a["listing_id"], buyer_id, 1000,
                                            "e2e-settle-{}".format(run_tag)))["payload"])
            checker.check(replay["error_code"] == 0 and replay["tax_amount"] == 100,
                          "重复购买返回同一结果", replay)
            checker.check(int(mysql_scalar(
                "SELECT COUNT(*) FROM trade_history WHERE listing_id={}".format(
                    listing_a["listing_id"]))) == 1, "重复购买只成交一次")
            checker.check(int(mysql_scalar(
                "SELECT gold FROM player_currency WHERE steam_id={}".format(buyer_id))) == 1000,
                "重复购买未再次扣款")

            cancel = parse_cancel_listing(
                call(seller_client, "TradingService", "CancelListing",
                     build_cancel_listing_request(listings[0], seller_id))["payload"])
            checker.check(cancel["error_code"] == 0 and cancel["escrow_state"] == 2,
                          "下架成功并退回托管", cancel)
            checker.check(int(mysql_scalar(
                "SELECT status FROM item_instance WHERE instance_id='{}'".format(instances[1]))) == 0,
                "下架后退回原主且解除锁定")
            cancel_again = parse_cancel_listing(
                call(seller_client, "TradingService", "CancelListing",
                     build_cancel_listing_request(listings[0], seller_id))["payload"])
            checker.check(cancel_again["error_code"] == 0 and cancel_again["escrow_state"] == 2,
                          "重复下架幂等", cancel_again)

            raw_remaining = call(seller_client, "TradingService", "GetListings", pb_uint(1, 0))
            if "payload" not in raw_remaining:
                raise SystemExit("GetListings 网关返回错误: {}".format(json.dumps(raw_remaining)))
            remaining = parse_listings(raw_remaining["payload"])
            active = [entry for entry in remaining["listings"] if entry["seller_id"] == seller_id]
            checker.check(remaining["error_code"] == 0 and len(active) == 3,
                          "购买/下架后在售挂单剩 3 件", active)

            seller_client.close()
            buyer_client.close()

        client.close()
    finally:
        if not args.keep_running:
            for process, log_file, _ in processes:
                process.terminate()
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill()
                log_file.close()

    if checker.failures:
        print("\nE2E FAILED（{} 项失败）".format(len(checker.failures)))
        return 1
    print("\nE2E PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
