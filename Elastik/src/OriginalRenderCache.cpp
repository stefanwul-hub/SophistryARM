#include "OriginalRenderCache.h"
#include "OriginalLegacyPath.h"

#include <cstring>

namespace elastik_state {
namespace {
constexpr double inverse_kibibyte = 0.0009765625;
double mebibytes(int32_t bytes) { return (inverse_kibibyte * static_cast<double>(bytes)) * inverse_kibibyte; }
int32_t add_i32(int32_t value, uint32_t step) {
    const uint32_t result = static_cast<uint32_t>(value) + step;
    int32_t signed_result;
    std::memcpy(&signed_result, &result, sizeof(result));
    return signed_result;
}
}

bool RenderCache::valid_text(std::u16string_view text) noexcept { return text.find(u'\0') == text.npos; }

bool RenderCache::valid() const noexcept {
    return valid_text(root_) && platform_.append_path && platform_.is_directory && platform_.create_directory &&
           platform_.is_file && platform_.file_size && platform_.file_date && platform_.remove_file &&
           platform_.open_file && platform_.now && platform_.store_limit_preference;
}

bool RenderCache::is_cached_path(std::u16string_view path) const noexcept {
    return path.size() >= root_.size() && path.substr(0, root_.size()) == root_;
}

std::u16string RenderCache::canonical_key(std::u16string_view path) const {
    return std::u16string(is_cached_path(path) ? path.substr(root_.size()) : path);
}

std::optional<std::u16string> RenderCache::prepare_path(std::u16string_view key) {
    if (!valid() || !valid_text(key)) return std::nullopt;
    if (!key.empty() && key.front() == u'/') key.remove_prefix(1);
    auto path = platform_.append_path(platform_.context, root_, key);
    const auto parent = original_path::parent(path);
    if (!platform_.is_directory(platform_.context, parent) &&
        !platform_.create_directory(platform_.context, parent)) return std::nullopt;
    return path;
}

std::optional<RenderCacheFileInfo> RenderCache::metadata(std::u16string_view key) const {
    if (!valid() || !valid_text(key)) return std::nullopt;
    return runtime_.get(key);
}

std::optional<std::u16string> RenderCache::lookup_path(std::u16string_view key) {
    if (!valid() || !valid_text(key)) return std::nullopt;
    const auto entry = runtime_.get(canonical_key(key));
    if (!entry || !platform_.is_file(platform_.context, entry->path)) return std::nullopt;
    return entry->path;
}

OpenedSample RenderCache::lookup(std::u16string_view key) {
    const auto path = lookup_path(key);
    return path ? platform_.open_file(platform_.context, *path) : OpenedSample{};
}

bool RenderCache::retain_path(std::u16string_view path) {
    if (!valid() || !valid_text(path)) return false;
    const auto count = runtime_.usage(path);
    runtime_.set_usage(path, count ? add_i32(*count, 1) : 1);
    return true;
}

bool RenderCache::release_path(std::u16string_view path) {
    if (!valid() || !valid_text(path)) return false;
    if (const auto count = runtime_.usage(path)) {
        const auto next = add_i32(*count, uint32_t(-1));
        if (next < 1) runtime_.erase_usage(path);
        else runtime_.set_usage(path, next);
    }
    return true;
}

double RenderCache::metadata_mebibytes() const {
    double bytes = 0.0;
    for (const auto& entry : runtime_.values()) bytes += static_cast<double>(entry.bytes);
    return (inverse_kibibyte * bytes) * inverse_kibibyte;
}

bool RenderCache::publish(std::u16string_view path) {
    if (!valid() || !valid_text(path)) return false;
    RenderCacheFileInfo info{std::u16string(path), platform_.file_size(platform_.context, path),
                            platform_.file_date(platform_.context, path)};
    runtime_.set(canonical_key(path), std::move(info));
    // The original observes file size again after replacing the metadata.
    used_ += mebibytes(platform_.file_size(platform_.context, path));
    // Publication skips pruning for an unordered size comparison. An explicit
    // prune has a separate NaN path that still obtains/sorts the snapshot.
    return used_ > static_cast<double>(limit_) ? prune() : true;
}

bool RenderCache::set_limit(int32_t mebibytes) {
    if (!valid()) return false;
    limit_ = mebibytes;
    platform_.store_limit_preference(platform_.context, limit_);
    return prune();
}

bool RenderCache::prune() {
    if (!valid()) return false;
    double excess = used_ - static_cast<double>(limit_);
    if (excess <= 0.0) return true;
    auto entries = runtime_.values();
    runtime_.sort_oldest_first(entries);
    for (const auto& entry : entries) {
        if (!(excess > 0.0)) break;
        if (runtime_.usage(entry.path) || !entry.date) continue;
        // The i386 JA test skips only a strictly newer date, including its
        // unordered comparison behavior when the bound clock/date is NaN.
        if (*entry.date - platform_.now(platform_.context) > -120.0) continue;
        double removed;
        if (!platform_.is_file(platform_.context, entry.path)) {
            // Legacy accounting quirk: this branch subtracts raw stored bytes.
            removed = static_cast<double>(entry.bytes);
        } else {
            removed = mebibytes(platform_.file_size(platform_.context, entry.path));
            if (!platform_.remove_file(platform_.context, entry.path)) continue;
        }
        runtime_.erase(canonical_key(entry.path));
        excess -= removed;
        used_ -= removed;
    }
    return true;
}

} // namespace elastik_state
