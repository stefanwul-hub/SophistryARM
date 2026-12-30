#include "OriginalRenderCacheKey.h"
#include "OriginalLegacyPath.h"

#include <algorithm>
#include <cmath>

namespace elastik_state {
namespace {
std::u16string ascii(std::string_view value) { return {value.begin(), value.end()}; }
std::u16string integer(int32_t value) { return ascii(std::to_string(value)); }
std::u16string join(std::u16string_view base, std::u16string_view part) {
    std::u16string result(base);
    if ((base.empty() || !original_path::is(base.back(), '/')) && (part.empty() || !original_path::is(part.front(), '/'))) result += u'/';
    result += part;
    return result;
}
std::u16string tempo(float value, std::u16string_view separator) {
    value = std::clamp(value, 0.0f, 1000.0f);
    const double scaled = static_cast<double>(value) * 100.0;
    const double lower = std::floor(scaled);
    const double fraction = scaled - lower;
    int rounded = static_cast<int>(lower);
    if (fraction > 0.5 || (fraction == 0.5 && (rounded & 1))) ++rounded;
    std::u16string result = std::signbit(value) ? u"-" : u"";
    result += integer(rounded / 100);
    result += separator;
    result += static_cast<char16_t>(u'0' + (rounded / 10) % 10);
    result += static_cast<char16_t>(u'0' + rounded % 10);
    return result;
}
}

std::optional<std::u16string> original_render_cache_key(const RenderCacheKeyInput& in,
                                                       std::u16string_view separator) {
    if (!in.program_attached || !std::isfinite(in.target_tempo) || !std::isfinite(in.file_tempo) || in.file_tempo <= 0.0) return std::nullopt;
    const float ratio = static_cast<float>(in.target_tempo / in.file_tempo);
    if (ratio == 1.0f && !in.semitones && !in.cents) return std::nullopt;
    const auto name = original_path::basename(in.sample_path);
    const auto dot = original_path::extension_dot(name);
    std::u16string filename(name.substr(0, dot));
    filename += u'_'; filename += integer(in.algorithm);
    filename += u'_'; filename += integer(in.shifter_mode);
    filename += u'_'; filename += tempo(in.target_tempo, separator);
    filename += u'_'; filename += integer(in.semitones);
    filename += u'_'; filename += integer(in.cents);
    filename += u'.';
    const auto full_dot = original_path::extension_dot(in.sample_path);
    if (full_dot != in.sample_path.npos) filename += in.sample_path.substr(full_dot + 1);
    return join(join(join(u"/", in.bank_identifier), original_path::parent(in.sample_path)), filename);
}
} // namespace elastik_state
