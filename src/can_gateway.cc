#include "can_gateway.h"
#include "can_decoder.h"
#include "can_defs.h"

#include <net/if.h>
#include <linux/can.h>
#include <chrono>
#include <iostream>
#include <thread>

namespace autonet {

CanGateway::CanGateway(VhalPusher* pusher)
    : pusher_(pusher)
    , last_rx_time_(std::chrono::steady_clock::now()) {}

CanGateway::~CanGateway() { shutdown(); }

bool CanGateway::init() {
    struct if_nameindex* ifaces = ::if_nameindex();
    if (!ifaces) {
        std::cerr << "if_nameindex() failed\n";
        return false;
    }
    for (auto* p = ifaces; p->if_index != 0; ++p) {
        std::string name = p->if_name;
        if (name.rfind("can",  0) == 0 ||
            name.rfind("vcan", 0) == 0) {
            auto iface = std::make_unique<SocketCanIface>(name);
            if (iface->open()) {
                std::cout << "Opened CAN interface: " << name << "\n";
                ifaces_.push_back(std::move(iface));
            }
        }
    }
    ::if_freenameindex(ifaces);

    if (ifaces_.empty()) {
        std::cerr << "No CAN interfaces found (bring up canX or vcanX first)\n";
        return false;
    }
    return true;
}

void CanGateway::run() {
    running_ = true;
    auto cb  = [this](const std::string& iface, const can_frame& frame) {
        on_frame(iface, frame);
    };
    for (auto& iface : ifaces_)
        iface->start(cb);
    watchdog_thread_ = std::thread(&CanGateway::watchdog_loop, this);
}

void CanGateway::shutdown() {
    running_ = false;
    for (auto& iface : ifaces_)
        iface->stop();
    if (watchdog_thread_.joinable())
        watchdog_thread_.join();
}

void CanGateway::on_frame(const std::string& /*iface*/, const can_frame& frame) {
    uint32_t can_id    = frame.can_id & CAN_EFF_MASK;
    const uint8_t* data = frame.data;

    {
        std::unique_lock<std::mutex> lk(data_mu_);
        switch (can_id) {
        case kCanIdDrivetrainStatus: decode_drivetrain(data);    break;
        case kCanIdEngineHealth:     decode_engine_health(data); break;
        case kCanIdFuelRange:        decode_fuel_range(data);    break;
        case kCanIdVehicleStatus:    decode_vehicle_status(data);break;
        default:                     return;
        }
        last_rx_time_ = std::chrono::steady_clock::now();
    }

    CanSnapshot snap;
    {
        std::unique_lock<std::mutex> lk(data_mu_);
        snap = last_known_;
    }
    pusher_->push(snap);
}

void CanGateway::decode_drivetrain(const uint8_t* data) {
    last_known_.speed_kmh = static_cast<float>(decode_signal(data, kSigSpeed));
    last_known_.rpm       = static_cast<float>(decode_signal(data, kSigRpm));
    last_known_.gear      = static_cast<int32_t>(
        extract_bits(data, kSigGear.start_bit, kSigGear.bit_length));
}

void CanGateway::decode_engine_health(const uint8_t* data) {
    last_known_.coolant_c = static_cast<float>(decode_signal(data, kSigCoolant));
}

void CanGateway::decode_fuel_range(const uint8_t* data) {
    last_known_.fuel_pct = static_cast<float>(decode_signal(data, kSigFuelPct));
}

void CanGateway::decode_vehicle_status(const uint8_t* data) {
    last_known_.hand_brake = decode_bit(data, kBitHandBrake);
}

void CanGateway::watchdog_loop() {
    using namespace std::chrono;
    auto last_wd_send = steady_clock::now();

    while (running_) {
        std::this_thread::sleep_for(milliseconds(100));
        auto now = steady_clock::now();

        bool stale = false;
        CanSnapshot snap;
        {
            std::unique_lock<std::mutex> lk(data_mu_);
            stale = (now - last_rx_time_) >= seconds(1);
            if (stale) snap = last_known_;
        }

        if (stale && (now - last_wd_send) >= seconds(1)) {
            pusher_->push(snap);
            last_wd_send = now;
        } else if (!stale) {
            last_wd_send = now;
        }
    }
}

} // namespace autonet
