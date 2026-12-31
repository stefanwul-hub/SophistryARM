#pragma once
#include "OriginalCacheLifecycle.h"
#include <vector>

namespace elastik_state {
struct FileClient {
    ElastikOriginalSampleFile* file = nullptr;
    ElastikOriginalCacheClient* read_window = nullptr;
    ElastikOriginalCacheClient* ahead_window = nullptr;
    int first = 0, count = 0;
};
struct FileClientServices {
    void* context;
    void (*ensure_cache)(void*);
    void (*drop_cache)(void*);
    void (*refill)(void*);
    void (*file_reference)(void*, int operation, ElastikOriginalSampleFile*); // 1 retain, 2 release
};

// Original 0x1f0a04 initializes only file/read-window/range fields. The ahead
// pointer is assigned by the file factory before the client becomes usable.
void initialize_file_client(FileClient&) noexcept;
// Original 0x1aee34 and 0x1aef64. Valid attached records/cache are required.
// before is deliberately unused by the original ahead-window helper.
void request_client_ahead(FileClient&, double before, double after) noexcept;
void request_client_range(FileClient&, int first, int count) noexcept;

// Serialized GNSoundFile getClient/releaseClient and client request policy.
// Client objects have stable addresses and are removed before destruction.
// Cache creation, ownership, scheduling and reference callbacks are services.
class FileClients {
public:
    FileClients(ElastikOriginalSampleFile& file, ElastikOriginalCacheLifecycle*& owner, FileClientServices services)
        : file_(file), owner_(owner), services_(services) {}
    bool acquire(FileClient&);
    bool release(FileClient&);
    bool set_range(FileClient&, int first, int count, double before, double after);
    bool prepare(FileClient&, int first, int count, double before=0, double after=0);
    bool refresh_ahead(FileClient&, double before, double after);
    bool invalidate(FileClient&);
    const std::vector<FileClient*>& clients() const noexcept { return clients_; }
private:
    bool valid() const noexcept;
    bool attached(const FileClient&) const noexcept;
    void set_file(FileClient&, ElastikOriginalSampleFile*);
    ElastikOriginalSampleFile& file_;
    ElastikOriginalCacheLifecycle*& owner_;
    FileClientServices services_;
    std::vector<FileClient*> clients_;
};
} // namespace elastik_state
