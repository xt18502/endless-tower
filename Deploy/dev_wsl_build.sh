#!/usr/bin/env bash
# WSL2 开发构建：cmake --preset linux-system + 编译，产物在 Server/out/build/linux-system/bin
#
# 额外参数会透传给 configure（例如 -DCMAKE_BUILD_TYPE=Debug）。
# 用法：bash Deploy/dev_wsl_build.sh [额外 cmake 参数...]
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SERVER_DIR="${REPO_ROOT}/Server"
BUILD_DIR="${SERVER_DIR}/out/build/linux-system"

log() { printf '\n\033[1;36m==> %s\033[0m\n' "$*"; }

command -v cmake >/dev/null 2>&1 || { echo "未找到 cmake，请先执行 Deploy/dev_wsl_setup.sh" >&2; exit 1; }

cd "${SERVER_DIR}"

log "配置（linux-system preset）"
cmake --preset linux-system "$@"

log "编译（$(nproc) 并发）"
cmake --build --preset linux-system -j"$(nproc)"

[ -d "${BUILD_DIR}/bin" ] || { echo "构建目录缺少 bin/，请检查 preset 输出" >&2; exit 1; }

log "构建完成：${BUILD_DIR}/bin"
ls -1 "${BUILD_DIR}/bin"
