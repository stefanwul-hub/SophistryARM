#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace elastik_state {

struct RenderCacheKeyInput {
    std::u16string_view bank_identifier;
    std::u16string_view sample_path;
    float target_tempo;
    double file_tempo;
    int32_t algorithm;
    int32_t shifter_mode;
    int32_t semitones;
    int32_t cents;
    bool program_attached = true;
};

// Text produced by 0x14b680 for an uncached mapping. The formatter uses two
// decimal places, a 0..1000 tempo clamp and the host's decimal separator.
// A direct-read mapping, missing program or non-finite tempo has no key.
std::optional<std::u16string> original_render_cache_key(const RenderCacheKeyInput&,
                                                       std::u16string_view decimal_separator = u".");

// The original getter keeps a non-null key until the mapping invalidates it.
// A null result is recomputed on the next call.
class RenderCacheKey {
public:
    const std::optional<std::u16string>& get(const RenderCacheKeyInput& input,
                                            std::u16string_view separator = u".") {
        if (!key_) key_ = original_render_cache_key(input, separator);
        return key_;
    }
    void clear() noexcept { key_.reset(); }
    bool cached() const noexcept { return key_.has_value(); }
private:
    std::optional<std::u16string> key_;
};

} // namespace elastik_state
