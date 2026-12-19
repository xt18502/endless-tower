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

# ---------------------------------------------------------------- PATH 过滤
# WSL 默认继承 Windows PATH，里面有 /mnt/d/... 之类的目录。CMake 会把 PATH 里以
# /bin 结尾的条目剥成安装前缀去搜索 *-config.cmake，于是通过
# /mnt/d/grpc_install/bin 找到 D 盘的 re2-config.cmake，缓存出
# re2_dir=/mnt/d/grpc_install/lib/cmake/re2 —— 预设和环境变量里都看不到来源。
# 这里在 configure 之前把 /mnt 开头的条目从 PATH 里摘掉，只对本次构建生效。
filter_mnt_path() {
    local entry
    local -a entries kept
    IFS=':' read -r -a entries <<< "${PATH}"
    MNT_PATH_ENTRIES=""
    for entry in "${entries[@]}"; do
        [ -n "${entry}" ] || continue
        case "${entry}" in
            /mnt/*) MNT_PATH_ENTRIES="${MNT_PATH_ENTRIES}${entry}"$'\n' ;;
            *) kept+=("${entry}") ;;
        esac
    done
    [ "${#kept[@]}" -gt 0 ] || return 0
    local joined
    joined="$(IFS=':'; echo "${kept[*]}")"
    export PATH="${joined}"
}

MNT_PATH_ENTRIES=""
filter_mnt_path
if [ -n "${MNT_PATH_ENTRIES}" ]; then
    warn "PATH 里有 Windows 盘条目（WSL 默认继承），CMake 会从它们找到 D 盘的 *-config.cmake，本次构建已过滤："
    printf '%s' "${MNT_PATH_ENTRIES}" | sed 's/^/  /'
    echo "  永久清理：把 ~/.bashrc / /etc/wsl.conf 里对应的 PATH 追加删掉，或改用 appendWindowsPath=false"
    command -v cmake >/dev/null 2>&1 || {
        echo "过滤后 PATH 里找不到 cmake，请把系统 cmake（/usr/bin）留在 PATH 中" >&2
        exit 2
    }
fi

# ---------------------------------------------------------------- 预设扫描
# unset 环境变量、-D 覆盖都无效，往往是因为 /mnt 路径写在 CMakePresets.json /
# CMakeUserPresets.json 的 cacheVariables 里：每次 configure 都会把它写回缓存。
# 这里先解析预设文件，命中 /mnt 就打印文件和键；能映射到系统路径的 *_DIR 用
# -U<VAR> -D<VAR>=<系统路径> 覆盖（命令行 -D 优先级高于 preset），其余直接 exit 2。
system_dir_for() {
    case "$1" in
        re2_DIR) echo "/usr/lib/x86_64-linux-gnu/cmake/re2" ;;
        gRPC_DIR) echo "/usr/lib/x86_64-linux-gnu/cmake/grpc" ;;
        Protobuf_DIR) echo "/usr/lib/x86_64-linux-gnu/cmake/protobuf" ;;
        absl_DIR) echo "/usr/lib/x86_64-linux-gnu/cmake/absl" ;;
        utf8_range_DIR) echo "/usr/lib/x86_64-linux-gnu/cmake/utf8_range" ;;
        c-ares_DIR) echo "/usr/lib/x86_64-linux-gnu/cmake/c-ares" ;;
        *) echo "" ;;
    esac
}

preset_mnt_hits() {
    local f
    if command -v python3 >/dev/null 2>&1; then
        python3 - "${SERVER_DIR}/CMakePresets.json" "${SERVER_DIR}/CMakeUserPresets.json" <<'PY'
import json
import sys

presets = {}
for path in sys.argv[1:]:
    try:
        with open(path, encoding="utf-8") as fh:
            data = json.load(fh)
    except FileNotFoundError:
        continue
    except Exception as exc:  # 解析失败也要把文件报出来，避免静默跳过
        print(f"HIT|{path}|<parse>|无法解析: {exc}")
        continue
    for preset in data.get("configurePresets") or []:
        name = preset.get("name")
        if name:
            presets[name] = dict(preset, __file__=path)


def walk(node):
    """递归找第一个含 /mnt/ 的字符串（cacheVariables 的值允许是对象/数组）。"""
    if isinstance(node, dict):
        for value in node.values():
            found = walk(value)
            if found:
                return found
    elif isinstance(node, list):
        for value in node:
            found = walk(value)
            if found:
                return found
    elif isinstance(node, str) and "/mnt/" in node:
        return node
    return None


for name, preset in presets.items():
    for field in ("cacheVariables", "environment"):
        value = preset.get(field)
        if not value:
            continue
        for key, raw in value.items():
            found = walk(raw)
            if found:
                print(f"HIT|{preset['__file__']}|{name}.{field}.{key}|{found}")
PY
        return
    fi

    # 没有 python3 时退回 grep：无法区分是不是当前预设链，命中即按阻断处理
    for f in "${SERVER_DIR}/CMakePresets.json" "${SERVER_DIR}/CMakeUserPresets.json"; do
        [ -f "$f" ] || continue
        grep -n "/mnt/" "$f" 2>/dev/null | sed "s#^#HIT|${f}|<行>|#" || true
    done
}

PRESET_ARGS=()
PRESET_HITS="$(preset_mnt_hits || true)"
if [ -n "${PRESET_HITS}" ]; then
    warn "预设文件里存在 /mnt 路径（每次 configure 都会写回缓存，unset 环境变量无效）："
    printf '%s\n' "${PRESET_HITS}" | sed 's/^HIT|/  /'
    PRESET_EXIT=0
    while IFS='|' read -r _tag _pfile _ploc _pval; do
        [ -n "${_pfile:-}" ] || continue
        _pvar=""
        case "${_ploc}" in
            cacheVariables.*|*.cacheVariables.*) _pvar="${_ploc##*cacheVariables.}" ;;
        esac
        case "${_pvar}" in
            *_DIR) ;;
            *) _pvar="" ;;
        esac
        if [ -z "${_pvar}" ]; then
            PRESET_EXIT=1
            continue
        fi
        _sys="$(system_dir_for "${_pvar}")"
        case "${_pvar}" in
            re2_DIR | gRPC_DIR | Protobuf_DIR | absl_DIR | utf8_range_DIR | c-ares_DIR) ;;
            *) _pvar="" ;;
        esac
        if [ -z "${_pvar}" ]; then
            PRESET_EXIT=1
            continue
        fi
        if [ -n "${_sys}" ] && [ -d "${_sys}" ]; then
            PRESET_ARGS+=("-U${_pvar}" "-D${_pvar}=${_sys}")
            warn "  -> 自动覆盖 ${_pvar}：-U${_pvar} -D${_pvar}=${_sys}（命令行 -D 优先于 preset）"
        else
            # 系统没有对应 cmake config（如 Ubuntu 的 re2 只提供 pkg-config）时，
            # 直接删掉该变量，让 find_package 走 pkg-config 回退。
            PRESET_ARGS+=("-U${_pvar}")
            warn "  -> 系统未提供 ${_pvar} 的 cmake config，已用 -U${_pvar} 清除，改由 pkg-config 解析"
        fi
    done <<< "${PRESET_HITS}"
    if [ "${PRESET_EXIT}" -ne 0 ]; then
        echo "" >&2
        echo "以下 /mnt 路径无法自动覆盖，请先修复预设（任选其一）：" >&2
        while IFS='|' read -r _tag _pfile _ploc _pval; do
            [ -n "${_pfile:-}" ] || continue
            _pvar=""
            case "${_ploc}" in
                cacheVariables.*|*.cacheVariables.*) _pvar="${_ploc##*cacheVariables.}" ;;
            esac
            case "${_pvar}" in
                *_DIR) ;;
                *) _pvar="" ;;
            esac
            case "${_pvar}" in
                re2_DIR | gRPC_DIR | Protobuf_DIR | absl_DIR | utf8_range_DIR | c-ares_DIR) continue ;;
            esac
            echo "  [${_ploc}] ${_pfile} = ${_pval}" >&2
        done <<< "${PRESET_HITS}"
        echo "  1) 编辑上面的预设文件，删除 /mnt 的键值（cacheVariables / environment）" >&2
        echo "  2) 或临时移走：mv Server/CMakeUserPresets.json Server/CMakeUserPresets.json.bak" >&2
        echo "  3) 若是手工残留的用户预设，直接删除：rm Server/CMakeUserPresets.json" >&2
        echo "  4) 改用系统路径重新指定，例如 -Dre2_DIR=/usr/lib/x86_64-linux-gnu/cmake/re2" >&2
        exit 2
    fi
fi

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
cmake --preset linux-system ${PRESET_ARGS[@]+"${PRESET_ARGS[@]}"} "$@"

# 配置后再扫：覆盖 -D 参数/预设把 /mnt 带进来的情况；仍存在则说明来源在预设或环境变量里
MNT_HITS="$(scan_mnt_paths || true)"
if [ -n "${MNT_HITS}" ]; then
    report_mnt_hits "${MNT_HITS}"
    rm -rf "${BUILD_DIR}"
    log "已清空构建目录，重新配置"
    cmake --preset linux-system ${PRESET_ARGS[@]+"${PRESET_ARGS[@]}"} "$@"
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
