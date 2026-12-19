#!/usr/bin/env bash
# P0 冒烟测试：启动网关 + 9 个服务，检查 8000-8009 是否全部监听，再优雅退出。
# 用法：scripts/smoke_test.sh [build_dir]
#   build_dir 默认 <repo>/build，可传 CMake 的实际构建目录
set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SERVER_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${1:-${SERVER_DIR}/build}"
BIN_DIR="${BUILD_DIR}/bin"
CONFIG_PATH="${ENDLESS_TOWER_CONFIG:-${SERVER_DIR}/Config/service_config.json}"
LOG_DIR="${SMOKE_LOG_DIR:-${SERVER_DIR}/logs/smoke}"
STARTUP_TIMEOUT="${SMOKE_TIMEOUT:-15}"

SERVICES=(
    "Gateway:8000"
    "CharacterGrowthService:8001"
    "SkillSystemService:8002"
    "TowerClimbService:8003"
    "SkillResonanceService:8004"
    "SeasonService:8005"
    "TradingService:8006"
    "SteamService:8007"
    "AntiCheatService:8008"
    "ItemService:8009"
)

declare -a STARTED=()

cleanup() {
    local pid
    for pid in "${STARTED[@]:-}"; do
        if kill -0 "${pid}" 2>/dev/null; then
            kill -TERM "${pid}" 2>/dev/null
        fi
    done
    for pid in "${STARTED[@]:-}"; do
        wait "${pid}" 2>/dev/null
    done
}
trap cleanup EXIT

port_open() {
    local port="$1"
    (exec 3<>"/dev/tcp/127.0.0.1/${port}") 2>/dev/null
}

if [[ ! -x "${BIN_DIR}/Gateway" ]]; then
    echo "FAIL: 未找到 ${BIN_DIR}/Gateway，请先构建：cmake -S Server -B build && cmake --build build"
    exit 1
fi

if [[ ! -f "${CONFIG_PATH}" ]]; then
    echo "FAIL: 未找到配置文件 ${CONFIG_PATH}"
    exit 1
fi

mkdir -p "${LOG_DIR}"

echo "== 启动服务（配置：${CONFIG_PATH}）=="
for entry in "${SERVICES[@]}"; do
    name="${entry%%:*}"
    binary="${BIN_DIR}/${name}"
    if [[ ! -x "${binary}" ]]; then
        echo "FAIL: 缺少可执行文件 ${binary}"
        exit 1
    fi
    "${binary}" --config "${CONFIG_PATH}" > "${LOG_DIR}/${name}.out" 2>&1 &
    STARTED+=("$!")
    echo "  启动 ${name} (pid $!)"
done

echo "== 等待端口就绪（超时 ${STARTUP_TIMEOUT}s）=="
failed=0
for entry in "${SERVICES[@]}"; do
    name="${entry%%:*}"
    port="${entry##*:}"
    ready=0
    for _ in $(seq 1 "${STARTUP_TIMEOUT}"); do
        if port_open "${port}"; then
            ready=1
            break
        fi
        sleep 1
    done
    if [[ "${ready}" -eq 1 ]]; then
        echo "  OK   ${name} 监听 ${port}"
    else
        echo "  FAIL ${name} 未监听 ${port}（日志：${LOG_DIR}/${name}.out）"
        failed=1
    fi
done

if command -v grpcurl >/dev/null 2>&1; then
    echo "== gRPC 健康检查 =="
    for entry in "${SERVICES[@]}"; do
        name="${entry%%:*}"
        port="${entry##*:}"
        if [[ "${name}" == "Gateway" ]]; then
            echo "  SKIP Gateway（WebSocket 接入层，非 gRPC；健康检查走 GET /healthz）"
            continue
        fi
        if grpcurl -plaintext "127.0.0.1:${port}" grpc.health.v1.Health/Check >/dev/null 2>&1; then
            echo "  OK   ${name} health"
        else
            echo "  WARN ${name} health 未返回 SERVING"
        fi
    done
else
    echo "== 跳过 gRPC 健康检查（未安装 grpcurl）=="
fi

echo "== 优雅退出 =="
cleanup
trap - EXIT

if [[ "${failed}" -ne 0 ]]; then
    echo "SMOKE FAILED"
    exit 1
fi

echo "SMOKE PASSED"
