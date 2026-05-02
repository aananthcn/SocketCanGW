#pragma once
#include <string>
#include <functional>
#include <thread>
#include <atomic>
#include <linux/can.h>

namespace autonet {

using FrameCallback = std::function<void(const std::string& iface, const can_frame&)>;

// Owns one SocketCAN raw socket and a dedicated reader thread.
class SocketCanIface {
public:
    explicit SocketCanIface(std::string iface_name);
    ~SocketCanIface();

    // Opens the raw CAN socket. Returns false on failure.
    bool open();

    // Starts the reader thread; cb is called for every received frame.
    void start(FrameCallback cb);

    // Stops the reader thread and closes the socket.
    void stop();

    const std::string& name() const { return iface_name_; }

private:
    void read_loop();

    std::string          iface_name_;
    int                  fd_{-1};
    std::atomic<bool>    running_{false};
    std::thread          thread_;
    FrameCallback        callback_;
};

} // namespace autonet
