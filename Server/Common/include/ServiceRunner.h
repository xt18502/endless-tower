#pragma once

#include <grpcpp/grpcpp.h>
#include <cstdint>
#include <string>

// Starts a gRPC server for one microservice, using Config/service_config.json
// for the listening port and log directory. Blocks until SIGINT/SIGTERM.
//
// Returns 0 on a clean shutdown, non-zero when the server could not start.
int RunService(const std::string& service_name, uint16_t default_port, grpc::Service* service);
