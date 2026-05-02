#include "socket_can_iface.h"

#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <linux/can/raw.h>
#include <unistd.h>
#include <cstring>
#include <iostream>

namespace autonet {

SocketCanIface::SocketCanIface(std::string iface_name)
    : iface_name_(std::move(iface_name)) {}

SocketCanIface::~SocketCanIface() { stop(); }

bool SocketCanIface::open() {
    fd_ = ::socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (fd_ < 0) {
        std::cerr << "[" << iface_name_ << "] socket() failed\n";
        return false;
    }

    struct ifreq ifr{};
    std::strncpy(ifr.ifr_name, iface_name_.c_str(), IFNAMSIZ - 1);
    if (::ioctl(fd_, SIOCGIFINDEX, &ifr) < 0) {
        std::cerr << "[" << iface_name_ << "] SIOCGIFINDEX failed\n";
        ::close(fd_);
        fd_ = -1;
        return false;
    }

    struct sockaddr_can addr{};
    addr.can_family  = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;
    if (::bind(fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::cerr << "[" << iface_name_ << "] bind() failed\n";
        ::close(fd_);
        fd_ = -1;
        return false;
    }
    return true;
}

void SocketCanIface::start(FrameCallback cb) {
    callback_ = std::move(cb);
    running_  = true;
    thread_   = std::thread(&SocketCanIface::read_loop, this);
}

void SocketCanIface::stop() {
    running_ = false;
    if (fd_ >= 0) {
        ::shutdown(fd_, SHUT_RDWR);
        ::close(fd_);
        fd_ = -1;
    }
    if (thread_.joinable())
        thread_.join();
}

void SocketCanIface::read_loop() {
    std::cout << "[" << iface_name_ << "] reader started\n";
    while (running_) {
        can_frame frame{};
        ssize_t n = ::read(fd_, &frame, sizeof(frame));
        if (n < 0) {
            if (running_)
                std::cerr << "[" << iface_name_ << "] read() error\n";
            break;
        }
        if (n < static_cast<ssize_t>(sizeof(can_frame)))
            continue;
        callback_(iface_name_, frame);
    }
    std::cout << "[" << iface_name_ << "] reader stopped\n";
}

} // namespace autonet
