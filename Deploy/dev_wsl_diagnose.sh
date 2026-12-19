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

section() { printf '\n\033[1;36m== %s ==\033[0m\n' "$*"; }
item() { printf '  %-22s %s\n' "$1" "$2"; }
have() { command -v "$1" >/dev/null 2>&1; }
version_of() { "$@" 2>/dev/null | head -1 || true; }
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
elif have mysql_config; then
    item "mysql_config" "$(version_of mysql_config --version)"
else
    item "mysql_config" "缺失：apt install libmariadb-dev"
fi
item "mysql.h" "$(first_existing /usr/include/mysql/mysql.h /usr/include/mariadb/mysql.h)"
item "libmariadb" "$(first_existing /usr/lib/x86_64-linux-gnu/libmariadb.so /usr/local/lib/libmariadb.so)"

section "Redis / redis-plus-plus"
item "redis-server" "$(have redis-server && version_of redis-server --version || echo '缺失：apt install redis-server')"
item "redis-cli" "$(have redis-cli && version_of redis-cli --version || echo '缺失：apt install redis-tools')"
REDISPP_HEADER="$(first_existing /usr/include/sw/redis++/redis++.h /usr/local/include/sw/redis++/redis++.h)"
item "redis++.h" "${REDISPP_HEADER}"
item "libredis++" "$(first_existing /usr/lib/x86_64-linux-gnu/libredis++.so /usr/local/lib/libredis++.so)"

section "配置"
item "仓库" "${REPO_ROOT}"
item "构建目录" "${BUILD_DIR}"
item "配置日志" "${CONFIG_LOG}"

if [ "${FRESH}" -eq 1 ]; then
    echo "  清空构建目录..."
    rm -rf "${BUILD_DIR}"
fi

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
    section "复现：cmake --build --preset linux-system"
    (cd "${SERVER_DIR}" && cmake --build --preset linux-system -j"$(nproc)") > "${BUILD_LOG}" 2>&1
    RC=$?
    if [ "${RC}" -ne 0 ]; then
        echo "  build 失败（exit ${RC}），失败命令："
        echo "    cd ${SERVER_DIR} && cmake --build --preset linux-system -j\$(nproc)"
        echo "  日志：${BUILD_LOG}"
        echo "  ---- 首个错误 ----"
        grep -nE "error:|Error" "${BUILD_LOG}" | head -15 || tail -30 "${BUILD_LOG}"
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
