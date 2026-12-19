#!/usr/bin/env python3
"""用本地假 Steam Web API 验证网关的真实票据校验（不依赖真实 key）。

覆盖四种情况：
  1. 成功：result=OK，返回 steamid；
  2. 票据无效：result=InvalidTicket，必须拒绝（40100），不得放行；
  3. VAC 封禁：vacbanned=true，必须拒绝；
  4. 超时：假服务故意慢于网关超时，必须拒绝且原因包含“超时”。

用法：
  python3 Server/scripts/test_steam_ticket.py
  python3 Server/scripts/test_steam_ticket.py --bin-dir Server/out/build/linux-system/bin

前置：Redis 已启动（网关启动时会用它做限流/防重放），Gateway 已编译。
"""
import argparse
import importlib.util
import json
import os
import socket
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
SERVER_DIR = os.path.dirname(SCRIPT_DIR)
REPO_ROOT = os.path.dirname(SERVER_DIR)
DEFAULT_CONFIG = os.path.join(SERVER_DIR, "Config", "service_config.json")

WEB_API_KEY = "test-key"
APP_ID = "123456"
STEAM_ID = "76561198000000001"
OWNER_STEAM_ID = "76561198000000002"

LOGIN_PATH = "/ISteamUserAuth/AuthenticateUserTicket/v1/"


def load_websocket_client():
    """复用 e2e 脚本里的最小 WebSocket 客户端，避免重复实现握手/分帧。"""
    path = os.path.join(SCRIPT_DIR, "e2e_gateway_item.py")
    spec = importlib.util.spec_from_file_location("e2e_gateway_item", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.WebSocketClient


def ok_params(vac=False, publisher=False, owner=OWNER_STEAM_ID):
    return {
        "result": "OK",
        "steamid": STEAM_ID,
        "ownersteamid": owner,
        "vacbanned": vac,
        "publisherbanned": publisher,
    }


class FakeSteamHandler(BaseHTTPRequestHandler):
    server_version = "FakeSteam/1.0"

    def log_message(self, *args):  # 静默访问日志
        pass

    def _send_json(self, status, payload):
        body = json.dumps(payload).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        parsed = urlparse(self.path)
        query = parse_qs(parsed.query)
        self.server.requests.append({"path": parsed.path, "query": query})

        if parsed.path != LOGIN_PATH:
            self._send_json(404, {"error": {"errorcode": 404, "errordesc": "not found"}})
            return
        if query.get("key", [""])[0] != WEB_API_KEY:
            self._send_json(403, {"error": {"errorcode": 403, "errordesc": "bad key"}})
            return
        if query.get("appid", [""])[0] != APP_ID:
            self._send_json(403, {"error": {"errorcode": 403, "errordesc": "bad appid"}})
            return

        ticket = query.get("ticket", [""])[0]
        if ticket == "valid-ticket":
            params = ok_params()
        elif ticket == "invalid-ticket":
            params = {"result": "InvalidTicket"}
        elif ticket == "vac-banned":
            params = ok_params(vac=True)
        elif ticket == "publisher-banned":
            params = ok_params(publisher=True)
        elif ticket == "slow-ticket":
            time.sleep(2.0)  # 网关超时设成 500ms，这里必然超时
            params = ok_params()
        else:
            params = {"result": "InvalidTicket"}
        self._send_json(200, {"response": {"params": params}})


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def wait_port(port, timeout=15.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=0.5):
                return True
        except OSError:
            time.sleep(0.1)
    return False


def build_gateway_config(source_path, gateway_port):
    with open(source_path, "r", encoding="utf-8") as handle:
        config = json.load(handle)
    for service in config.get("services", []):
        if service.get("name") == "Gateway":
            service["port"] = gateway_port
            service["host"] = "127.0.0.1"
    config.setdefault("gateway", {})["allow_mock_ticket"] = True
    config["steam"]["app_id"] = int(APP_ID)
    return config


def run_case(WebSocketClient, port, case):
    name, ticket, expect_ok, expect_code, expect_text = case
    client = WebSocketClient("127.0.0.1", port, "/", timeout=15.0)
    try:
        client.send_text(json.dumps({"type": "auth", "id": "case-" + name, "ticket": ticket}))
        # 连接建立后网关会先推一条 hello，跳过它再等 auth 结果
        response = json.loads(client.recv_text())
        while response.get("type") == "hello":
            response = json.loads(client.recv_text())
    finally:
        client.close()

    if expect_ok:
        assert response.get("type") == "auth_ok", "{}: 期望 auth_ok，实际 {}".format(name, response)
        assert response.get("steam_id") == int(STEAM_ID), "{}: steam_id 不正确 {}".format(
            name, response.get("steam_id"))
        assert response.get("validator") == "steam_web_api", "{}: validator 应为 steam_web_api".format(name)
    else:
        assert response.get("type") == "error", "{}: 期望 error，实际 {}".format(name, response)
        assert response.get("code") == expect_code, "{}: 期望错误码 {}，实际 {}".format(
            name, expect_code, response.get("code"))
        message = response.get("message", "")
        assert expect_text in message, "{}: 错误信息缺少 {:r}：{}".format(name, expect_text, message)


def start_gateway(gateway_bin, source_config, port, env, workdir, tag):
    config_path = os.path.join(workdir, tag + ".json")
    with open(config_path, "w", encoding="utf-8") as handle:
        json.dump(build_gateway_config(source_config, port), handle, ensure_ascii=False, indent=2)
    log = open(os.path.join(workdir, tag + ".out"), "wb")
    process = subprocess.Popen([gateway_bin, "--config", config_path], env=env,
                               stdout=log, stderr=subprocess.STDOUT)
    return process, log


def stop_gateway(process, log):
    process.terminate()
    try:
        process.wait(timeout=10)
    except subprocess.TimeoutExpired:
        process.kill()
    log.close()


def main():
    parser = argparse.ArgumentParser(description="本地假 Steam Web API 验证网关票据校验")
    parser.add_argument("--bin-dir", default=os.path.join(SERVER_DIR, "out", "build", "linux-system", "bin"))
    parser.add_argument("--config", default=DEFAULT_CONFIG)
    args = parser.parse_args()

    gateway_bin = os.path.join(args.bin_dir, "Gateway")
    if not os.path.exists(gateway_bin):
        print("未找到 {}，请先构建 Gateway".format(gateway_bin))
        return 2
    if subprocess.run(["redis-cli", "ping"], capture_output=True).returncode != 0:
        print("Redis 未启动：先执行 redis-server --daemonize yes")
        return 2

    fake_server = ThreadingHTTPServer(("127.0.0.1", 0), FakeSteamHandler)
    fake_server.requests = []
    threading.Thread(target=fake_server.serve_forever, daemon=True).start()
    fake_base = "http://127.0.0.1:{}".format(fake_server.server_address[1])

    workdir = tempfile.mkdtemp(prefix="steam-ticket-")
    env = dict(os.environ)
    env.update({
        "ENDLESS_TOWER_JWT_SECRET": "steam-ticket-test-secret",
        "ENDLESS_TOWER_LOG_DIR": os.path.join(workdir, "logs"),
        "ENDLESS_TOWER_STEAM_WEB_API_KEY": WEB_API_KEY,
        "ENDLESS_TOWER_STEAM_WEB_API_BASE": fake_base,
        "ENDLESS_TOWER_STEAM_WEB_API_TIMEOUT_MS": "500",
    })
    env.pop("STEAM_WEB_API_KEY", None)

    try:
        WebSocketClient = load_websocket_client()

        # ---------- 阶段 1：有 key，真实校验四种情况 ----------
        gateway_port = free_port()
        process, gateway_log = start_gateway(gateway_bin, args.config, gateway_port, env, workdir, "real")
        try:
            if not wait_port(gateway_port):
                print("Gateway 未在端口 {} 启动，日志：{}".format(gateway_port, gateway_log.name))
                return 3
            cases = [
                ("success", "valid-ticket", True, None, ""),
                ("invalid", "invalid-ticket", False, 40100, "InvalidTicket"),
                ("vac-banned", "vac-banned", False, 40100, "VAC"),
                ("timeout", "slow-ticket", False, 40100, "超时"),
            ]
            for case in cases:
                run_case(WebSocketClient, gateway_port, case)
                print("  PASS  {}".format(case[0]))

            login_requests = [r for r in fake_server.requests if r["path"] == LOGIN_PATH]
            assert login_requests, "假 Steam 服务没有收到任何校验请求"
            for request in login_requests:
                assert request["query"].get("key", [""])[0] == WEB_API_KEY, "请求 key 不正确"
                assert request["query"].get("appid", [""])[0] == APP_ID, "请求 appid 不正确"
            print("  PASS  请求携带正确的 key/appid（共 {} 次）".format(len(login_requests)))
        finally:
            stop_gateway(process, gateway_log)

        # ---------- 阶段 2：无 key，保持 mock 模式且真实票据必须拒绝 ----------
        no_key_env = dict(env)
        no_key_env.pop("ENDLESS_TOWER_STEAM_WEB_API_KEY", None)
        mock_port = free_port()
        process, gateway_log = start_gateway(gateway_bin, args.config, mock_port, no_key_env, workdir, "nokey")
        try:
            if not wait_port(mock_port):
                print("Gateway（无 key）未在端口 {} 启动".format(mock_port))
                return 3

            client = WebSocketClient("127.0.0.1", mock_port, "/", timeout=15.0)
            try:
                client.send_text(json.dumps({"type": "auth", "id": "mock", "ticket": "mock:" + STEAM_ID}))
                response = json.loads(client.recv_text())
                while response.get("type") == "hello":
                    response = json.loads(client.recv_text())
            finally:
                client.close()
            assert response.get("type") == "auth_ok", "无 key 时 mock 票据应放行，实际 {}".format(response)
            assert response.get("validator") == "mock", "无 key 时应使用 mock 校验器"
            print("  PASS  mock 模式（无 key）放行 mock 票据")

            client = WebSocketClient("127.0.0.1", mock_port, "/", timeout=15.0)
            try:
                client.send_text(json.dumps({"type": "auth", "id": "real-no-key", "ticket": "valid-ticket"}))
                response = json.loads(client.recv_text())
                while response.get("type") == "hello":
                    response = json.loads(client.recv_text())
            finally:
                client.close()
            assert response.get("type") == "error" and response.get("code") == 40100, \
                "无 key 时真实票据必须拒绝，实际 {}".format(response)
            assert "未配置" in response.get("message", ""), \
                "无 key 的拒绝原因应说明未配置：{}".format(response.get("message"))
            print("  PASS  无 key 时真实票据被拒绝（不静默放行）")

            with open(gateway_log.name, "r", encoding="utf-8", errors="replace") as handle:
                startup_log = handle.read()
            assert "未配置 Steam Web API 密钥" in startup_log, "启动日志应明确提示 mock 模式"
            print("  PASS  启动日志明确提示仅接受 mock 票据")
        finally:
            stop_gateway(process, gateway_log)

        print("\nSTEAM TICKET TEST PASSED")
        return 0
    except AssertionError as exc:
        print("FAIL: {}".format(exc))
        return 1
    finally:
        fake_server.shutdown()


if __name__ == "__main__":
    sys.exit(main())
