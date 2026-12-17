#pragma once

#include <grpc++/grpc++.h>
#include <memory>
#include <string>

class TradingServiceImpl final : public ::TradingService::Service
{
public:
    TradingServiceImpl();
    ~TradingServiceImpl() override;

    grpc::Status CreateListing(
        grpc::ServerContext* context,
        const ::CreateListingRequest* request,
        ::CreateListingResponse* response) override;

    grpc::Status CancelListing(
        grpc::ServerContext* context,
        const ::CancelListingRequest* request,
        ::CancelListingResponse* response) override;

    grpc::Status GetListings(
        grpc::ServerContext* context,
        const ::GetListingsRequest* request,
        ::GetListingsResponse* response) override;

    grpc::Status PurchaseItem(
        grpc::ServerContext* context,
        const ::PurchaseItemRequest* request,
        ::PurchaseItemResponse* response) override;
};