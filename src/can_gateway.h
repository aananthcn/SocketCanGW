#pragma once
#include <atomic>
#include <chrono>
#include <linux/can.h>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "socket_can_iface.h"
#include "vhal_pusher.h"

namespace autonet {

// Manages all open CAN interfaces and converts frames into VHAL property updates.
//
// Threading:
//   - One reader thread per CAN interface (inside SocketCanIface).
//   - One watchdog thread that re-pushes last-known values every second
//     when no CAN frames arrive.
class CanGateway {
public:
    explicit CanGateway(VhalPusher* pusher);
    ~CanGateway();

    // Discovers and opens all canX / vcanX interfaces. Returns false if none found.
    bool init();

    // Starts all reader threads and the watchdog thread.
    void run();

    // Stops all threads and closes sockets.
    void shutdown();

private:
    void on_frame(const std::string& iface, const can_frame& frame);
    void decode_drivetrain(const uint8_t* data);
    void decode_engine_health(const uint8_t* data);
    void decode_fuel_range(const uint8_t* data);
    void decode_vehicle_status(const uint8_t* data);
    void watchdog_loop();

    VhalPusher*                              pusher_;
    std::vector<std::unique_ptr<SocketCanIface>> ifaces_;

    std::mutex                              data_mu_;
    CanSnapshot                             last_known_;
    std::chrono::steady_clock::time_point   last_rx_time_;

    std::thread       watchdog_thread_;
    std::atomic<bool> running_{false};
};

} // namespace autonet
