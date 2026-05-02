#include "can_gateway.h"
#include "can_decoder.h"
#include "can_defs.h"

#include <net/if.h>
#include <linux/can.h>
#include <iostream>
#include <chrono>
#include <thread>

namespace autonet {

// SubscriberSession -------------------------------------------------------

void SubscriberSession::push(const autonet::cluster::ClusterUiBasic& msg) {
    std::unique_lock<std::mutex> lk(mu_);
    if (closed_) return;
    queue_.push(msg);
    cv_.notify_one();
}

bool SubscriberSession::pop(autonet::cluster::ClusterUiBasic& out,
                             std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lk(mu_);
    cv_.wait_for(lk, timeout, [this] { return !queue_.empty() || closed_; });
    if (closed_ || queue_.empty()) return false;
    out = queue_.front();
    queue_.pop();
    return true;
}

void SubscriberSession::close() {
    std::unique_lock<std::mutex> lk(mu_);
    closed_ = true;
    cv_.notify_all();
}

// CanGateway --------------------------------------------------------------

CanGateway::CanGateway()
    : last_rx_time_(std::chrono::steady_clock::now()) {}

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
    std::unique_lock<std::mutex> lk(sub_mu_);
    for (auto& s : subscribers_)
        s->close();
}

std::shared_ptr<SubscriberSession> CanGateway::subscribe() {
    auto session = std::make_shared<SubscriberSession>();
    std::unique_lock<std::mutex> lk(sub_mu_);
    subscribers_.push_back(session);
    return session;
}

void CanGateway::unsubscribe(std::shared_ptr<SubscriberSession> session) {
    session->close();
    std::unique_lock<std::mutex> lk(sub_mu_);
    subscribers_.remove(session);
}

void CanGateway::on_frame(const std::string& /*iface*/, const can_frame& frame) {
    // Strip EFF/RTR/ERR flags to get the bare 29-bit CAN ID.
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

    autonet::cluster::ClusterUiBasic snapshot;
    {
        std::unique_lock<std::mutex> lk(data_mu_);
        snapshot = last_known_;
    }
    broadcast(snapshot);
}

void CanGateway::decode_drivetrain(const uint8_t* data) {
    auto* d = last_known_.mutable_drivetrain();
    d->set_speed_kmh   (static_cast<float>(decode_signal(data, kSigSpeed)));
    d->set_engine_rpm  (static_cast<float>(decode_signal(data, kSigRpm)));
    d->set_throttle_pos(static_cast<float>(decode_signal(data, kSigThrottle)));

    // Cast raw gear value to proto Gear enum; unknown values are preserved in proto3.
    auto gear_raw = static_cast<int>(extract_bits(data, kSigGear.start_bit,
                                                  kSigGear.bit_length));
    d->set_gear(static_cast<autonet::cluster::Gear>(gear_raw));
}

void CanGateway::decode_engine_health(const uint8_t* data) {
    auto* e = last_known_.mutable_engine_health();
    e->set_coolant_temp   (static_cast<float>(decode_signal(data, kSigCoolant)));
    e->set_oil_pressure   (static_cast<float>(decode_signal(data, kSigOilPres)));
    e->set_battery_voltage(static_cast<float>(decode_signal(data, kSigBattery)));
    e->set_engine_load    (static_cast<float>(decode_signal(data, kSigEngLoad)));
}

void CanGateway::decode_fuel_range(const uint8_t* data) {
    auto* f = last_known_.mutable_fuel_range();
    f->set_fuel_level_pct(static_cast<float>(decode_signal(data, kSigFuelPct)));
    f->set_range_km      (static_cast<uint32_t>(decode_signal(data, kSigRangeKm)));
}

void CanGateway::decode_vehicle_status(const uint8_t* data) {
    auto* v = last_known_.mutable_vehicle_status();
    v->set_turn_left       (decode_bit(data, kBitTurnLeft));
    v->set_turn_right      (decode_bit(data, kBitTurnRight));
    v->set_hand_brake      (decode_bit(data, kBitHandBrake));
    v->set_door_open_rf    (decode_bit(data, kBitDoorRF));
    v->set_door_open_lf    (decode_bit(data, kBitDoorLF));
    v->set_door_open_rr    (decode_bit(data, kBitDoorRR));
    v->set_door_open_lr    (decode_bit(data, kBitDoorLR));
    v->set_door_open_bonnet(decode_bit(data, kBitDoorBonnet));
    v->set_door_open_boot  (decode_bit(data, kBitDoorBoot));
    v->set_door_open_top   (decode_bit(data, kBitDoorTop));
    v->set_check_engine    (decode_bit(data, kBitCheckEngine));
    v->set_low_fuel        (decode_bit(data, kBitLowFuel));
    v->set_seat_belt       (decode_bit(data, kBitSeatBelt));
    v->set_high_beam       (decode_bit(data, kBitHighBeam));
}

void CanGateway::broadcast(const autonet::cluster::ClusterUiBasic& msg) {
    std::unique_lock<std::mutex> lk(sub_mu_);
    for (auto& s : subscribers_)
        s->push(msg);
}

void CanGateway::watchdog_loop() {
    using namespace std::chrono;
    auto last_wd_send = steady_clock::now();

    while (running_) {
        std::this_thread::sleep_for(milliseconds(100));
        auto now = steady_clock::now();

        bool stale = false;
        autonet::cluster::ClusterUiBasic snapshot;
        {
            std::unique_lock<std::mutex> lk(data_mu_);
            stale = (now - last_rx_time_) >= seconds(1);
            if (stale) snapshot = last_known_;
        }

        if (stale && (now - last_wd_send) >= seconds(1)) {
            // No CAN data for ≥1 s: re-broadcast last known values.
            broadcast(snapshot);
            last_wd_send = now;
        } else if (!stale) {
            // CAN data is flowing normally: keep watchdog timer aligned.
            last_wd_send = now;
        }
    }
}

} // namespace autonet
