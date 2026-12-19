#!/usr/bin/env bash
# 《无尽之塔》服务端 WSL2 开发环境初始化（Ubuntu / Debian）
#
# 做三件事：
#   1. apt 安装编译与运行依赖（g++/cmake/ninja/protobuf/grpc/mysql 客户端/redis 客户端等）
#   2. 初始化 MariaDB：建库、建账号、导入 DataLayer/MySQL/schema.sql（已导入则跳过）
#   3. 启动 Redis
#
# 可重复执行；凭据可用环境变量覆盖（与运行时一致）：
#   ENDLESS_TOWER_MYSQL_DATABASE / ENDLESS_TOWER_MYSQL_USER / ENDLESS_TOWER_MYSQL_PASSWORD
#
# 用法：bash Deploy/dev_wsl_setup.sh
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SCHEMA="${REPO_ROOT}/DataLayer/MySQL/schema.sql"

MYSQL_HOST="${ENDLESS_TOWER_MYSQL_HOST:-127.0.0.1}"
MYSQL_DB="${ENDLESS_TOWER_MYSQL_DATABASE:-endless_tower}"
MYSQL_USER="${ENDLESS_TOWER_MYSQL_USER:-endless}"
MYSQL_PASSWORD="${ENDLESS_TOWER_MYSQL_PASSWORD:-EndlessDev123}"

log() { printf '\n\033[1;36m==> %s\033[0m\n' "$*"; }
warn() { printf '\033[1;33m[warn] %s\033[0m\n' "$*" >&2; }
die() { printf '\033[1;31m[error] %s\033[0m\n' "$*" >&2; exit 1; }

if [ "$(id -u)" -eq 0 ]; then
    SUDO=""
else
    command -v sudo >/dev/null 2>&1 || die "需要 sudo 或 root 权限"
    SUDO="sudo"
fi

# ---------------------------------------------------------------- 发行版检测
[ -r /etc/os-release ] || die "找不到 /etc/os-release，无法识别发行版"
# shellcheck disable=SC1091
. /etc/os-release
case "${ID:-}" in
    ubuntu | debian | linuxmint | pop) ;;
    *) die "仅支持 Ubuntu/Debian 系，当前发行版: ${ID:-unknown}" ;;
esac
log "检测到 ${PRETTY_NAME:-$ID}"

log "安装编译与运行依赖（apt）"
${SUDO} apt-get update
${SUDO} env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    build-essential binutils cmake ninja-build pkg-config git curl ca-certificates \
    libprotobuf-dev protobuf-compiler libgrpc++-dev protobuf-compiler-grpc \
    libssl-dev nlohmann-json3-dev libspdlog-dev \
    libcurl4-openssl-dev \
    libmariadb-dev libhiredis-dev \
    mariadb-server mariadb-client \
    redis-server redis-tools

# libmariadb-dev 只提供 /usr/include/mariadb/mysql.h；老代码与部分第三方头文件按
# <mysql/mysql.h> 找头，需要 libmariadb-dev-compat 提供兼容路径。部分发行版没有该包，
# 安装失败不致命：CMake 会用 __has_include 自适应 mariadb 布局。
${SUDO} env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    libmariadb-dev-compat || warn "没有 libmariadb-dev-compat（可忽略，将使用 mariadb/mysql.h 布局）"

# ------------------------------------------- redis-plus-plus（含链接冒烟）
# 冒烟：只构造 sw::redis::Redis（不连服务器），能编译+链接+运行才说明头/库/ABI 匹配。
redispp_smoke() {
    local tmp log
    tmp="$(mktemp -d)"
    log="${tmp}/build.log"
    cat > "${tmp}/smoke.cpp" <<'CPP'
#include <sw/redis++/redis++.h>
int main() {
    sw::redis::Redis redis("tcp://127.0.0.1:6379");
    (void)redis;
    return 0;
}
CPP
    if "${CXX:-g++}" -std=c++17 "${tmp}/smoke.cpp" -o "${tmp}/smoke" \
        -Wl,-rpath,/usr/local/lib -lredis++ -lhiredis >"${log}" 2>&1 && "${tmp}/smoke"; then
        rm -rf "${tmp}"
        return 0
    fi
    warn "redis++ 链接冒烟失败，编译/运行输出（前 15 行）："
    sed -n '1,15p' "${log}" >&2 || true
    rm -rf "${tmp}"
    return 1
}

REDISPP_NEED_INSTALL=1
if [ -f /usr/include/sw/redis++/redis++.h ] || [ -f /usr/local/include/sw/redis++/redis++.h ]; then
    if redispp_smoke; then
        REDISPP_NEED_INSTALL=0
        log "redis-plus-plus 已存在且链接冒烟通过，跳过"
    else
        warn "已有 redis-plus-plus 无法完成链接冒烟（ABI/可见性/ldconfig），将重装"
    fi
fi

if [ "${REDISPP_NEED_INSTALL}" -eq 1 ]; then
    log "安装 redis-plus-plus（优先 apt，缺失则源码构建）"
    ${SUDO} env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        libredis-plus-plus-dev || warn "apt 没有 libredis-plus-plus-dev，改用源码构建"

    if [ ! -f /usr/include/sw/redis++/redis++.h ] && [ ! -f /usr/local/include/sw/redis++/redis++.h ]; then
        BUILD_TMP="$(mktemp -d)"
        trap 'rm -rf "${BUILD_TMP}"' EXIT
        git clone --depth 1 https://github.com/sewenew/redis-plus-plus.git "${BUILD_TMP}/redis-plus-plus"
        # 显式共享库 + 默认可见性：避免 -fvisibility=hidden 导致动态符号为空、链接时报 undefined
        cmake -S "${BUILD_TMP}/redis-plus-plus" -B "${BUILD_TMP}/build" \
            -DCMAKE_BUILD_TYPE=Release \
            -DREDIS_PLUS_PLUS_BUILD_SHARED=ON \
            -DREDIS_PLUS_PLUS_BUILD_STATIC=OFF \
            -DREDIS_PLUS_PLUS_BUILD_TEST=OFF \
            -DCMAKE_CXX_VISIBILITY_PRESET=default \
            -DCMAKE_VISIBILITY_INLINES_HIDDEN=OFF
        cmake --build "${BUILD_TMP}/build" -j"$(nproc)"
        ${SUDO} cmake --install "${BUILD_TMP}/build"
        ${SUDO} ldconfig
    fi

    redispp_smoke || die "redis-plus-plus 安装后链接冒烟仍失败；检查 /usr/local/lib/libredis++.so* 与 libhiredis-dev"
    log "redis-plus-plus 链接冒烟通过"
fi

# ------------------------------------------------------------------- MariaDB
if systemctl is-active --quiet mariadb 2>/dev/null; then
    log "MariaDB 已在运行"
else
    log "启动 MariaDB"
    ${SUDO} systemctl start mariadb 2>/dev/null || ${SUDO} service mariadb start 2>/dev/null || true
fi

for _ in $(seq 1 30); do
    if ${SUDO} mariadb-admin ping >/dev/null 2>&1; then break; fi
    sleep 1
done
${SUDO} mariadb-admin ping >/dev/null 2>&1 || die "MariaDB 未能启动，请检查 systemctl status mariadb"

log "初始化数据库 ${MYSQL_DB} 与账号 ${MYSQL_USER}"
${SUDO} mariadb <<SQL
CREATE DATABASE IF NOT EXISTS \`${MYSQL_DB}\` CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
CREATE USER IF NOT EXISTS '${MYSQL_USER}'@'localhost' IDENTIFIED BY '${MYSQL_PASSWORD}';
CREATE USER IF NOT EXISTS '${MYSQL_USER}'@'127.0.0.1' IDENTIFIED BY '${MYSQL_PASSWORD}';
GRANT ALL PRIVILEGES ON \`${MYSQL_DB}\`.* TO '${MYSQL_USER}'@'localhost';
GRANT ALL PRIVILEGES ON \`${MYSQL_DB}\`.* TO '${MYSQL_USER}'@'127.0.0.1';
FLUSH PRIVILEGES;
SQL

if mysql -h"${MYSQL_HOST}" -u"${MYSQL_USER}" -p"${MYSQL_PASSWORD}" -N -B \
    -e "SELECT 1 FROM player_character LIMIT 1" "${MYSQL_DB}" >/dev/null 2>&1; then
    log "表结构已存在，跳过导入（如需重建请手动导入 ${SCHEMA}）"
else
    [ -f "${SCHEMA}" ] || die "找不到 ${SCHEMA}"
    log "导入 schema.sql"
    mysql -h"${MYSQL_HOST}" -u"${MYSQL_USER}" -p"${MYSQL_PASSWORD}" "${MYSQL_DB}" < "${SCHEMA}"
fi

# --------------------------------------------------------------------- Redis
if redis-cli ping >/dev/null 2>&1; then
    log "Redis 已在运行"
else
    log "启动 Redis"
    ${SUDO} systemctl start redis-server 2>/dev/null || ${SUDO} service redis-server start 2>/dev/null || \
        ${SUDO} redis-server --daemonize yes --port 6379 --dir /var/lib/redis \
            --logfile /var/log/redis/redis-server.log
    for _ in $(seq 1 10); do
        if redis-cli ping >/dev/null 2>&1; then break; fi
        sleep 1
    done
    redis-cli ping >/dev/null 2>&1 || die "Redis 未能启动"
fi

log "环境就绪"
cat <<EOF
  数据库: mysql://${MYSQL_USER}@${MYSQL_HOST}:3306/${MYSQL_DB}
  Redis : redis://127.0.0.1:6379
  下一步:
    1) bash Deploy/dev_wsl_build.sh
    2) export ENDLESS_TOWER_JWT_SECRET=dev-$(openssl rand -hex 16 2>/dev/null || echo change-me)
    3) bash Deploy/dev_up.sh
    4) curl http://localhost:8000/healthz
EOF
