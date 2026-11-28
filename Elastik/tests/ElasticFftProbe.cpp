#include "../src/OriginalElasticFft.h"

#include <array>
#include <cstdio>
#include <limits>

namespace {
using namespace elastik_state;

template <class T>
bool read(T& value) { return std::fread(&value, sizeof(value), 1, stdin) == 1; }
template <class T>
bool write(T value) { return std::fwrite(&value, sizeof(value), 1, stdout) == 1; }

bool validation() {
    ElasticRealFft plan;
    std::array<float, 16> samples{};
    samples[0] = 0.375f;
    if (!write(static_cast<int>(plan.forward(samples.data(), samples.size()))) ||
        !write(static_cast<int>(plan.inverse(samples.data(), samples.size()))) ||
        !plan.initialize(16)) return false;
    for (int frames : {-1, 0, 1, 3, 65537, std::numeric_limits<int>::max()}) {
        if (!write(static_cast<int>(plan.initialize(frames)))) return false;
    }
    if (!write(plan.frames()) || !write(static_cast<int>(plan.forward(nullptr, 16))) ||
        !write(static_cast<int>(plan.inverse(nullptr, 16))) ||
        !write(static_cast<int>(plan.forward(samples.data(), 15))) ||
        !write(static_cast<int>(plan.inverse(samples.data(), 17)))) return false;
    if (std::fwrite(samples.data(), sizeof(float), samples.size(), stdout) != samples.size()) return false;
    if (!plan.forward(samples.data(), samples.size()) || !plan.inverse(samples.data(), samples.size())) return false;
    return std::fwrite(samples.data(), sizeof(float), samples.size(), stdout) == samples.size();
}

bool run(int frames, int commands) {
    if (!frames) return validation();
    if (commands < 0 || commands > 32) return false;
    ElasticRealFft plan;
    if (!plan.initialize(frames) || !write(static_cast<int>(plan.sine_table().size()))) return false;
    for (const auto* table : {&plan.sine_table(), &plan.cosine_table()}) {
        if (!table->empty() && std::fwrite(table->data(), sizeof(float), table->size(), stdout) != table->size()) return false;
    }
    for (int command = 0; command < commands; ++command) {
        int mode;
        if (!read(mode) || mode < 0 || mode > 2) return false;
        std::vector<float> storage(static_cast<std::size_t>(frames) + 2, 0.125f);
        float* samples = storage.data() + 1;
        if (std::fread(samples, sizeof(float), frames, stdin) != static_cast<std::size_t>(frames)) return false;
        if (mode != 1 && !plan.forward(samples, frames)) return false;
        if (mode != 0 && !plan.inverse(samples, frames)) return false;
        if (std::fwrite(storage.data(), sizeof(float), storage.size(), stdout) != storage.size()) return false;
    }
    return true;
}
} // namespace

int main() {
    for (;;) {
        int frames, commands;
        if (!read(frames)) return std::feof(stdin) ? 0 : 2;
        if (!read(commands) || !run(frames, commands) || std::fflush(stdout)) return 2;
    }
}
