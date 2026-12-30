#include "../src/OriginalRenderCacheKey.h"

#include <cstdio>
#include <limits>

namespace {
template<class T> bool read(T& value) { return std::fread(&value, sizeof(value), 1, stdin) == 1; }
bool text(std::u16string& value) {
    int length;
    if (!read(length) || length < 0 || length > 65536) return false;
    value.resize(length);
    return std::fread(value.data(), sizeof(char16_t), length, stdin) == std::size_t(length);
}
bool validation() {
    using namespace elastik_state;
    RenderCacheKeyInput input{u"bank",u"/a.wav",120.0f,120.0,0,1,7,0};
    int passed = 0;
    for (float value : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
        input.target_tempo = value;
        passed += !original_render_cache_key(input);
    }
    input.target_tempo = 120.0f;
    for (double value : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        input.file_tempo = value;
        passed += !original_render_cache_key(input);
    }
    const int okay = passed == 7;
    return std::fwrite(&passed,sizeof(passed),1,stdout) == 1 && std::fwrite(&okay,sizeof(okay),1,stdout) == 1;
}
bool run(elastik_state::RenderCacheKey& cache) {
    using namespace elastik_state;
    int fields[4], attached, clear;
    float target; double file;
    if (std::fread(fields, sizeof(int), 4, stdin) != 4 || !read(target) || !read(file) || !read(attached) || !read(clear)) return false;
    std::u16string path, bank, separator;
    if (!text(path) || !text(bank) || !text(separator)) return false;
    if (clear) cache.clear();
    const int hit = cache.cached();
    const auto& result = cache.get({bank, path, target, file, fields[0], fields[1], fields[2], fields[3], bool(attached)}, separator);
    const int stored = cache.cached();
    const int size = result ? static_cast<int>(result->size()) : -1;
    if (std::fwrite(&size, sizeof(size), 1, stdout) != 1 ||
        std::fwrite(&hit, sizeof(hit), 1, stdout) != 1 || std::fwrite(&stored, sizeof(stored), 1, stdout) != 1) return false;
    return !result || std::fwrite(result->data(), sizeof(char16_t), result->size(), stdout) == result->size();
}
}
int main() {
    int count;
    if (!read(count) || count < 0 || count > 32) return 2;
    if (!count) return validation() && std::fflush(stdout) == 0 ? 0 : 2;
    elastik_state::RenderCacheKey cache;
    for (int i = 0; i < count; ++i) if (!run(cache)) return 2;
    return std::fflush(stdout) == 0 ? 0 : 2;
}
