#include "can_decoder.h"

namespace autonet {

uint64_t extract_bits(const uint8_t* data, int start_bit, int bit_length) {
    uint64_t value = 0;
    for (int i = 0; i < bit_length; ++i) {
        int bit_pos  = start_bit + i;
        int byte_idx = bit_pos / 8;
        int bit_idx  = bit_pos % 8;
        if (data[byte_idx] & (1u << bit_idx))
            value |= (1ULL << i);
    }
    return value;
}

double decode_signal(const uint8_t* data, const SignalDesc& sig) {
    uint64_t raw = extract_bits(data, sig.start_bit, sig.bit_length);
    return static_cast<double>(raw) * sig.factor + sig.offset;
}

bool decode_bit(const uint8_t* data, int bit_pos) {
    return (data[bit_pos / 8] >> (bit_pos % 8)) & 1u;
}

} // namespace autonet
