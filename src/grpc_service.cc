#include "grpc_service.h"
#include <iostream>

namespace autonet {

ClusterUiBasicServiceImpl::ClusterUiBasicServiceImpl(CanGateway* gateway)
    : gateway_(gateway) {}

grpc::Status ClusterUiBasicServiceImpl::Subscribe(
    grpc::ServerContext* context,
    const autonet::cluster::SubscribeRequest* /*request*/,
    grpc::ServerWriter<autonet::cluster::ClusterUiBasic>* writer) {

    auto session = gateway_->subscribe();
    std::cout << "[gRPC] client subscribed\n";

    while (!context->IsCancelled()) {
        autonet::cluster::ClusterUiBasic msg;
        if (session->pop(msg, std::chrono::milliseconds(500))) {
            if (!writer->Write(msg))
                break;
        }
    }

    gateway_->unsubscribe(session);
    std::cout << "[gRPC] client unsubscribed\n";
    return grpc::Status::OK;
}

} // namespace autonet
