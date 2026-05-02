#pragma once
#include <grpcpp/grpcpp.h>
#include "ClusterUiBasic.grpc.pb.h"
#include "can_gateway.h"

namespace autonet {

class ClusterUiBasicServiceImpl final
    : public autonet::cluster::ClusterUiBasicService::Service {
public:
    explicit ClusterUiBasicServiceImpl(CanGateway* gateway);

    // Blocks until the client disconnects, streaming ClusterUiBasic messages.
    grpc::Status Subscribe(
        grpc::ServerContext* context,
        const autonet::cluster::SubscribeRequest* request,
        grpc::ServerWriter<autonet::cluster::ClusterUiBasic>* writer) override;

private:
    CanGateway* gateway_;
};

} // namespace autonet
