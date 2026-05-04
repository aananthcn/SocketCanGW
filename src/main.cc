#include <atomic>
#include <csignal>
#include <iostream>
#include <thread>

#include "can_gateway.h"
#include "vhal_pusher.h"

static std::atomic<bool> g_shutdown{false};
static void signal_handler(int) { g_shutdown = true; }

int main() {
    std::signal(SIGINT,  signal_handler);
    std::signal(SIGTERM, signal_handler);

    autonet::VhalPusher pusher;
    pusher.start();  // connects to vhal-core at localhost:50051

    autonet::CanGateway gateway(&pusher);
    if (!gateway.init()) {
        std::cerr << "Initialization failed — ensure at least one canX or vcanX "
                     "interface is up\n";
        return 1;
    }
    gateway.run();

    std::cout << "socket-can-gw running — pushing to vhal-core at localhost:50051\n";

    while (!g_shutdown)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

    std::cout << "Shutting down...\n";
    gateway.shutdown();
    pusher.stop();
    return 0;
}
