#pragma once
#include "OriginalFileClients.h"
#include "OriginalProgramSamples.h"
#include <memory>
#include <mutex>

namespace elastik_state {
struct CachedFileState;
struct CachedFileStatistics {
    int cache_creations, cache_releases, timer_starts, timer_stops, refills, warnings;
    int clients, record_high_water, active_records;
};
class CachedFileClient {
public:
    // The caller serializes this client's methods against its own release /
    // destruction. Distinct attached clients and pump() share a state mutex.
    ~CachedFileClient();
    CachedFileClient(const CachedFileClient&) = delete;
    CachedFileClient& operator=(const CachedFileClient&) = delete;
    bool release();
    bool set_range(int first,int count,double before,double after);
    bool prepare(int first,int count,double before=0,double after=0);
    bool invalidate();
    bool read(float*,int channel,int first,int count,double before=0,double after=0,bool direct=false);
    // Low-level voice APIs can use this handle while holding lock(). The
    // client stays attached and outlives that lock/handle use.
    std::unique_lock<std::recursive_mutex> lock();
    ElastikOriginalSampleHandle handle(bool direct=false) const noexcept;
private:
    friend class CachedSampleFile;
    explicit CachedFileClient(std::shared_ptr<CachedFileState>);
    std::shared_ptr<CachedFileState> owner_;
    FileClient client_{};
    bool attached_=false;
};
class CachedSampleFile {
public:
    // Owns the opened source and a native metadata copy. Source reader/locks
    // remain valid through that opened owner. File is below signed-32-bit PCM
    // sizing, 1..8 channels, positive finite rate and supported sample width.
    // The host reuses one container for the clients of one opened file;
    // distinct create() calls intentionally own separate native cache states.
    static std::shared_ptr<CachedSampleFile> create(OpenedSample);
    std::unique_ptr<CachedFileClient> acquire();
    // Explicit invocation of the original periodic cache callback. The 0.2s
    // timer token is tracked; installing an OS timer remains a host task.
    bool pump();
    CachedFileStatistics statistics() const;
    const ElastikOriginalSampleFile& file() const noexcept;
private:
    explicit CachedSampleFile(std::shared_ptr<CachedFileState> state):state_(std::move(state)){}
    std::shared_ptr<CachedFileState> state_;
};
} // namespace elastik_state
