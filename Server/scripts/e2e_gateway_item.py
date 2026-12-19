#!/usr/bin/env python3
"""端到端最小验证：WebSocket 取 token -> 转发 gRPC -> 道具发放/扣减幂等。

覆盖的验收点：
  1. WebSocket 握手（RFC6455）与 auth 消息拿到 JWT；
  2. 用 token 通过网关调用 ItemService.GetCurrency，证明 gRPC 转发链路可用；
  3. GrantItems 同一个幂等键调用两次，只落库一次，operation_id/instance_ids 一致；
  4. ConsumeItems 同一个幂等键调用两次，只扣一次；
  5. 同一幂等键换参数返回 4107；同一请求 id 重放返回 40900。

依赖：MySQL 与 Redis 已启动，且 schema.sql 已导入。凭据可用环境变量覆盖：
  ENDLESS_TOWER_MYSQL_HOST / USER / PASSWORD / DATABASE、ENDLESS_TOWER_REDIS_HOST
仅使用 Python 标准库（内置手写 protobuf 编解码），不需要 protoc 或 protobuf 包。

用法：
  # 服务已在运行
  python3 scripts/e2e_gateway_item.py --gateway 127.0.0.1:8000

  # 由脚本自己拉起 Gateway 与 ItemService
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


def start_service(binary, config, log_dir):
    os.makedirs(log_dir, exist_ok=True)
    log_path = os.path.join(log_dir, os.path.basename(binary) + ".out")
    log_file = open(log_path, "wb")
    process = subprocess.Popen([binary, "--config", config], stdout=log_file, stderr=subprocess.STDOUT)
    return process, log_file, log_path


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

    if args.bin_dir and args.start:
        log_dir = os.path.join(SERVER_DIR, "logs", "e2e")
        for name in ("ItemService", "Gateway"):
            binary = os.path.join(args.bin_dir, name)
            if not os.access(binary, os.X_OK):
                print("FAIL: 找不到可执行文件 {}".format(binary))
                return 1
            process, log_file, log_path = start_service(binary, args.config, log_dir)
            processes.append((process, log_file, log_path))
            print("启动 {} (pid {})，日志 {}".format(name, process.pid, log_path))

        if not wait_port("127.0.0.1", 8009, 15) or not wait_port("127.0.0.1", 8000, 15):
            print("FAIL: 服务未在 15s 内监听 8000/8009，请检查日志")
            for process, _, _ in processes:
                process.terminate()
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
