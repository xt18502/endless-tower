#!/usr/bin/env bash
# WSL2 开发停止：按 Server/logs/run/*.pid 逆序停止服务（SIGTERM，超时再 SIGKILL）
#
# 用法：bash Deploy/dev_down.sh
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
LOG_DIR="${ENDLESS_TOWER_LOG_DIR:-${REPO_ROOT}/Server/logs}"
RUN_DIR="${LOG_DIR}/run"
TIMEOUT_SECONDS="${ENDLESS_TOWER_STOP_TIMEOUT:-10}"

# 与 dev_up.sh 相反的顺序，先停业务服务再停网关
SERVICES=(
    "ItemService"
    "AntiCheatService"
    "SteamService"
    "TradingService"
    "SeasonService"
    "SkillResonanceService"
    "TowerClimbService"
    "SkillSystemService"
    "CharacterGrowthService"
    "Gateway"
)

log() { printf '\n\033[1;36m==> %s\033[0m\n' "$*"; }

[ -d "${RUN_DIR}" ] || { echo "没有找到 ${RUN_DIR}，服务可能未通过 dev_up.sh 启动"; exit 0; }

log "停止服务（PID 目录 ${RUN_DIR}）"
for name in "${SERVICES[@]}"; do
    pid_file="${RUN_DIR}/${name}.pid"
    [ -f "${pid_file}" ] || continue

    pid="$(cat "${pid_file}" 2>/dev/null || true)"
    if [ -z "${pid}" ] || ! kill -0 "${pid}" 2>/dev/null; then
        rm -f "${pid_file}"
        printf '  %-24s 未运行，清理 PID 文件\n' "${name}"
        continue
    fi

    kill -TERM "${pid}" 2>/dev/null || true
    waited=0
    while kill -0 "${pid}" 2>/dev/null && [ "${waited}" -lt $((TIMEOUT_SECONDS * 10)) ]; do
        sleep 0.1
        waited=$((waited + 1))
    done
    if kill -0 "${pid}" 2>/dev/null; then
        kill -KILL "${pid}" 2>/dev/null || true
        printf '  %-24s pid %s 超时，已强制结束\n' "${name}" "${pid}"
    else
        printf '  %-24s pid %s 已停止\n' "${name}" "${pid}"
    fi
    rm -f "${pid_file}"
done

rmdir "${RUN_DIR}" 2>/dev/null || true
log "完成"
