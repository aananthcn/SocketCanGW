#pragma once
#include <vector>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <list>
#include <thread>
#include <atomic>
#include <chrono>
#include <linux/can.h>

#include "ClusterUiBasic.grpc.pb.h"
#include "socket_can_iface.h"

namespace autonet {

// One session per connected gRPC subscriber. Thread-safe queue with blocking pop.
class SubscriberSession {
public:
    void push(const autonet::cluster::ClusterUiBasic& msg);

    // Blocks up to |timeout|. Returns false if the session was closed or timed out.
    bool pop(autonet::cluster::ClusterUiBasic& out, std::chrono::milliseconds timeout);

    void close();

private:
    std::mutex                                  mu_;
    std::condition_variable                     cv_;
    std::queue<autonet::cluster::ClusterUiBasic> queue_;
    bool                                        closed_{false};
};

// Manages all open CAN interfaces and converts frames into protobuf messages.
//
// Threading:
//   - One reader thread per CAN interface (inside SocketCanIface).
//   - One watchdog thread that re-broadcasts last-known values every second
//     when no CAN frames arrive.
//   - Subscriber sessions are safe to push/pop from any thread.
class CanGateway {
public:
    CanGateway();
    ~CanGateway();

    // Discovers and opens all canX / vcanX interfaces. Returns false if none found.
    bool init();

    // Starts all reader threads and the watchdog thread.
    void run();

    // Stops all threads and closes sockets; closes all subscriber sessions.
    void shutdown();

    // Returns a new session that will receive every ClusterUiBasic broadcast.
    std::shared_ptr<SubscriberSession> subscribe();

    // Deregisters and closes the session.
    void unsubscribe(std::shared_ptr<SubscriberSession> session);

private:
    void on_frame(const std::string& iface, const can_frame& frame);
    void decode_drivetrain(const uint8_t* data);
    void decode_engine_health(const uint8_t* data);
    void decode_fuel_range(const uint8_t* data);
    void decode_vehicle_status(const uint8_t* data);
    void broadcast(const autonet::cluster::ClusterUiBasic& msg);
    void watchdog_loop();

    std::vector<std::unique_ptr<SocketCanIface>> ifaces_;

    // Protects last_known_ and last_rx_time_.
    std::mutex                               data_mu_;
    autonet::cluster::ClusterUiBasic         last_known_;
    std::chrono::steady_clock::time_point    last_rx_time_;

    std::mutex                               sub_mu_;
    std::list<std::shared_ptr<SubscriberSession>> subscribers_;

    std::thread          watchdog_thread_;
    std::atomic<bool>    running_{false};
};

} // namespace autonet
