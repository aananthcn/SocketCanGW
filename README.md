# SocketCanGW

A CAN-to-VHAL bridge written in C++. It reads raw CAN frames from SocketCAN
interfaces (`canX` / `vcanX`), decodes them against the AutoNET DBC signal
layout, and pushes the decoded vehicle properties into **vhal-core** via gRPC
`SetValues`. It is a **gRPC client** of vhal-core — not a server.

When no CAN data arrives for more than 1 second, the last known snapshot is
re-pushed every second (safety watchdog), keeping the vhal-core property store
live even when the CAN bus is quiet.

---

## Prerequisites

### System packages

```bash
sudo apt update
sudo apt install -y \
    can-utils \
    cmake \
    build-essential \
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

SocketCanGW is built via the **ic-rpi superbuild** — it cannot be built
standalone because it requires the VehicleServer gRPC proto stubs installed by
vhal-core's cmake install step.

```bash
# From the ic-rpi root:
./scripts/build.sh --target pc    # or --target rpi
```

The binary lands in the staging area at:

```
./build/install/bin/socket-can-gw
```

---

## Running

socket-can-gw is the **CAN master** and starts before vhal-core in the process
chain. Its VhalPusher gRPC thread connects to vhal-core automatically once
vhal-core is up — no explicit wait is needed.

```bash
# Typical startup order (handled by car-ui-start.sh):
socket-can-gw &          # starts first — CAN frames decoded immediately
sleep 1
vhal-core &              # gRPC server; socket-can-gw connects once it binds
sleep 1
vhal-gateway &
exec cluster-ui
```

To run socket-can-gw manually after deploying:

```bash
/opt/car-ui/bin/socket-can-gw
```

Example startup output:

```
[VhalPusher] connecting to vhal-core at localhost:50051
[SocketCanGW] opened interface: vcan0
[VhalPusher] SetValues ok
```

If vhal-core is not yet up, `SetValues failed: failed to connect to all addresses`
is logged but the gateway continues running and retries automatically.

---

## Injecting Test CAN Frames

Use `cansend` (from `can-utils`) to inject frames manually:

```bash
# DrivetrainStatus (0x100) — 100 km/h, 2000 rpm, DRIVE gear, 25% throttle
cansend vcan0 100#E803401F08003F00

# EngineHealth (0x101) — 85°C coolant (raw 125 = 85+40), 35 oil, 125 bat, 60% load
cansend vcan0 101#7D230A7D

# FuelRange (0x102) — 62.5% fuel (raw 156), 300 km range
cansend vcan0 102#9C2C01

# VehicleStatus (0x103) — hand brake ON (bit 0 set)
cansend vcan0 103#01
```

### Using the AutoNET simulator

The sibling `AutoNET` repo ships a CAN simulator that sends all four messages
with realistic varying values:

```bash
python3 ../AutoNET/simulator/can-sim.py \
    --dbcfile ../AutoNET/networks/CAN/AutoNET.dbc \
    --usecase ../AutoNET/simulator/usecases/basic_cluster_ui.json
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
├── CMakeLists.txt              # CMake build definition (requires vhal-core targets)
├── conanfile.py                # Conan 2 dependency manifest
└── src/
    ├── main.cc                 # Entry point — VhalPusher + CanGateway startup
    ├── can_defs.h              # CAN IDs and signal descriptors
    ├── can_decoder.h/.cc       # Intel-byte-order bit extraction
    ├── socket_can_iface.h/.cc  # Per-interface SocketCAN socket + reader thread
    ├── can_gateway.h/.cc       # Decoder orchestration, watchdog
    └── vhal_pusher.h/.cc       # gRPC client — calls vhal-core SetValues
```

See `CLAUDE.md` for full architecture details, signal tables, startup model,
and extension guides.

---

## Tear Down

```bash
sudo ip link set down vcan0 && sudo ip link delete vcan0
```
