#include "vhal_pusher.h"
// grpcpp.h after vhal_pusher.h: StatusCode.pb.h is already parsed (include
// guard set) so netdb.h's #define TRY_AGAIN cannot corrupt the enum.
#include <grpcpp/grpcpp.h>

#include <iostream>
#include <time.h>

namespace autonet {

namespace vhal_proto = android::hardware::automotive::vehicle::proto;

static int64_t boot_time_ns() {
    struct timespec ts{};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1'000'000'000LL + ts.tv_nsec;
}

static void add_float(vhal_proto::VehiclePropValueRequests& req,
                      int64_t req_id, int32_t prop_id, float val) {
    auto* r = req.add_requests();
    r->set_request_id(req_id);
    auto* v = r->mutable_value();
    v->set_prop(prop_id);
    v->set_area_id(0);
    v->set_timestamp(boot_time_ns());
    v->add_float_values(val);
}

static void add_int32(vhal_proto::VehiclePropValueRequests& req,
                      int64_t req_id, int32_t prop_id, int32_t val) {
    auto* r = req.add_requests();
    r->set_request_id(req_id);
    auto* v = r->mutable_value();
    v->set_prop(prop_id);
    v->set_area_id(0);
    v->set_timestamp(boot_time_ns());
    v->add_int32_values(val);
}

// ── public ───────────────────────────────────────────────────────────────────

void VhalPusher::start(const std::string& addr) {
    auto ch = grpc::CreateChannel(addr, grpc::InsecureChannelCredentials());
    stub_   = vhal_proto::VehicleServer::NewStub(ch);
    running_.store(true);
    worker_ = std::thread(&VhalPusher::worker_loop, this);
    std::cout << "[socket-can-gw::VhalPusher] connecting to vhal-core at " << addr << "\n";
}

void VhalPusher::stop() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        running_.store(false);
    }
    cv_.notify_one();
    if (worker_.joinable()) worker_.join();
}

void VhalPusher::push(const CanSnapshot& snapshot) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        pending_ = snapshot;  // overwrites any unsent snapshot (no stale queuing)
    }
    cv_.notify_one();
}

// ── private ──────────────────────────────────────────────────────────────────

void VhalPusher::worker_loop() {
    while (true) {
        CanSnapshot snap;
        {
            std::unique_lock<std::mutex> lk(mu_);
            cv_.wait(lk, [this] {
                return pending_.has_value() || !running_.load();
            });
            if (!running_.load() && !pending_.has_value()) break;
            snap = *pending_;
            pending_.reset();
        }
        do_set_values(snap);
    }
}

void VhalPusher::do_set_values(const CanSnapshot& snap) {
    using namespace VhalPropId;

    vhal_proto::VehiclePropValueRequests req;
    int64_t id = 0;

    // PERF_VEHICLE_SPEED: m/s  (cluster-ui converts back to km/h: val * 3.6)
    add_float(req, id++, PERF_VEHICLE_SPEED,  snap.speed_kmh / 3.6f);
    add_float(req, id++, ENGINE_RPM,          snap.rpm);
    add_float(req, id++, ENGINE_COOLANT_TEMP, snap.coolant_c);
    // FUEL_LEVEL: millilitres  (cluster-ui: fuel_pct = ml / 50L_tank / 10 → 1%=500ml)
    add_float(req, id++, FUEL_LEVEL,          snap.fuel_pct * 500.0f);
    add_int32(req, id++, GEAR_SELECTION,      snap.gear);
    add_int32(req, id++, PARKING_BRAKE_ON,    snap.hand_brake ? 1 : 0);

    grpc::ClientContext ctx;
    vhal_proto::SetValueResults results;
    auto status = stub_->SetValues(&ctx, req, &results);
    if (!status.ok()) {
        std::cerr << "[socket-can-gw::VhalPusher] SetValues failed: "
                  << status.error_message() << "\n";
    }
}

} // namespace autonet
