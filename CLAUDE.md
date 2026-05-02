# SocketCanGW — CLAUDE.md

## Project Overview

**SocketCanGW** is a CAN-to-Ethernet gateway written in C++. It bridges SocketCAN
interfaces (physical `canX` or virtual `vcanX`) to Ethernet protocols, starting
with **gRPC** (server-streaming). The gateway is event-driven: each received CAN
frame is immediately decoded, packed into a protobuf message, and pushed to all
connected gRPC subscribers.

A watchdog ensures that when no CAN frames arrive for more than 1 second the last
known protobuf snapshot is re-broadcast every second to keep subscribers alive.

---

## Repository Layout

```
SocketCanGW/
├── CLAUDE.md                        # This file
├── REQUIREMENTS.md                  # Original requirements
├── README.md                        # Getting-started guide
├── CMakeLists.txt                   # Top-level CMake build definition
├── conanfile.py                     # Conan 2 dependency manifest
├── proto/
│   └── ClusterUiBasic.proto         # ClusterUiBasicService + all four message types
└── src/
    ├── main.cc                      # Entry point — device discovery, gRPC server startup
    ├── can_defs.h                   # CAN IDs, SignalDesc constants (all four messages)
    ├── can_decoder.h / .cc          # extract_bits, decode_signal, decode_bit
    ├── socket_can_iface.h / .cc     # One SocketCAN socket + reader thread per interface
    ├── can_gateway.h / .cc          # Aggregates frames → protobuf; watchdog; subscriber list
    ├── grpc_service.h / .cc         # ClusterUiBasicService::Subscribe RPC implementation
```

---

## Build System

**CMake 3.22+** with **Conan 2** for dependency management (same as the sibling
`cluster-ui` project). gRPC and protobuf are fetched by Conan; the `protoc` and
`grpc_cpp_plugin` executables are used in a `add_custom_command` to generate C++
from `ClusterUiBasic.proto` at build time into `build/generated/`.

Build steps:
```bash
conan install . --output-folder=build --build=missing
cmake -B build -DCMAKE_TOOLCHAIN_FILE=build/conan_toolchain.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Binary lands at `build/socket_can_gw`.

---

## Architecture

### Threading Model

| Thread | Owner | Role |
|---|---|---|
| CAN reader (×N) | `SocketCanIface` | Blocks on `read()`, calls `CanGateway::on_frame()` |
| Watchdog | `CanGateway` | Wakes every 100 ms; re-broadcasts when CAN silent ≥1 s |
| gRPC handler (×M) | gRPC thread pool | Runs `Subscribe()` RPC per client, blocks on session queue |

### Data Flow

```
vcan0/can0  ──► SocketCanIface::read_loop()
                     │ can_frame
                     ▼
             CanGateway::on_frame()
                     │ decode → update last_known_
                     ▼
             CanGateway::broadcast()
                     │ push ClusterUiBasic
                     ▼
         SubscriberSession queues (one per gRPC client)
                     │ pop
                     ▼
         ServerWriter<ClusterUiBasic>::Write() → gRPC client
```

### Watchdog Behavior

- `last_rx_time_` is updated on every successfully decoded frame.
- The watchdog thread polls every 100 ms. When `now − last_rx_time_ ≥ 1 s`,
  it calls `broadcast(last_known_)` at most once per second.
- When CAN data resumes, `last_wd_send` is reset and the watchdog becomes dormant.

---

## Proto File: ClusterUiBasic.proto

Packs the four AutoNET CAN messages into one proto type:

| Proto field | CAN ID | Bytes |
|---|---|---|
| `DrivetrainStatus` | 0x40 | 8 |
| `EngineHealth`     | 0x41 | 8 |
| `FuelRange`        | 0x42 | 8 |
| `VehicleStatus`    | 0x43 | 8 |

The `Gear` enum values match the DBC `VAL_` table exactly
(0=UNKNOWN, 1=NEUTRAL, 2=REVERSE, 4=PARK, 8=DRIVE, 16–4096=GEAR_1…GEAR_9).

---

## CAN Signal Decoding

All signals use **Intel (little-endian) byte order, unsigned** (`@1+` in DBC).
`extract_bits(data, start_bit, length)` in `can_decoder.cc` reads bits LSB-first
across bytes. Physical value = `raw * factor + offset`.

| Message | Signal | start_bit | len | factor | offset |
|---|---|---|---|---|---|
| DrivetrainStatus | Speed_kmh   | 0  | 16 | 0.10 | 0   |
|                  | EngineRPM   | 16 | 16 | 0.25 | 0   |
|                  | Gear        | 32 | 16 | 1.0  | 0   |
|                  | ThrottlePos | 48 | 8  | 0.40 | 0   |
| EngineHealth     | CoolantTemp | 0  | 8  | 1.0  | -40 |
|                  | OilPressure | 8  | 8  | 0.10 | 0   |
|                  | BattVoltage | 16 | 8  | 0.10 | 0   |
|                  | EngineLoad  | 24 | 8  | 0.40 | 0   |
| FuelRange        | FuelPct     | 0  | 8  | 0.40 | 0   |
|                  | Range_km    | 8  | 16 | 1.0  | 0   |
| VehicleStatus    | bits 0–13   | —  | 1  | —    | —   |

---

## Extending the Gateway

### Adding a new CAN message

1. Add the CAN ID constant to `can_defs.h`.
2. Add `SignalDesc` constants for each signal.
3. Add the signal fields to `ClusterUiBasic.proto` (or a new proto message).
4. Add a `decode_*()` method to `CanGateway` and call it from `on_frame()`.

### Adding a new Ethernet protocol (e.g., MQTT, DDS)

1. Add a new bridge class (analogous to `grpc_service.h/.cc`).
2. Have it call `gateway_.subscribe()` / `gateway_.unsubscribe()` to tap the data stream.
3. Register it alongside the gRPC server in `main.cc`.

---

## Common Commands

```bash
# Bring up a virtual CAN interface for testing
sudo modprobe vcan
sudo ip link add dev vcan0 type vcan && sudo ip link set up vcan0

# Install dependencies and configure
conan install . --output-folder=build --build=missing
cmake -B build -DCMAKE_TOOLCHAIN_FILE=build/conan_toolchain.cmake -DCMAKE_BUILD_TYPE=Release

# Build
cmake --build build

# Run
./build/socket_can_gw

# Inject a test frame (DrivetrainStatus: 100 km/h, 2000 rpm, DRIVE, 25%)
cansend vcan0 00000040#E803401F08003F00

# Monitor CAN traffic
candump vcan0

# Use the AutoNET simulator (from sibling repo)
python3 ../AutoNET/simulator/can-sim.py \
    --dbcfile ../AutoNET/networks/CAN/AutoNET.dbc \
    --usecase ../AutoNET/simulator/usecases/basic_cluster_ui.json
```
