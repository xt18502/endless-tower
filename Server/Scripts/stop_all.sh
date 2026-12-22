#!/usr/bin/env bash
# 停止由 start_all.sh 启动的 8 个微服务：先 SIGTERM 优雅退出，超时后再 SIGKILL。
set -uo pipefail

SERVER_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
RUN_DIR="${RUN_DIR:-${SERVER_ROOT}/run}"

SERVICES=(
    "CharacterGrowthService"
    "SkillSystemService"
    "TowerClimbService"
    "ItemService"
    "SeasonService"
    "CosmeticService"
    "SteamService"
    "AntiCheatService"
)

exit_code=0
for name in "${SERVICES[@]}"; do
    pid_file="${RUN_DIR}/${name}.pid"
    if [[ ! -f "${pid_file}" ]]; then
        echo "[跳过] ${name} 没有 PID 记录"
        continue
    fi

    pid="$(cat "${pid_file}")"
    if ! kill -0 "${pid}" 2>/dev/null; then
        echo "[跳过] ${name} 未运行（PID ${pid}）"
        rm -f "${pid_file}"
        continue
    fi

    kill -TERM "${pid}" 2>/dev/null
    for _ in $(seq 1 20); do
        if ! kill -0 "${pid}" 2>/dev/null; then
            break
        fi
        sleep 0.5
    done

    if kill -0 "${pid}" 2>/dev/null; then
        echo "[强制] ${name} 未在 10 秒内退出，发送 SIGKILL"
        kill -KILL "${pid}" 2>/dev/null
        exit_code=1
    else
        echo "[停止] ${name}（PID ${pid}）"
    fi
    rm -f "${pid_file}"
done

exit "${exit_code}"
