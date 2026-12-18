#pragma once

#include "trading.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>

class TradingServiceImpl final : public ::TradingService::TradingService::Service
{
public:
    TradingServiceImpl();
    ~TradingServiceImpl() override;

    grpc::Status CreateListing(
        grpc::ServerContext* context,
        const ::TradingService::CreateListingRequest* request,
        ::TradingService::CreateListingResponse* response) override;

    grpc::Status CancelListing(
        grpc::ServerContext* context,
        const ::TradingService::CancelListingRequest* request,
        ::TradingService::CancelListingResponse* response) override;

    grpc::Status GetListings(
        grpc::ServerContext* context,
        const ::TradingService::GetListingsRequest* request,
        ::TradingService::GetListingsResponse* response) override;

    grpc::Status PurchaseItem(
        grpc::ServerContext* context,
        const ::TradingService::PurchaseItemRequest* request,
        ::TradingService::PurchaseItemResponse* response) override;
};
