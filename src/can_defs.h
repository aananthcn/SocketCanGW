#pragma once
#include <cstdint>

namespace autonet {

// On-wire CAN IDs (29-bit, EFF flag stripped). DBC stores these with bit 31 set.
// Source: AutoNET/networks/CAN/AutoNET.dbc (BO_ values minus 0x80000000).
inline constexpr uint32_t kCanIdDrivetrainStatus = 0x100u;
inline constexpr uint32_t kCanIdEngineHealth     = 0x101u;
inline constexpr uint32_t kCanIdFuelRange        = 0x102u;
inline constexpr uint32_t kCanIdVehicleStatus    = 0x103u;

// Signal descriptor for Intel (little-endian) byte order, unsigned encoding.
struct SignalDesc {
    int    start_bit;   // LSB position in the 8-byte CAN frame
    int    bit_length;
    double factor;
    double offset;
};

// DrivetrainStatus (CAN 0x100) signals
inline constexpr SignalDesc kSigSpeed    = { 0, 16, 0.10, 0.0};
inline constexpr SignalDesc kSigRpm      = {16, 16, 0.25, 0.0};
inline constexpr SignalDesc kSigGear     = {32, 16, 1.00, 0.0};
inline constexpr SignalDesc kSigThrottle = {48,  8, 0.40, 0.0};

// EngineHealth (CAN 0x101) signals
inline constexpr SignalDesc kSigCoolant  = { 0,  8, 1.0, -40.0};
inline constexpr SignalDesc kSigOilPres  = { 8,  8, 0.1,   0.0};
inline constexpr SignalDesc kSigBattery  = {16,  8, 0.1,   0.0};
inline constexpr SignalDesc kSigEngLoad  = {24,  8, 0.4,   0.0};

// FuelRange (CAN 0x102) signals
inline constexpr SignalDesc kSigFuelPct  = { 0,  8, 0.4, 0.0};
inline constexpr SignalDesc kSigRangeKm  = { 8, 16, 1.0, 0.0};

// VehicleStatus (CAN 0x103) — bit positions of single-bit flags
inline constexpr int kBitTurnLeft    = 0;
inline constexpr int kBitTurnRight   = 1;
inline constexpr int kBitHandBrake   = 2;
inline constexpr int kBitDoorRF      = 3;
inline constexpr int kBitDoorLF      = 4;
inline constexpr int kBitDoorRR      = 5;
inline constexpr int kBitDoorLR      = 6;
inline constexpr int kBitDoorBonnet  = 7;
inline constexpr int kBitDoorBoot    = 8;
inline constexpr int kBitDoorTop     = 9;
inline constexpr int kBitCheckEngine = 10;
inline constexpr int kBitLowFuel     = 11;
inline constexpr int kBitSeatBelt    = 12;
inline constexpr int kBitHighBeam    = 13;

} // namespace autonet
