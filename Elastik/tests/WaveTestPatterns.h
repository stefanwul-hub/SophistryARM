#pragma once
#include <cstdint>
#include <cstring>
#include <iterator>

namespace elastik_test {
inline uint32_t pattern(int profile, unsigned channel, int frame, int block) {
    constexpr uint32_t values[]{0,0x80000000,0x3f800000,0xbf800000,0x40000000,0xc0000000,0x3f7ffdf7,0x3f7ffdf8,0x3f7ffdf9,
        0x3f7fffee,0x3f7fffef,0x3f7ffff0,0x3f7dfff8,0x3f7dfff9,0x7f7fffff,0xff7fffff,0x7f800000,0xff800000,
        0x7fc12345,0x7fa12345,0xffc54321,1,0x80000001,0x00800000,0x3eaaaaab};
    if (profile == 1) return values[(unsigned(frame) + channel * 7 + unsigned(block) * 3) % std::size(values)];
    if (profile == 2) {
        uint32_t value = uint32_t(frame) * 1664525u + channel * 1013904223u + uint32_t(block) * 69069u;
        value ^= value >> 13; value *= 2246822519u; return value;
    }
    const float value = float((frame * 73 + int(channel) * 1009 + block * 137) % 32768 - 16384) / 32768.0f;
    uint32_t bits; std::memcpy(&bits, &value, 4); return bits;
}
} // namespace elastik_test
