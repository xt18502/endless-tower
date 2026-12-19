#!/usr/bin/env bash
# WSL2 开发启动：拉起 Gateway + 9 个微服务（8000-8009），日志落 Server/logs/，PID 落 Server/logs/run/
#
# 环境变量（可选）：
#   ENDLESS_TOWER_JWT_SECRET   网关 JWT 密钥，未设置时用开发默认值并告警
#   ENDLESS_TOWER_CONFIG       配置文件路径，默认 Server/Config/service_config.json
#   ENDLESS_TOWER_LOG_DIR      日志目录，默认 Server/logs
#   ENDLESS_TOWER_BUILD_DIR    构建目录，默认 Server/out/build/linux-system
#   ENDLESS_TOWER_MYSQL_* / ENDLESS_TOWER_REDIS_*  数据库与缓存连接
#   Deploy/dev.env             若存在会被自动加载（可放本地密钥，勿提交）
#
# 用法：bash Deploy/dev_up.sh [--restart]
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SERVER_DIR="${REPO_ROOT}/Server"
BUILD_DIR="${ENDLESS_TOWER_BUILD_DIR:-${SERVER_DIR}/out/build/linux-system}"
BIN_DIR="${BUILD_DIR}/bin"
LOG_DIR="${ENDLESS_TOWER_LOG_DIR:-${SERVER_DIR}/logs}"
RUN_DIR="${LOG_DIR}/run"
CONFIG_PATH="${ENDLESS_TOWER_CONFIG:-${SERVER_DIR}/Config/service_config.json}"

# 服务清单：名称与端口，与 Config/service_config.json 保持一致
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

log() { printf '\n\033[1;36m==> %s\033[0m\n' "$*"; }
warn() { printf '\033[1;33m[warn] %s\033[0m\n' "$*" >&2; }
die() { printf '\033[1;31m[error] %s\033[0m\n' "$*" >&2; exit 1; }

RESTART=0
for arg in "$@"; do
    case "${arg}" in
        --restart) RESTART=1 ;;
        *) die "未知参数: ${arg}" ;;
    esac
done

if [ "${RESTART}" -eq 1 ]; then
    bash "${REPO_ROOT}/Deploy/dev_down.sh" || true
fi

# 本地开发密钥：优先 Deploy/dev.env，其次已有环境变量，最后开发默认值
if [ -f "${REPO_ROOT}/Deploy/dev.env" ]; then
    # shellcheck disable=SC1091
    set -a; . "${REPO_ROOT}/Deploy/dev.env"; set +a
fi

export ENDLESS_TOWER_MYSQL_HOST="${ENDLESS_TOWER_MYSQL_HOST:-127.0.0.1}"
export ENDLESS_TOWER_MYSQL_PORT="${ENDLESS_TOWER_MYSQL_PORT:-3306}"
export ENDLESS_TOWER_MYSQL_USER="${ENDLESS_TOWER_MYSQL_USER:-endless}"
export ENDLESS_TOWER_MYSQL_PASSWORD="${ENDLESS_TOWER_MYSQL_PASSWORD:-EndlessDev123}"
export ENDLESS_TOWER_MYSQL_DATABASE="${ENDLESS_TOWER_MYSQL_DATABASE:-endless_tower}"
export ENDLESS_TOWER_REDIS_HOST="${ENDLESS_TOWER_REDIS_HOST:-127.0.0.1}"
export ENDLESS_TOWER_REDIS_PORT="${ENDLESS_TOWER_REDIS_PORT:-6379}"
export ENDLESS_TOWER_LOG_DIR="${LOG_DIR}"

if [ -z "${ENDLESS_TOWER_JWT_SECRET:-}" ]; then
    export ENDLESS_TOWER_JWT_SECRET="dev-wsl-local-only-change-me"
    warn "未设置 ENDLESS_TOWER_JWT_SECRET，使用开发默认密钥（仅限本机；上线必须注入）"
fi
if [ "${#ENDLESS_TOWER_JWT_SECRET}" -lt 16 ]; then
    warn "ENDLESS_TOWER_JWT_SECRET 长度不足 16，建议改为随机长字符串"
fi

[ -x "${BIN_DIR}/Gateway" ] || die "找不到 ${BIN_DIR}/Gateway，请先执行 Deploy/dev_wsl_build.sh"
[ -f "${CONFIG_PATH}" ] || die "找不到配置文件 ${CONFIG_PATH}"

mkdir -p "${LOG_DIR}" "${RUN_DIR}"

# 依赖探活：失败只告警，服务自身会打印连接错误
command -v redis-cli >/dev/null 2>&1 && ! redis-cli ping >/dev/null 2>&1 && \
    warn "Redis 未响应（127.0.0.1:6379），服务会降级或报错"
command -v mysqladmin >/dev/null 2>&1 && \
    ! mysqladmin -h"${ENDLESS_TOWER_MYSQL_HOST}" -u"${ENDLESS_TOWER_MYSQL_USER}" \
        -p"${ENDLESS_TOWER_MYSQL_PASSWORD}" ping >/dev/null 2>&1 && \
    warn "MySQL 未响应，商品/角色等接口会返回数据库错误"

port_in_use() {
    local port="$1"
    if command -v ss >/dev/null 2>&1; then
        ss -ltn "sport = :${port}" 2>/dev/null | grep -q LISTEN
    else
        (exec 3<>"/dev/tcp/127.0.0.1/${port}") 2>/dev/null
    fi
}

is_running() {
    local name="$1"
    local pid_file="${RUN_DIR}/${name}.pid"
    [ -f "${pid_file}" ] || return 1
    local pid
    pid="$(cat "${pid_file}" 2>/dev/null || true)"
    [ -n "${pid}" ] && kill -0 "${pid}" 2>/dev/null
}

log "启动服务（日志目录 ${LOG_DIR}）"
STARTED=0
for entry in "${SERVICES[@]}"; do
    name="${entry%%:*}"
    port="${entry##*:}"

    if is_running "${name}"; then
        printf '  %-24s 已在运行 (pid %s)\n' "${name}" "$(cat "${RUN_DIR}/${name}.pid")"
        continue
    fi
    if port_in_use "${port}"; then
        warn "端口 ${port} 已被占用，跳过 ${name}（可能是旧进程，先执行 Deploy/dev_down.sh）"
        continue
    fi

    "${BIN_DIR}/${name}" --config "${CONFIG_PATH}" > "${LOG_DIR}/${name}.out" 2>&1 &
    pid=$!
    echo "${pid}" > "${RUN_DIR}/${name}.pid"
    printf '  %-24s pid %-7s port %s\n' "${name}" "${pid}" "${port}"
    STARTED=$((STARTED + 1))
done

log "等待端口就绪"
for entry in "${SERVICES[@]}"; do
    name="${entry%%:*}"
    port="${entry##*:}"
    ok=0
    for _ in $(seq 1 40); do
        if port_in_use "${port}"; then ok=1; break; fi
        sleep 0.25
    done
    if [ "${ok}" -eq 1 ]; then
        printf '  %-24s :%s 监听中\n' "${name}" "${port}"
    else
        printf '  %-24s :%s 未就绪（查看 %s/%s.out）\n' "${name}" "${port}" "${LOG_DIR}" "${name}"
    fi
done

log "健康检查"
printf '  curl http://localhost:8000/healthz\n'
curl -fsS --max-time 3 http://127.0.0.1:8000/healthz 2>/dev/null | head -c 400 || warn "Gateway 健康检查失败"
printf '\n\n新启动 %s 个进程，停止请执行: bash Deploy/dev_down.sh\n' "${STARTED}"
