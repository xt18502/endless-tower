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

# * _DIR 环境变量（re2_DIR / gRPC_DIR / Protobuf_DIR ...）指向 /mnt 时，find_package
# 会去 D 盘找 config，configure 直接 FATAL。这里先收集、打印可复制的 unset 命令，
# 并在本次构建的子进程环境里清掉，避免用户手动改 shell。
MNT_DIR_ENV=""
ENV_DUMP="$(env)"
while IFS= read -r _line; do
    [ -n "${_line}" ] || continue
    _name="${_line%%=*}"
    case "${_name}" in
        *_DIR) ;;
        *) continue ;;
    esac
    _value="${_line#*=}"
    case "${_value}" in
        *"/mnt/"*) MNT_DIR_ENV="${MNT_DIR_ENV}${_name}=${_value}"$'\n' ;;
    esac
done <<< "${ENV_DUMP}"

if [ -n "${MNT_DIR_ENV}" ]; then
    warn "检测到指向 /mnt 的 *_DIR 环境变量，本次构建将忽略它们："
    printf '%s' "${MNT_DIR_ENV}" | sed 's/^/  /'
    echo "  可复制到当前 shell 彻底清理："
    printf '%s' "${MNT_DIR_ENV}" | sed 's/=.*//' | sed 's/^/    unset /'
    while IFS= read -r _line; do
        [ -n "${_line}" ] || continue
        unset "${_line%%=*}"
    done <<< "${MNT_DIR_ENV}"
fi

# 命令行 -Dxxx_DIR=/mnt/... 无法替用户删除，直接报错并给出改法
for _arg in "$@"; do
    case "${_arg}" in
        *"/mnt/"*)
            warn "命令行参数包含 /mnt 路径，拒绝继续：${_arg}"
            echo "请去掉该参数，改用系统路径，例如：-DgRPC_DIR=/usr/lib/x86_64-linux-gnu/cmake/grpc" >&2
            exit 2
            ;;
    esac
done

# /mnt 路径污染：CMakeCache / compile_commands.json 里残留 -isystem /mnt/d/grpc_install/include
# 时，gRPC_DIR 可能已经是系统路径，configure 的前缀检查看不出来，但编译会用 D 盘头文件。
# 配置前先扫一遍（旧缓存/旧 compile_commands 会让 configure 自己 FATAL），发现即清空重配。
scan_mnt_paths() {
    local f
    for f in "${BUILD_DIR}/CMakeCache.txt" "${BUILD_DIR}/compile_commands.json"; do
        [ -f "$f" ] || continue
        grep -n "/mnt/" "$f" 2>/dev/null | grep -vF "${REPO_ROOT}" | sed "s|^|$(basename "$f"):|"
    done
}
report_mnt_hits() {
    warn "构建目录里残留 /mnt 路径（编译会用 D 盘上的 gRPC/protobuf 头文件）："
    echo "$1" | head -10
    if [ -f "${SERVER_DIR}/CMakeUserPresets.json" ]; then
        warn "检测到 Server/CMakeUserPresets.json，若其中含 /mnt 请一并清理（前 20 行）："
        sed -n '1,20p' "${SERVER_DIR}/CMakeUserPresets.json"
    fi
}

MNT_HITS="$(scan_mnt_paths || true)"
if [ -n "${MNT_HITS}" ]; then
    report_mnt_hits "${MNT_HITS}"
    rm -rf "${BUILD_DIR}"
    log "已清空构建目录"
fi

log "配置（linux-system preset）"
cmake --preset linux-system "$@"

# 配置后再扫：覆盖 -D 参数/预设把 /mnt 带进来的情况；仍存在则说明来源在预设或环境变量里
MNT_HITS="$(scan_mnt_paths || true)"
if [ -n "${MNT_HITS}" ]; then
    report_mnt_hits "${MNT_HITS}"
    rm -rf "${BUILD_DIR}"
    log "已清空构建目录，重新配置"
    cmake --preset linux-system "$@"
    MNT_HITS="$(scan_mnt_paths || true)"
    if [ -n "${MNT_HITS}" ]; then
        echo "${MNT_HITS}" | head -10 >&2
        echo "清空构建目录后仍存在 /mnt 路径：请检查 CMakeUserPresets.json、CMAKE_PREFIX_PATH/CPATH 等环境变量或命令行 -D 参数" >&2
        exit 1
    fi
fi

# protoc 版本戳：记录“路径 + --version”。换过 protoc（例如之前用 PATH 里的 33.5，
# 现在用系统 3.21）但构建目录里的 .pb.h 还是旧版本生成物时，ninja 只按 mtime 判断
# 会跳过重新生成，编译阶段才报 “generated by a newer version of protoc”。
# 这里在编译前主动比对，变化或缺失时删掉生成目录，强制 protoc 重新生成。
PROTOC_BIN="$(sed -n 's/^Protobuf_PROTOC_EXECUTABLE:FILEPATH=//p' "${BUILD_DIR}/CMakeCache.txt" 2>/dev/null | head -1)"
if [ -z "${PROTOC_BIN}" ]; then
    PROTOC_BIN="$(command -v protoc 2>/dev/null || true)"
fi
PROTOC_REAL="$(readlink -f "${PROTOC_BIN}" 2>/dev/null || echo "${PROTOC_BIN}")"
PROTOC_VERSION="$( "${PROTOC_REAL}" --version 2>/dev/null || echo unknown )"
PROTOC_STAMP="${BUILD_DIR}/protoc.stamp"
PROTOC_SIGNATURE="${PROTOC_REAL} ${PROTOC_VERSION}"
if [ "$(cat "${PROTOC_STAMP}" 2>/dev/null || true)" != "${PROTOC_SIGNATURE}" ]; then
    warn "protoc 变化或首次记录（${PROTOC_SIGNATURE}），删除 ${BUILD_DIR}/Common/generated 强制重新生成"
    rm -rf "${BUILD_DIR}/Common/generated"
    printf '%s\n' "${PROTOC_SIGNATURE}" > "${PROTOC_STAMP}"
else
    printf 'protoc: %s（未变化，继续增量构建）\n' "${PROTOC_SIGNATURE}"
fi

log "编译（并发 ${JOBS_RESOLVED}）"
# shellcheck disable=SC2086
cmake --build --preset linux-system -j"${JOBS_RESOLVED}"

[ -d "${BUILD_DIR}/bin" ] || { echo "构建目录缺少 bin/，请检查 preset 输出" >&2; exit 1; }

log "构建完成：${BUILD_DIR}/bin"
ls -1 "${BUILD_DIR}/bin"
