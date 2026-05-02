#pragma once
#include <cstdint>
#include "can_defs.h"

namespace autonet {

// Extracts an unsigned integer from a CAN data buffer using Intel byte order.
// start_bit is the LSB position; bits are counted across bytes LSB-first.
uint64_t extract_bits(const uint8_t* data, int start_bit, int bit_length);

// Returns physical value: raw * factor + offset.
double decode_signal(const uint8_t* data, const SignalDesc& sig);

// Returns the boolean value of a single-bit flag at the given bit position.
bool decode_bit(const uint8_t* data, int bit_pos);

} // namespace autonet
