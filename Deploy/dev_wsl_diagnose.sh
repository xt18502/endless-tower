#!/usr/bin/env bash
# WSL2 / Debian / Ubuntu 构建环境诊断。
#
# 输出发行版、编译器、CMake、gRPC、protobuf、MySQL 客户端、Redis、redis-plus-plus 的版本，
# 然后实际跑一次 configure（可选再跑 build），失败时打印失败命令与日志尾部。
#
# 用法：
#   bash Deploy/dev_wsl_diagnose.sh            # 只做环境检查 + configure
#   bash Deploy/dev_wsl_diagnose.sh --build    # 追加一次完整编译
#   bash Deploy/dev_wsl_diagnose.sh --fresh    # 先删除 out/build/linux-system 再诊断
set -uo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SERVER_DIR="${REPO_ROOT}/Server"
BUILD_DIR="${SERVER_DIR}/out/build/linux-system"
LOG_DIR="${REPO_ROOT}/Server/logs"
CONFIG_LOG="${LOG_DIR}/diagnose-configure.log"
BUILD_LOG="${LOG_DIR}/diagnose-build.log"

DO_BUILD=0
FRESH=0
for arg in "$@"; do
    case "${arg}" in
        --build) DO_BUILD=1 ;;
        --fresh) FRESH=1 ;;
        -h | --help)
            sed -n '2,12p' "$0"
            exit 0
            ;;
        *)
            echo "未知参数: ${arg}" >&2
            exit 2
            ;;
    esac
done

# --fresh：先清构建目录，再采集信息，避免 CMakeCache 里的旧路径/旧 protoc 造成误判
if [ "${FRESH}" -eq 1 ]; then
    printf '[fresh] 删除构建目录 %s\n' "${BUILD_DIR}"
    rm -rf "${BUILD_DIR}"
fi

section() { printf '\n\033[1;36m== %s ==\033[0m\n' "$*"; }
item() { printf '  %-22s %s\n' "$1" "$2"; }
warn() { printf '  [warn] %s\n' "$*" >&2; }
have() { command -v "$1" >/dev/null 2>&1; }
version_of() { "$@" 2>/dev/null | head -1 || true; }
# redis++ 链接冒烟：构造 sw::redis::Redis（不连服务器），验证头/库/ABI 是否匹配
redispp_link_smoke() {
    local tmp rc
    tmp="$(mktemp -d)"
    cat > "${tmp}/smoke.cpp" <<'CPP'
#include <sw/redis++/redis++.h>
int main() {
    sw::redis::Redis redis("tcp://127.0.0.1:6379");
    (void)redis;
    return 0;
}
CPP
    g++ -std=c++17 "${tmp}/smoke.cpp" -o "${tmp}/smoke" -Wl,-rpath,/usr/local/lib \
        -lredis++ -lhiredis >"${tmp}/build.log" 2>&1 && "${tmp}/smoke" >/dev/null 2>&1
    rc=$?
    if [ "${rc}" -ne 0 ]; then
        sed -n '1,8p' "${tmp}/build.log" 2>/dev/null | sed 's/^/      /' >&2
    fi
    rm -rf "${tmp}"
    return "${rc}"
}
first_existing() {
    local path
    for path in "$@"; do
        if [ -e "${path}" ]; then
            printf '%s' "${path}"
            return 0
        fi
    done
    printf '未找到'
}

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

# 与 dev_wsl_build.sh 一致的并发策略：min(nproc, 可用内存GB/2)
resolve_jobs() {
    if [ -n "${JOBS:-}" ]; then
        case "${JOBS}" in
            '' | *[!0-9]*) ;;
            *) echo "${JOBS}"; return ;;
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
    if [ "${mem_jobs}" -lt "${cpus}" ]; then echo "${mem_jobs}"; else echo "${cpus}"; fi
}

FAILED=()
record_fail() { FAILED+=("$1"); }

mkdir -p "${LOG_DIR}"

section "系统"
if [ -r /etc/os-release ]; then
    # shellcheck disable=SC1091
    . /etc/os-release
    item "发行版" "${PRETTY_NAME:-$ID}"
    item "ID / VERSION_ID" "${ID:-?} / ${VERSION_ID:-?}"
else
    item "发行版" "未知（没有 /etc/os-release）"
fi
item "内核" "$(uname -srm)"
item "架构" "$(uname -m)"
item "WSL" "$([ -n "${WSL_DISTRO_NAME:-}" ] && echo "${WSL_DISTRO_NAME}" || echo '否/未在 WSL 内')"
item "CPU" "$(nproc) 核"
item "可用内存" "$(available_mem_mb) MB（构建并发默认按 2GB/任务估算）"

section "工具链"
item "g++" "$(have g++ && version_of g++ --version || echo '缺失：apt install build-essential')"
item "cmake" "$(have cmake && version_of cmake --version || echo '缺失：apt install cmake')"
item "ninja" "$(have ninja && version_of ninja --version || echo '缺失：apt install ninja-build')"
item "pkg-config" "$(have pkg-config && version_of pkg-config --version || echo '缺失：apt install pkg-config')"
item "git" "$(have git && version_of git --version || echo '缺失')"

section "protobuf / gRPC"
item "protoc" "$(have protoc && version_of protoc --version || echo '缺失：apt install protobuf-compiler')"
item "grpc_cpp_plugin" "$(have grpc_cpp_plugin && command -v grpc_cpp_plugin || echo '缺失：apt install protobuf-compiler-grpc')"
if have pkg-config; then
    item "pkg-config grpc++" "$(pkg-config --modversion grpc++ 2>/dev/null || echo '未找到：apt install libgrpc++-dev')"
    item "pkg-config protobuf" "$(pkg-config --modversion protobuf 2>/dev/null || echo '未找到')"
fi
GRPC_CONFIG_COUNT=$(find /usr/lib /usr/local/lib -maxdepth 4 \
    \( -name 'gRPCConfig.cmake' -o -name 'grpc-config.cmake' \) 2>/dev/null | wc -l)
item "gRPC CMake config" "${GRPC_CONFIG_COUNT} 个"
if [ "${GRPC_CONFIG_COUNT}" -eq 0 ]; then
    item "提示" "没有 gRPCConfig.cmake：CMake 会回退到 pkg-config；若 gRPC < 1.31 会明确报错"
fi
if [ -f /usr/include/grpcpp/server_builder.h ]; then
    if grep -q "experimental()" /usr/include/grpcpp/server_builder.h; then
        item "拦截器 API" "存在 ServerBuilder::experimental()"
    else
        item "拦截器 API" "缺失（gRPC 过旧，需要 >= 1.31，建议 Ubuntu 24.04+ / Debian 12+ / vcpkg）"
    fi
fi

section "MySQL 客户端"
if have mariadb_config; then
    item "mariadb_config" "$(version_of mariadb_config --version)"
    item "mariadb_config --include" "$(mariadb_config --include 2>/dev/null || echo '不可用')"
elif have mysql_config; then
    item "mysql_config" "$(version_of mysql_config --version)"
    item "mysql_config --include" "$(mysql_config --include 2>/dev/null || echo '不可用')"
else
    item "mysql_config" "缺失：apt install libmariadb-dev"
fi
item "mysql.h" "$(first_existing /usr/include/mysql/mysql.h /usr/include/mariadb/mysql.h)"
item "libmariadb" "$(first_existing /usr/lib/x86_64-linux-gnu/libmariadb.so /usr/local/lib/libmariadb.so)"
if [ -f /usr/include/mysql/mysql.h ]; then
    item "头布局" "mysql/mysql.h（libmariadb-dev-compat）"
elif [ -f /usr/include/mariadb/mysql.h ]; then
    item "头布局" "mariadb/mysql.h（代码用 __has_include 适配）"
else
    item "头布局" "缺失：apt install libmariadb-dev libmariadb-dev-compat"
fi
CACHED_MYSQL_INCLUDE=""
if [ -f "${SERVER_DIR}/out/build/linux-system/CMakeCache.txt" ]; then
    CACHED_MYSQL_INCLUDE="$(sed -n 's/^MYSQL_INCLUDE_DIR:PATH=//p' "${SERVER_DIR}/out/build/linux-system/CMakeCache.txt" | head -1)"
    item "CMake 选中的头" "${CACHED_MYSQL_INCLUDE}"
    item "CMake 选中的库" "$(sed -n 's/^MYSQL_CLIENT_LIBRARY:FILEPATH=//p' "${SERVER_DIR}/out/build/linux-system/CMakeCache.txt" | head -1)"
fi
# 用与 DatabasePool.h 相同的包含逻辑验证 CMake 选中的 include 是否真的能编译
if [ -n "${CACHED_MYSQL_INCLUDE}" ] && have g++; then
    MYSQL_PROBE_LOG="$(mktemp)"
    if printf '%s\n' \
        '#if __has_include(<mysql/mysql.h>)' \
        '#include <mysql/mysql.h>' \
        '#elif __has_include(<mariadb/mysql.h>)' \
        '#include <mariadb/mysql.h>' \
        '#else' \
        '#include <mysql.h>' \
        '#endif' \
        'int main() { MYSQL* h = nullptr; (void)h; return 0; }' |
        g++ -std=c++20 -fsyntax-only -I"${CACHED_MYSQL_INCLUDE}" -x c++ - >"${MYSQL_PROBE_LOG}" 2>&1; then
        item "头文件可编译" "OK（-I${CACHED_MYSQL_INCLUDE}）"
    else
        item "头文件可编译" "失败（日志 ${MYSQL_PROBE_LOG}）：apt install libmariadb-dev-compat"
    fi
fi

section "Redis / redis-plus-plus"
item "redis-server" "$(have redis-server && version_of redis-server --version || echo '缺失：apt install redis-server')"
item "redis-cli" "$(have redis-cli && version_of redis-cli --version || echo '缺失：apt install redis-tools')"
REDISPP_HEADER="$(first_existing /usr/include/sw/redis++/redis++.h /usr/local/include/sw/redis++/redis++.h)"
item "redis++.h" "${REDISPP_HEADER}"
REDISPP_LIB="$(first_existing /usr/lib/x86_64-linux-gnu/libredis++.so /usr/local/lib/libredis++.so)"
item "libredis++" "${REDISPP_LIB}"
if [ -e "${REDISPP_LIB}" ]; then
    REDISPP_REAL="$(readlink -f "${REDISPP_LIB}" 2>/dev/null || echo "${REDISPP_LIB}")"
    item "SONAME" "$(readelf -d "${REDISPP_REAL}" 2>/dev/null | sed -n 's/.*SONAME.*\[\(.*\)\]/\1/p' | head -1)"
    # ABI 探针：命名空间 sw::redis 在 Itanium ABI 下是 _ZN2sw5redis...
    # nm 缺失时退回 readelf，避免把“工具缺失”误报成“符号不匹配”
    SYM_COUNT=""
    if have nm; then
        SYM_COUNT="$(nm -D --defined-only "${REDISPP_REAL}" 2>/dev/null | grep -c "_ZN2sw5redis" || true)"
    elif have readelf; then
        SYM_COUNT="$(readelf -W --dyn-syms "${REDISPP_REAL}" 2>/dev/null | grep -c "_ZN2sw5redis" || true)"
    fi
    if [ -z "${SYM_COUNT}" ]; then
        item "C++ ABI" "无法检查：缺少 nm/readelf（apt install binutils）"
    elif [ "${SYM_COUNT}" -gt 0 ]; then
        item "C++ ABI" "含 ${SYM_COUNT} 个 sw::redis 动态符号"
    else
        item "C++ ABI" "警告：动态符号里没有 sw::redis（可能 -fvisibility=hidden / strip / 静态库）"
    fi
    # 最终判据：真正编译+链接+运行一个只构造 Redis 的最小程序
    if [ -f "${REDISPP_HEADER}" ] && have g++; then
        if redispp_link_smoke; then
            item "链接冒烟" "通过（构造 sw::redis::Redis）"
        else
            item "链接冒烟" "失败：头/库 ABI 不匹配，重跑 Deploy/dev_wsl_setup.sh"
        fi
    fi
fi

section "混装检查（第二套 gRPC/protobuf）"
item "CMAKE_PREFIX_PATH" "${CMAKE_PREFIX_PATH:-<未设置>}"
item "CPATH" "${CPATH:-<未设置>}"
item "CPLUS_INCLUDE_PATH" "${CPLUS_INCLUDE_PATH:-<未设置>}"
item "LIBRARY_PATH" "${LIBRARY_PATH:-<未设置>}"
item "LD_LIBRARY_PATH" "${LD_LIBRARY_PATH:-<未设置>}"
# 所有 *_DIR 环境变量（re2_DIR / gRPC_DIR / Protobuf_DIR / absl_DIR ...）都可能指向第二套安装
DIR_ENV_LIST="$(env | grep -E '^[A-Za-z_][A-Za-z0-9_]*_DIR=' | sort)"
if [ -n "${DIR_ENV_LIST}" ]; then
    echo "  *_DIR 环境变量："
    echo "${DIR_ENV_LIST}" | sed 's/^/    /'
    if printf '%s\n' "${DIR_ENV_LIST}" | grep -q "/mnt/"; then
        warn "上面的 *_DIR 有 /mnt 路径，会覆盖系统包；可复制清理："
        printf '%s\n' "${DIR_ENV_LIST}" | grep "/mnt/" | sed 's/=.*//' | sed 's/^/    unset /'
    fi
else
    item "*_DIR 环境变量" "无"
fi
# WSL 默认继承 Windows PATH，CMake 会把 PATH 里以 /bin 结尾的条目剥成安装前缀去搜
# *-config.cmake，于是经由 /mnt/d/.../bin 找到 D 盘的 re2-config.cmake，
# 缓存出 re2_dir=/mnt/d/...，而预设和环境变量里都看不到来源。
PATH_MNT_ENTRIES="$(printf '%s' "${PATH}" | tr ':' '\n' | grep '^/mnt/' | head -20)"
if [ -n "${PATH_MNT_ENTRIES}" ]; then
    echo "  PATH 里指向 /mnt 的条目："
    printf '%s\n' "${PATH_MNT_ENTRIES}" | sed 's/^/    /'
    warn "PATH 中的 /mnt 条目会让 CMake 从 Windows 盘找到 *-config.cmake；dev_wsl_build.sh 会自动过滤，"
    warn "手工执行 cmake 前请先：export PATH=\$(echo \"\$PATH\" | tr ':' '\\n' | grep -v '^/mnt/' | paste -sd:)"
else
    item "PATH 里的 /mnt 条目" "无"
fi
CACHED_PROTOC=""
if [ -f "${BUILD_DIR}/CMakeCache.txt" ]; then
    item "缓存 gRPC_DIR" "$(sed -n 's/^gRPC_DIR:PATH=//p' "${BUILD_DIR}/CMakeCache.txt" | head -1)"
    item "缓存 Protobuf_DIR" "$(sed -n 's/^Protobuf_DIR:PATH=//p' "${BUILD_DIR}/CMakeCache.txt" | head -1)"
    item "缓存 re2_DIR" "$(sed -n 's/^re2_DIR:PATH=//p' "${BUILD_DIR}/CMakeCache.txt" | head -1)"
    CACHED_PROTOC="$(sed -n 's/^Protobuf_PROTOC_EXECUTABLE:FILEPATH=//p' "${BUILD_DIR}/CMakeCache.txt" | head -1)"
    item "缓存 Protobuf_PROTOC_EXECUTABLE" "${CACHED_PROTOC}"
    item "缓存 Protobuf_INCLUDE_DIR" "$(sed -n 's/^Protobuf_INCLUDE_DIR:PATH=//p' "${BUILD_DIR}/CMakeCache.txt" | head -1)"
    CACHED_MNT_DIRS="$(grep -E '^[A-Za-z_][A-Za-z0-9_]*_DIR:[A-Z]+=/mnt/' "${BUILD_DIR}/CMakeCache.txt" | head -10)"
    if [ -n "${CACHED_MNT_DIRS}" ]; then
        echo "  缓存里指向 /mnt 的 *_DIR："
        echo "${CACHED_MNT_DIRS}" | sed 's/^/    /'
    fi
fi
if have protoc; then
    item "which -a protoc" "$(which -a protoc 2>/dev/null | tr '\n' ' ')"
fi
item "protoc --version" "$(protoc --version 2>/dev/null || echo '不可用')"
# PATH 里的 protoc 与 CMake 实际使用的不是同一个时，手工跑 protoc 或旧缓存都可能生成错版本代码
PATH_PROTOC="$(command -v protoc 2>/dev/null || true)"
if [ -n "${CACHED_PROTOC}" ] && [ -n "${PATH_PROTOC}" ] && [ "${CACHED_PROTOC}" != "${PATH_PROTOC}" ]; then
    warn "PATH 里的 protoc（${PATH_PROTOC}）与 CMake 使用的（${CACHED_PROTOC}）不是同一个"
fi
PROTOC_VER="$(protoc --version 2>/dev/null | awk '{print $2}')"
PKG_PB_VER="$(pkg-config --modversion protobuf 2>/dev/null || true)"
if [ -n "${PROTOC_VER}" ] && [ -n "${PKG_PB_VER}" ]; then
    case "${PROTOC_VER}" in
        "${PKG_PB_VER}" | "${PKG_PB_VER%.*}".*) : ;;
        *)
            warn "protoc ${PROTOC_VER} 与 pkg-config protobuf ${PKG_PB_VER} 版本不一致，疑似混装两套 protobuf"
            ;;
    esac
fi
ALT_CONFIGS="$(find /mnt /opt /usr/local -maxdepth 6 -name 'gRPCConfig.cmake' 2>/dev/null | head -5)"
if [ -n "${ALT_CONFIGS}" ]; then
    echo "  其他 gRPC 安装（可能与系统包混用）："
    echo "${ALT_CONFIGS}" | sed 's/^/    /'
else
    item "其他 gRPC 安装" "未在 /mnt /opt /usr/local 发现第二套"
fi
ALT_PROTOCS="$(find /mnt /opt /usr/local -maxdepth 5 -type f -name protoc 2>/dev/null | head -5)"
if [ -n "${ALT_PROTOCS}" ]; then
    echo "  其他 protoc："
    echo "${ALT_PROTOCS}" | sed 's/^/    /'
fi

section "旧构建目录"
if [ -f "${BUILD_DIR}/CMakeCache.txt" ]; then
    CACHED_SOURCE="$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "${BUILD_DIR}/CMakeCache.txt" | head -1)"
    CACHED_COMPILER="$(sed -n 's/^CMAKE_CXX_COMPILER:FILEPATH=//p' "${BUILD_DIR}/CMakeCache.txt" | head -1)"
    item "缓存源码目录" "${CACHED_SOURCE:-未知}"
    item "缓存编译器" "${CACHED_COMPILER:-未知}"
    if [ -n "${CACHED_SOURCE}" ] && [ "${CACHED_SOURCE}" != "${SERVER_DIR}" ]; then
        item "状态" "缓存属于旧路径，建议 --fresh"
    elif [ -n "${CACHED_COMPILER}" ] && [ ! -x "${CACHED_COMPILER}" ]; then
        item "状态" "缓存编译器已不存在，建议 --fresh"
    else
        item "状态" "与当前仓库/编译器一致"
    fi
else
    item "状态" "无缓存（首次构建）"
fi

section "编译命令与预设（-isystem / CMakeUserPresets.json）"
if [ -f "${BUILD_DIR}/compile_commands.json" ]; then
    if have python3; then
        ISYSTEM_LIST="$(python3 - "${BUILD_DIR}/compile_commands.json" <<'PY'
import json
import sys

try:
    with open(sys.argv[1], "r", encoding="utf-8") as handle:
        entries = json.load(handle)
except Exception as exc:  # noqa: BLE001
    print("解析失败: %s" % exc)
    raise SystemExit(0)

dirs = []
for entry in entries:
    args = entry.get("arguments")
    if args is None:
        args = entry.get("command", "").split()
    for index, arg in enumerate(args):
        if arg == "-isystem" and index + 1 < len(args):
            dirs.append(args[index + 1])
        elif arg.startswith("-isystem") and len(arg) > len("-isystem"):
            dirs.append(arg[len("-isystem"):])

seen = []
for item in dirs:
    if item not in seen:
        seen.append(item)

if not seen:
    print("（无 -isystem）")
else:
    for item in seen:
        print(item + ("   <-- /mnt 路径" if item.startswith("/mnt/") else ""))
PY
)"
        echo "  -isystem 列表（去重，来自 compile_commands.json）："
        echo "${ISYSTEM_LIST}" | sed 's/^/    /'
        if printf '%s\n' "${ISYSTEM_LIST}" | grep -q "/mnt/"; then
            warn "compile_commands.json 里有 /mnt 路径：编译会用 D 盘头文件，删构建目录重配"
        fi
    else
        echo "  -isystem 列表（python3 缺失，粗提取）："
        ISYSTEM_RAW="$(grep -o -- "-isystem[^,\"]*" "${BUILD_DIR}/compile_commands.json" | sort -u)"
        if [ -n "${ISYSTEM_RAW}" ]; then
            echo "${ISYSTEM_RAW}" | sed 's/^/    /'
        else
            echo "    （无 -isystem）"
        fi
    fi
else
    item "compile_commands.json" "不存在（先 configure）"
fi
if [ -f "${SERVER_DIR}/CMakeUserPresets.json" ]; then
    echo "  CMakeUserPresets.json（前 40 行）："
    sed -n '1,40p' "${SERVER_DIR}/CMakeUserPresets.json" | sed 's/^/    /'
    if grep -q "/mnt/" "${SERVER_DIR}/CMakeUserPresets.json"; then
        warn "CMakeUserPresets.json 含 /mnt 路径，会导致编译混入 D 盘头文件"
    fi
else
    item "CMakeUserPresets.json" "不存在"
fi

section "配置"
item "仓库" "${REPO_ROOT}"
item "构建目录" "${BUILD_DIR}"
item "配置日志" "${CONFIG_LOG}"

section "复现：cmake --preset linux-system"
if ! have cmake; then
    record_fail "cmake 未安装"
else
    (cd "${SERVER_DIR}" && cmake --preset linux-system) > "${CONFIG_LOG}" 2>&1
    RC=$?
    if [ "${RC}" -ne 0 ]; then
        echo "  configure 失败（exit ${RC}），失败命令："
        echo "    cd ${SERVER_DIR} && cmake --preset linux-system"
        echo "  日志：${CONFIG_LOG}"
        echo "  ---- 关键输出 ----"
        grep -nE "CMake Error|error:|FATAL_ERROR|Could not find|not found" "${CONFIG_LOG}" | tail -20 || tail -30 "${CONFIG_LOG}"
        record_fail "configure"
    else
        echo "  configure 通过"
    fi
fi

if [ "${DO_BUILD}" -eq 1 ] && [ ${#FAILED[@]} -eq 0 ]; then
    JOBS_RESOLVED="$(resolve_jobs)"
    section "复现：cmake --build --preset linux-system（并发 ${JOBS_RESOLVED}）"
    (cd "${SERVER_DIR}" && cmake --build --preset linux-system -j"${JOBS_RESOLVED}") > "${BUILD_LOG}" 2>&1
    RC=$?
    if [ "${RC}" -ne 0 ]; then
        echo "  build 失败（exit ${RC}），失败命令："
        echo "    cd ${SERVER_DIR} && cmake --build --preset linux-system -j${JOBS_RESOLVED}"
        echo "  日志：${BUILD_LOG}"

        echo "  ---- 首个编译/链接错误 ----"
        FIRST_ERROR="$(grep -nE "error:|fatal error:|undefined reference|ld: |collect2: error|cannot find -l" "${BUILD_LOG}" | head -8)"
        if [ -n "${FIRST_ERROR}" ]; then
            echo "${FIRST_ERROR}"
        else
            tail -20 "${BUILD_LOG}"
        fi
        FIRST_FAILED="$(grep -n -A3 "^FAILED:" "${BUILD_LOG}" | head -8)"
        if [ -n "${FIRST_FAILED}" ]; then
            echo "  ---- 首个失败目标（ninja） ----"
            echo "${FIRST_FAILED}"
        fi
        if grep -qE "undefined reference|ld: |collect2: error|cannot find -l" "${BUILD_LOG}"; then
            echo "  链接错误提示：多为库缺失/ABI 不匹配（redis++、hiredis、MariaDB、gRPC）；"
            echo "    先跑 Deploy/dev_wsl_setup.sh 重装，再删构建目录 reconfigure。"
        fi

        echo "  ---- 内存与 OOM 迹象 ----"
        if have free; then
            free -h | sed 's/^/    /'
        else
            echo "    $(grep -E 'MemTotal|MemAvailable|SwapTotal|SwapFree' /proc/meminfo 2>/dev/null | tr '\n' ' ')"
        fi
        if grep -qiE "Killed signal|internal compiler error: Killed|cc1plus.*Killed|out of memory" "${BUILD_LOG}"; then
            echo "    发现被杀/OOM 迹象：编译器进程被系统终止，请降低 JOBS（例如 JOBS=4）后重试"
        fi
        if [ "${RC}" -eq 137 ] || [ "${RC}" -eq 143 ]; then
            echo "    退出码 ${RC} 通常是 SIGKILL/SIGTERM（多为 OOM Killer）"
        fi
        OOM_LINES="$(dmesg 2>/dev/null | grep -iE 'killed process|out of memory' | tail -5)"
        if [ -z "${OOM_LINES}" ] && have sudo; then
            OOM_LINES="$(sudo -n dmesg 2>/dev/null | grep -iE 'killed process|out of memory' | tail -5)"
        fi
        if [ -n "${OOM_LINES}" ]; then
            echo "    dmesg:"
            echo "${OOM_LINES}" | sed 's/^/      /'
        else
            echo "    dmesg 无 OOM 记录（或无权读取；WSL 可执行 dmesg | grep -i killed）"
        fi

        record_fail "build"
    else
        echo "  build 通过，产物：${BUILD_DIR}/bin"
    fi
fi

section "结论"
if [ ${#FAILED[@]} -eq 0 ]; then
    echo "  环境检查通过。"
    if [ "${DO_BUILD}" -eq 0 ]; then
        echo "  如需完整验证：bash Deploy/dev_wsl_diagnose.sh --build"
    fi
    exit 0
else
    echo "  失败点：${FAILED[*]}"
    echo "  请把上面“关键输出/首个错误”和发行版信息一起反馈。"
    exit 1
fi
