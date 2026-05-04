# SocketCanGW — CLAUDE.md

## Project Overview

**SocketCanGW** is a CAN-to-VHAL bridge written in C++. It reads raw CAN frames from
SocketCAN interfaces (physical `canX` or virtual `vcanX`), decodes them into vehicle
property values, and pushes those values into **vhal-core** via gRPC `SetValues`.

It is a **gRPC client** of vhal-core — not a server. The data flow is:

```
CAN bus  →  socket-can-gw (gRPC client)  →  vhal-core (gRPC server)  →  cluster-ui
```

A watchdog thread re-pushes the last-known snapshot to vhal-core once per second when
no new CAN frames arrive, keeping the property store live even when the bus is quiet.

---

## Repository Layout

```
SocketCanGW/
├── CLAUDE.md                        # This file
├── REQUIREMENTS.md                  # Original requirements
├── README.md                        # Getting-started guide
├── CMakeLists.txt                   # Top-level CMake build definition
├── conanfile.py                     # Conan 2 dependency manifest
└── src/
    ├── main.cc                      # Entry point — VhalPusher + CanGateway startup
    ├── can_defs.h                   # CAN IDs and SignalDesc constants
    ├── can_decoder.h / .cc          # extract_bits, decode_signal, decode_bit
    ├── socket_can_iface.h / .cc     # One SocketCAN socket + reader thread per interface
    ├── can_gateway.h / .cc          # Aggregates CAN frames → CanSnapshot; watchdog
    ├── vhal_pusher.h / .cc          # gRPC client — calls vhal-core SetValues
```

---

## Build System

**CMake 3.22+** with **Conan 2** for dependency management. Built via the `ic-rpi`
superbuild (`build.sh`); not intended to be built standalone because it requires the
vhal-ipc-grpc targets exported by `vhal-core`'s cmake install.

The superbuild declares `DEPENDS vhal-core` for this project so vhal-core's installed
VehicleServer proto stubs are available in the staging area before this configures.

---

## Architecture

### Startup Order and CAN-First Design

socket-can-gw is the **CAN master**: it owns the SocketCAN interfaces and must
be ready to receive frames as soon as the CAN bus is active, independent of the
rest of the software stack.

For this reason socket-can-gw **starts before vhal-core**:

```
can-setup.service  →  can0 / can1 up
car-ui-start.sh    →  socket-can-gw &   ← CAN master, starts immediately
                   →  (sleep 1)
                   →  vhal-core &        ← gRPC server, starts 1 s later
                   →  (sleep 1)
                   →  vhal-gateway &
                   →  exec cluster-ui
```

The gRPC connection is handled by `VhalPusher` independently of the CAN
reader threads:

- `VhalPusher::start()` creates the gRPC channel immediately.
- CAN frames decoded before vhal-core is ready queue up as a `CanSnapshot`
  in `VhalPusher`; RPC calls return `UNAVAILABLE` and are logged, but the
  channel stays alive.
- gRPC channels reconnect automatically. Once vhal-core binds on `:50051`,
  the next `SetValues` call succeeds without any manual retry in the
  application.
- The watchdog ensures vhal-core is fully populated within 1 s of it
  becoming available.

**No CAN frames are lost** because `CanGateway` maintains `last_known_` and
the watchdog re-pushes it. At worst, a property value is delayed by up to
one watchdog cycle (1 s) during startup.

### Threading Model

| Thread         | Owner          | Role                                              |
|---|---|---|
| CAN reader (×N)| `SocketCanIface` | Blocks on `read()`, calls `CanGateway::on_frame()` |
| Watchdog       | `CanGateway`   | Polls every 100 ms; re-pushes when CAN silent ≥1 s |
| Pusher worker  | `VhalPusher`   | Dequeues snapshots, calls `SetValues` on vhal-core |

The CAN reader and watchdog threads are completely independent of the gRPC
connection state. They produce snapshots regardless of whether vhal-core is
reachable; the pusher worker absorbs connection failures and retries via the
gRPC channel's built-in reconnection logic.

### Data Flow

```
vcan0/can0  ──► SocketCanIface::read_loop()
                     │ can_frame
                     ▼
             CanGateway::on_frame()
                     │ decode → update last_known_ (CanSnapshot)
                     ▼
             VhalPusher::push(snapshot)
                     │ enqueue (latest snapshot overwrites pending)
                     ▼
             VhalPusher::worker thread
                     │ SetValues RPC  [fails with UNAVAILABLE until vhal-core is up;
                     │                 gRPC channel reconnects automatically]
                     ▼
             vhal-core VehicleServer (gRPC server on localhost:50051)
```

### Watchdog Behavior

- `last_rx_time_` is updated on every successfully decoded frame.
- The watchdog thread polls every 100 ms. When `now − last_rx_time_ ≥ 1 s`, it
  calls `pusher_->push(last_known_)` at most once per second.
- When CAN data resumes, the watchdog becomes dormant again.
- During startup (vhal-core not yet up), the watchdog's periodic pushes serve
  as natural retries — once the channel reconnects, the next watchdog tick
  populates vhal-core with the latest known state.

---

## CAN → VHAL Property Mapping

| CAN message        | Signal         | VHAL Property      | Prop ID    | Unit / type          |
|---|---|---|---|---|
| DrivetrainStatus 0x100 | Speed_kmh  | PERF_VEHICLE_SPEED | 0x11600207 | float, m/s (÷3.6)   |
|                    | EngineRPM      | ENGINE_RPM         | 0x11600305 | float, rpm            |
|                    | Gear           | GEAR_SELECTION     | 0x11400400 | int32, VehicleGear    |
| EngineHealth 0x101 | CoolantTemp    | ENGINE_COOLANT_TEMP| 0x11600301 | float, °C             |
| FuelRange 0x102    | FuelPct        | FUEL_LEVEL         | 0x11600307 | float, ml (×500)      |
| VehicleStatus 0x103| HandBrake bit  | PARKING_BRAKE_ON   | 0x11200402 | int32 bool (0/1)      |

**Unit conversions:**
- `PERF_VEHICLE_SPEED`: VHAL unit is m/s → send `speed_kmh / 3.6`
- `FUEL_LEVEL`: VHAL unit is millilitres (50 L tank) → send `fuel_pct * 500.0`
- `GEAR_SELECTION`: DBC `VAL_` values match VehicleGear enum exactly — no conversion

---

## CAN Signal Decoding

All signals use **Intel (little-endian) byte order, unsigned** (`@1+` in DBC).
`extract_bits(data, start_bit, length)` reads bits LSB-first across bytes.
Physical value = `raw × factor + offset`.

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

### Adding a new CAN signal → VHAL property

1. Add the CAN ID constant to `can_defs.h` if it is a new message.
2. Add `SignalDesc` constants for each signal.
3. Add a decode method in `CanGateway` and call it from `on_frame()`.
4. Add the new field to `CanSnapshot` (in `vhal_pusher.h`).
5. Map it to a VHAL property in `VhalPusher::do_set_values()`.

---

## Common Commands

```bash
# Bring up a virtual CAN interface for testing
sudo modprobe vcan
sudo ip link add dev vcan0 type vcan && sudo ip link set up vcan0

# Build (from ic-rpi root — superbuild handles dependencies)
./scripts/build.sh --target pc

# Deploy and run (socket-can-gw starts first — CAN master; vhal-core follows 1 s later)
./scripts/deploy.sh --target pc
./scripts/run.sh --target pc

# Inject a test frame (DrivetrainStatus: 100 km/h, 2000 rpm, DRIVE, 25%)
cansend vcan0 00000100#E803401F08003F00

# Monitor CAN traffic
candump vcan0

# Use the AutoNET simulator (from sibling repo)
python3 ../AutoNET/simulator/can-sim.py \
    --dbcfile ../AutoNET/networks/CAN/AutoNET.dbc \
    --usecase ../AutoNET/simulator/usecases/basic_cluster_ui.json
```
