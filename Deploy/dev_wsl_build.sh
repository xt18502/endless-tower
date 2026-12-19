#!/usr/bin/env bash
# WSL2 开发构建：cmake --preset linux-system + 编译，产物在 Server/out/build/linux-system/bin
#
# 并发策略：
#   - 默认 min(nproc, 可用内存GB / 2)：WSL 默认看不到全部主机内存，16 核机器上 -j16
#     很容易把 cc1plus 打满触发 OOM（表现为 “Killed” 或信号 9）；
#   - 可用 JOBS 环境变量显式覆盖，例如 JOBS=8 bash Deploy/dev_wsl_build.sh。
#
# 额外参数会透传给 configure（例如 -DCMAKE_BUILD_TYPE=Debug）。
# 用法：bash Deploy/dev_wsl_build.sh [额外 cmake 参数...]
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SERVER_DIR="${REPO_ROOT}/Server"
BUILD_DIR="${SERVER_DIR}/out/build/linux-system"

log() { printf '\n\033[1;36m==> %s\033[0m\n' "$*"; }
warn() { printf '\033[1;33m[warn] %s\033[0m\n' "$*" >&2; }

command -v cmake >/dev/null 2>&1 || { echo "未找到 cmake，请先执行 Deploy/dev_wsl_setup.sh" >&2; exit 1; }

# 读取可用内存（MB），读不到时返回 0
available_mem_mb() {
    if [ -r /proc/meminfo ]; then
        local kb
        kb="$(awk '/^MemAvailable:/ {print $2}' /proc/meminfo)"
        if [ -n "${kb}" ]; then
            echo $((kb / 1024))
            return
        fi
    fi
    echo 0
}

# 并发 = min(nproc, 可用内存GB / 2)，单任务按 2GB 估算；JOBS 优先
resolve_jobs() {
    if [ -n "${JOBS:-}" ]; then
        case "${JOBS}" in
            '' | *[!0-9]*)
                warn "JOBS=${JOBS} 不是正整数，忽略"
                ;;
            *)
                if [ "${JOBS}" -lt 1 ]; then
                    warn "JOBS=${JOBS} 小于 1，按 1 处理"
                    echo 1
                else
                    echo "${JOBS}"
                fi
                return
                ;;
        esac
    fi

    local cpus mem_mb mem_gb mem_jobs
    cpus="$(nproc)"
    mem_mb="$(available_mem_mb)"
    if [ "${mem_mb}" -le 0 ]; then
        echo "${cpus}"
        return
    fi
    mem_gb=$((mem_mb / 1024))
    mem_jobs=$((mem_gb / 2))
    [ "${mem_jobs}" -lt 1 ] && mem_jobs=1
    if [ "${mem_jobs}" -lt "${cpus}" ]; then
        echo "${mem_jobs}"
    else
        echo "${cpus}"
    fi
}

JOBS_RESOLVED="$(resolve_jobs)"
MEM_MB="$(available_mem_mb)"
if [ -n "${JOBS:-}" ]; then
    printf '并发: %s（来自 JOBS 环境变量；nproc=%s，可用内存 %s MB）\n' \
        "${JOBS_RESOLVED}" "$(nproc)" "${MEM_MB}"
elif [ "${MEM_MB}" -le 0 ]; then
    warn "读不到 /proc/meminfo 的 MemAvailable，无法按内存限流，暂用 nproc=${JOBS_RESOLVED}；可用 JOBS 手动指定"
else
    printf '并发: %s（nproc=%s，可用内存 %s MB，按 2GB/并发估算；JOBS 可覆盖）\n' \
        "${JOBS_RESOLVED}" "$(nproc)" "${MEM_MB}"
fi

# 旧构建目录残留：换过发行版/移动过仓库/重装过编译器后，CMakeCache 会指向旧路径，
# 表现为 “compiler not found” 或链接到旧 ABI 的 redis++。这里自动清理并提示。
if [ -f "${BUILD_DIR}/CMakeCache.txt" ]; then
    CACHED_SOURCE="$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "${BUILD_DIR}/CMakeCache.txt" | head -1)"
    CACHED_COMPILER="$(sed -n 's/^CMAKE_CXX_COMPILER:FILEPATH=//p' "${BUILD_DIR}/CMakeCache.txt" | head -1)"
    if [ -n "${CACHED_SOURCE}" ] && [ "${CACHED_SOURCE}" != "${SERVER_DIR}" ]; then
        warn "构建目录来自旧路径 ${CACHED_SOURCE}，自动清理后重新配置"
        rm -rf "${BUILD_DIR}"
    elif [ -n "${CACHED_COMPILER}" ] && [ ! -x "${CACHED_COMPILER}" ]; then
        warn "CMakeCache 里的编译器 ${CACHED_COMPILER} 已不存在，自动清理构建目录"
        rm -rf "${BUILD_DIR}"
    fi
fi

cd "${SERVER_DIR}"

log "配置（linux-system preset）"
cmake --preset linux-system "$@"

log "编译（并发 ${JOBS_RESOLVED}）"
# shellcheck disable=SC2086
cmake --build --preset linux-system -j"${JOBS_RESOLVED}"

[ -d "${BUILD_DIR}/bin" ] || { echo "构建目录缺少 bin/，请检查 preset 输出" >&2; exit 1; }

log "构建完成：${BUILD_DIR}/bin"
ls -1 "${BUILD_DIR}/bin"
