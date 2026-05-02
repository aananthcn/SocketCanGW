#include <iostream>
#include <csignal>
#include <atomic>
#include <thread>
#include <chrono>

#include <grpcpp/grpcpp.h>

#include "can_gateway.h"
#include "grpc_service.h"

static std::atomic<bool> g_shutdown{false};

static void signal_handler(int) { g_shutdown = true; }

int main() {
    std::signal(SIGINT,  signal_handler);
    std::signal(SIGTERM, signal_handler);

    autonet::CanGateway gateway;
    if (!gateway.init()) {
        std::cerr << "Initialization failed — ensure at least one canX or vcanX "
                     "interface is up\n";
        return 1;
    }
    gateway.run();

    autonet::ClusterUiBasicServiceImpl service(&gateway);

    grpc::ServerBuilder builder;
    builder.AddListeningPort("0.0.0.0:50051", grpc::InsecureServerCredentials());
    builder.RegisterService(&service);

    auto server = builder.BuildAndStart();
    std::cout << "SocketCanGW listening on 0.0.0.0:50051\n";

    while (!g_shutdown)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

    std::cout << "Shutting down...\n";
    server->Shutdown();
    gateway.shutdown();
    return 0;
}
