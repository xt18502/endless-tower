# P0 Linux 构建镜像：编译 10 个进程（网关 + 9 个服务），端口 8000-8009。
# 说明：P0 阶段采用单阶段镜像，镜像内保留编译工具链；运行镜像瘦身排入 P1。
FROM debian:trixie-slim

ARG REDIS_PLUS_PLUS_VERSION=1.3.14

ENV DEBIAN_FRONTEND=noninteractive \
    VCPKG_DISABLE_METRICS=1

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential \
        ca-certificates \
        cmake \
        default-libmysqlclient-dev \
        git \
        libgrpc++-dev \
        libhiredis-dev \
        libprotobuf-dev \
        libspdlog-dev \
        libssl-dev \
        ninja-build \
        nlohmann-json3-dev \
        pkg-config \
        protobuf-compiler \
        protobuf-compiler-grpc \
    && rm -rf /var/lib/apt/lists/*

# Debian 没有 redis-plus-plus 包，源码编译安装
RUN git clone --depth 1 --branch "${REDIS_PLUS_PLUS_VERSION}" \
        https://github.com/sewenew/redis-plus-plus.git /tmp/redis-plus-plus \
    && cmake -S /tmp/redis-plus-plus -B /tmp/redis-plus-plus/build \
        -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DREDIS_PLUS_PLUS_BUILD_TEST=OFF \
        -DREDIS_PLUS_PLUS_BUILD_STATIC=OFF \
    && cmake --build /tmp/redis-plus-plus/build --parallel \
    && cmake --install /tmp/redis-plus-plus/build \
    && rm -rf /tmp/redis-plus-plus \
    && ldconfig

WORKDIR /opt/endless-tower

COPY . /opt/endless-tower

RUN cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build --parallel

WORKDIR /opt/endless-tower

ENV ENDLESS_TOWER_CONFIG=/opt/endless-tower/Config/service_config.json \
    ENDLESS_TOWER_LOG_DIR=/var/log/endless-tower

RUN mkdir -p /var/log/endless-tower

EXPOSE 8000 8001 8002 8003 8004 8005 8006 8007 8008 8009

# 单容器默认只起网关占位进程；生产按服务拆容器时覆盖 command
CMD ["./build/bin/Gateway"]
