#include "OriginalRenderCacheDirectory.h"

namespace elastik_state {

bool RenderCacheDirectory::valid_scan() const noexcept {
    return cache_.valid() && platform_.children && platform_.is_sound_file;
}

void RenderCacheDirectory::scan(std::u16string_view directory) {
    const auto& file = cache_.platform_;
    for (const auto& path : platform_.children(platform_.context, directory)) {
        if (file.is_directory(file.context, path)) scan(path);
        else if (file.is_file(file.context, path) && platform_.is_sound_file(platform_.context, path)) {
            // A scan captures size once and sums the resulting metadata later.
            // It does not use publish(), whose accounting and pruning differ.
            const auto key = cache_.canonical_key(path);
            RenderCacheFileInfo info{path, file.file_size(file.context, path), file.file_date(file.context, path)};
            cache_.runtime_.set(key, std::move(info));
        }
    }
}

bool RenderCacheDirectory::rebuild() {
    if (!valid_scan()) return false;
    cache_.runtime_.clear();
    scan(cache_.root_);
    cache_.used_ = cache_.metadata_mebibytes();
    return true;
}

bool RenderCacheDirectory::set_directory(std::optional<std::u16string> path) {
    if (!valid_scan() || !platform_.store_directory_preference) return false;
    if (!path) {
        if (!platform_.default_directory) return false;
        path = platform_.default_directory(platform_.context);
    }
    if (!path || !cache_.valid_text(*path)) return false;
    cache_.root_ = std::move(*path);
    platform_.store_directory_preference(platform_.context, cache_.root_);
    const auto& file = cache_.platform_;
    if (!file.is_directory(file.context, cache_.root_))
        (void)file.create_directory(file.context, cache_.root_); // Original ignores this return.
    return rebuild();
}

void RenderCacheDirectory::erase_unused(std::u16string_view directory) {
    const auto& file = cache_.platform_;
    if (!file.is_directory(file.context, directory)) return;
    for (const auto& path : platform_.children(platform_.context, directory)) {
        if (file.is_directory(file.context, path)) {
            erase_unused(path);
            if (platform_.children(platform_.context, path).empty())
                (void)platform_.remove_directory(platform_.context, path);
        } else if (!cache_.runtime_.usage(path)) {
            // Manual clear visits every non-directory, even unindexed/non-audio
            // files. Any usage object, including zero, protects the path.
            if (file.remove_file(file.context, path)) cache_.runtime_.erase(cache_.canonical_key(path));
            else platform_.remove_file_failed(platform_.context, path);
        }
    }
}

bool RenderCacheDirectory::clear_unused() {
    if (!cache_.valid() || !platform_.children || !platform_.remove_directory || !platform_.remove_file_failed) return false;
    erase_unused(cache_.root_);
    cache_.used_ = cache_.metadata_mebibytes();
    return true;
}

} // namespace elastik_state
