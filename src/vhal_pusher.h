#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

// Proto headers must come before any full grpcpp header (grpcpp.h pulls in
// server_builder.h → event_engine/port.h → netdb.h which #define TRY_AGAIN,
// conflicting with StatusCode.pb.h's enum value of the same name).
#include "VehicleServer.grpc.pb.h"

namespace autonet {

// Decoded CAN signals mapped to VHAL properties polled by cluster-ui.
struct CanSnapshot {
    // DrivetrainStatus (CAN 0x100)
    float   speed_kmh{0.0f};
    float   rpm{0.0f};
    int32_t gear{0};      // VehicleGear enum — DBC values match VHAL exactly

    // EngineHealth (CAN 0x101)
    float   coolant_c{0.0f};

    // FuelRange (CAN 0x102)
    float   fuel_pct{0.0f};  // 0–100 %

    // VehicleStatus (CAN 0x103)
    bool    hand_brake{false};
};

// VHAL property IDs — matches VehicleProperty.aidl + type/area encoding
namespace VhalPropId {
    constexpr int32_t PERF_VEHICLE_SPEED  = 0x11600207; // float, m/s
    constexpr int32_t ENGINE_RPM          = 0x11600305; // float, rpm
    constexpr int32_t ENGINE_COOLANT_TEMP = 0x11600301; // float, °C
    constexpr int32_t FUEL_LEVEL          = 0x11600307; // float, ml (50L tank → 1%=500ml)
    constexpr int32_t GEAR_SELECTION      = 0x11400400; // int32, VehicleGear enum
    constexpr int32_t PARKING_BRAKE_ON    = 0x11200402; // int32 bool (0/1)
}

// Pushes CanSnapshot updates to vhal-core via gRPC SetValues.
//
// Runs a background worker thread so CAN reader threads are never blocked.
// The latest snapshot overwrites any pending one — stale queuing is avoided.
// Connection errors are logged and retried automatically by gRPC.
class VhalPusher {
public:
    void start(const std::string& addr = "localhost:50051");
    void stop();

    // Enqueue a snapshot for the worker thread to push. Non-blocking.
    void push(const CanSnapshot& snapshot);

private:
    void worker_loop();
    void do_set_values(const CanSnapshot& snap);

    std::unique_ptr<
        android::hardware::automotive::vehicle::proto::VehicleServer::Stub
    > stub_;

    std::mutex               mu_;
    std::condition_variable  cv_;
    std::optional<CanSnapshot> pending_;
    std::atomic<bool>        running_{false};
    std::thread              worker_;
};

} // namespace autonet
