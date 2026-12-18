#include "TradingServiceImpl.h"
#include "TradingManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"

TradingServiceImpl::TradingServiceImpl()
{
}

TradingServiceImpl::~TradingServiceImpl()
{
}

grpc::Status TradingServiceImpl::CreateListing(
    grpc::ServerContext* context,
    const ::TradingService::CreateListingRequest* request,
    ::TradingService::CreateListingResponse* response)
{
    uint64_t seller_id = request->seller_steam_id();
    uint32_t item_id = request->item_id();
    uint32_t price = request->price();

    LOG_INFO("CreateListing request: seller={}, item={}, price={}", seller_id, item_id, price);

    if (!TradingManager::Instance().IsItemTradeable(item_id))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    uint64_t listing_id = TradingManager::Instance().CreateListing(seller_id, item_id, price);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_listing_id(listing_id);

    return grpc::Status::OK;
}

grpc::Status TradingServiceImpl::CancelListing(
    grpc::ServerContext* context,
    const ::TradingService::CancelListingRequest* request,
    ::TradingService::CancelListingResponse* response)
{
    uint64_t listing_id = request->listing_id();
    uint64_t seller_id = request->seller_steam_id();

    LOG_INFO("CancelListing request: listing={}, seller={}", listing_id, seller_id);

    if (TradingManager::Instance().CancelListing(listing_id, seller_id))
    {
        response->set_error_code(ErrorCode::SUCCESS);
    }
    else
    {
        response->set_error_code(ErrorCode::FAILED);
    }

    return grpc::Status::OK;
}

grpc::Status TradingServiceImpl::GetListings(
    grpc::ServerContext* context,
    const ::TradingService::GetListingsRequest* request,
    ::TradingService::GetListingsResponse* response)
{
    LOG_INFO("GetListings request");

    auto listings = TradingManager::Instance().GetActiveListings();

    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& listing : listings)
    {
        auto* l = response->add_listings();
        l->set_listing_id(listing->listing_id);
        l->set_seller_steam_id(listing->seller_id);
        l->set_item_id(listing->item_id);
        l->set_price(listing->price);
        l->set_status(static_cast<uint32_t>(listing->status));
    }

    return grpc::Status::OK;
}

grpc::Status TradingServiceImpl::PurchaseItem(
    grpc::ServerContext* context,
    const ::TradingService::PurchaseItemRequest* request,
    ::TradingService::PurchaseItemResponse* response)
{
    uint64_t listing_id = request->listing_id();
    uint64_t buyer_id = request->buyer_steam_id();

    LOG_INFO("PurchaseItem request: listing={}, buyer={}", listing_id, buyer_id);

    if (TradingManager::Instance().PurchaseItem(listing_id, buyer_id))
    {
        uint32_t tax = TradingManager::Instance().CalculateTax(request->price());
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_tax_amount(tax);
    }
    else
    {
        response->set_error_code(ErrorCode::FAILED);
    }

    return grpc::Status::OK;
}