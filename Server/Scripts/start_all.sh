#!/usr/bin/env bash
# 启动 8 个微服务进程（8001-8008）。V2 边界：8002 同时提供技能体系与技能共鸣，8004 为道具服务。
set -euo pipefail

SERVER_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-${SERVER_ROOT}/build}"
LOG_DIR="${LOG_DIR:-${SERVER_ROOT}/logs}"
RUN_DIR="${RUN_DIR:-${SERVER_ROOT}/run}"

SERVICES=(
    "CharacterGrowth:CharacterGrowthService:8001"
    "SkillSystem:SkillSystemService:8002"
    "TowerClimb:TowerClimbService:8003"
    "Item:ItemService:8004"
    "Season:SeasonService:8005"
    "Cosmetic:CosmeticService:8006"
    "Steam:SteamService:8007"
    "AntiCheat:AntiCheatService:8008"
)

resolve_binary() {
    local dir="$1"
    local name="$2"
    local candidates=(
        "${BUILD_DIR}/Services/${dir}/${name}"
        "${BUILD_DIR}/Services/${dir}/Release/${name}"
        "${BUILD_DIR}/Services/${dir}/Debug/${name}"
        "${BUILD_DIR}/bin/services/${name}"
    )
    local candidate
    for candidate in "${candidates[@]}"; do
        if [[ -x "${candidate}" ]]; then
            echo "${candidate}"
            return 0
        fi
    done
    return 1
}

mkdir -p "${LOG_DIR}" "${RUN_DIR}"

pids=()
for entry in "${SERVICES[@]}"; do
    dir="${entry%%:*}"
    rest="${entry#*:}"
    name="${rest%%:*}"
    port="${rest##*:}"

    if ! binary="$(resolve_binary "${dir}" "${name}")"; then
        echo "[启动失败] 未找到 ${name} 可执行文件，请先构建或设置 BUILD_DIR（当前: ${BUILD_DIR}）" >&2
        exit 1
    fi

    if [[ -f "${RUN_DIR}/${name}.pid" ]] && kill -0 "$(cat "${RUN_DIR}/${name}.pid")" 2>/dev/null; then
        echo "[跳过] ${name} 已在运行（PID $(cat "${RUN_DIR}/${name}.pid")）"
        pids+=("$(cat "${RUN_DIR}/${name}.pid")")
        continue
    fi

    (
        cd "${SERVER_ROOT}"
        # setsid 让服务脱离当前会话，脚本退出后进程继续运行
        if command -v setsid >/dev/null 2>&1; then
            setsid nohup "${binary}" >> "${LOG_DIR}/${name}.stdout.log" 2>&1 < /dev/null &
        else
            nohup "${binary}" >> "${LOG_DIR}/${name}.stdout.log" 2>&1 < /dev/null &
        fi
        echo $! > "${RUN_DIR}/${name}.pid"
    )
    pids+=("$(cat "${RUN_DIR}/${name}.pid")")
    echo "[启动] ${name} (端口 ${port}, PID $(cat "${RUN_DIR}/${name}.pid"))"
done

# 等待端口监听，最多 30 秒
for entry in "${SERVICES[@]}"; do
    rest="${entry#*:}"
    name="${rest%%:*}"
    port="${rest##*:}"
    ready=0
    for _ in $(seq 1 60); do
        if (exec 3<>"/dev/tcp/127.0.0.1/${port}") 2>/dev/null; then
            exec 3<&- 3>&-
            ready=1
            break
        fi
        sleep 0.5
    done
    if [[ "${ready}" -eq 1 ]]; then
        echo "[就绪] ${name} 监听 127.0.0.1:${port}"
    else
        echo "[异常] ${name} 未在 127.0.0.1:${port} 监听，请检查 ${LOG_DIR}/${name}.log" >&2
        exit 1
    fi
done
