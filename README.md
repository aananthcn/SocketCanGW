# SocketCanGW

A CAN-to-gRPC gateway that bridges SocketCAN interfaces to Ethernet.
It discovers all `canX` / `vcanX` interfaces, listens for CAN frames in
dedicated threads, decodes them against the AutoNET DBC signal layout, and
streams protobuf-encoded updates to gRPC subscribers in real time.

When no CAN data arrives for more than 1 second, the last known snapshot is
re-broadcast every second (safety watchdog).

---

## Prerequisites

### System packages

```bash
sudo apt update
sudo apt install -y \
    can-utils \
    cmake \
    build-essential \
    pkg-config \
    python3-pip
```

### Conan 2

```bash
pip3 install --user conan
conan profile detect   # auto-detects compiler settings (run once)
```

### Virtual CAN (for testing without hardware)

```bash
sudo modprobe vcan
sudo ip link add dev vcan0 type vcan && sudo ip link set up vcan0
```

---

## Building

```bash
# From the SocketCanGW directory:

# 1. Fetch and build dependencies (gRPC, protobuf, etc.) — first run takes a few minutes
conan install . --output-folder=build --build=missing

# 2. Configure
cmake -B build \
      -DCMAKE_TOOLCHAIN_FILE=build/conan_toolchain.cmake \
      -DCMAKE_BUILD_TYPE=Release

# 3. Compile
cmake --build build
```

The binary lands at:

```
build/socket_can_gw
```

---

## Running

```bash
./build/socket_can_gw
```

The gateway:
1. Discovers all `canX` / `vcanX` interfaces currently up.
2. Opens a raw SocketCAN socket for each and starts a reader thread.
3. Starts a gRPC server on **`0.0.0.0:50051`**.

Example startup output:

```
Opened CAN interface: vcan0
SocketCanGW listening on 0.0.0.0:50051
```

---

## Injecting Test CAN Frames

Use `cansend` (from `can-utils`) to inject frames manually:

```bash
# DrivetrainStatus — 100 km/h, 2000 rpm, DRIVE (8), 25% throttle
cansend vcan0 00000040#E803401F08003F00

# EngineHealth — 85°C coolant, 3.5 bar oil, 12.5 V battery, 60% load
cansend vcan0 00000041#7A230A96
```

> Extended CAN IDs require 8 hex digits in `cansend` format.

### Using the AutoNET simulator

The sibling `AutoNET` repo ships a CAN simulator that sends all four messages
with realistic varying values:

```bash
python3 ../AutoNET/simulator/can-sim.py \
    --dbcfile ../AutoNET/networks/CAN/AutoNET.dbc \
    --usecase ../AutoNET/simulator/usecases/basic_cluster_ui.json
```

---

## Subscribing via gRPC

Any gRPC client can subscribe to the `ClusterUiBasicService/Subscribe` RPC.
The server streams a `ClusterUiBasic` message on every CAN event (or every
second from the watchdog).

**Quick test with grpcurl:**

```bash
# Install: https://github.com/fullstorydev/grpcurl
grpcurl -plaintext \
    -proto proto/ClusterUiBasic.proto \
    localhost:50051 \
    autonet.cluster.ClusterUiBasicService/Subscribe
```

---

## Monitoring Raw CAN Traffic

```bash
candump vcan0            # dump all frames
candump -d vcan0         # with timestamps
```

---

## Project Structure

```
SocketCanGW/
├── CMakeLists.txt              # CMake build definition
├── conanfile.py                # Conan 2 dependency manifest
├── proto/
│   └── ClusterUiBasic.proto    # gRPC service + four CAN message types
└── src/
    ├── can_defs.h              # CAN IDs and signal descriptors
    ├── can_decoder.h/.cc       # Intel-byte-order bit extraction
    ├── socket_can_iface.h/.cc  # Per-interface SocketCAN socket + reader thread
    ├── can_gateway.h/.cc       # Decoder orchestration, watchdog, subscriber list
    ├── grpc_service.h/.cc      # gRPC server-streaming RPC handler
    └── main.cc                 # Entry point
```

See `CLAUDE.md` for full architecture details, signal tables, and extension guides.

---

## Tear Down

```bash
sudo ip link set down vcan0 && sudo ip link delete vcan0
```
