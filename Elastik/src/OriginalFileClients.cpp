#include "OriginalFileClients.h"
#include <algorithm>

namespace elastik_state {
namespace {
int bits(unsigned value) noexcept { int out; __builtin_memcpy(&out,&value,4); return out; }
int add(int a,int b) noexcept { return bits(unsigned(a)+unsigned(b)); }
int sub(int a,int b) noexcept { return bits(unsigned(a)-unsigned(b)); }
int cvtt(double value) noexcept {
    return value>=-2147483648.0 && value<2147483648.0 ? int(value) : bits(0x80000000u);
}
}
void initialize_file_client(FileClient& client) noexcept {
    client.file=nullptr; client.read_window=nullptr; client.first=client.count=0;
}
void request_client_ahead(FileClient& client,double before,double after) noexcept {
    (void)before;
    if (!client.count) { elastik_original_cache_invalidate(client.ahead_window); return; }
    auto& file=*client.file;
    int first=client.first, last=first;
    if (after>0.0) last=add(first,cvtt(after*file.sample_rate));
    if (first<0) first=0;
    if (elastik_original_file_frame_count(&file)<=last) {
        if (file.known_frames) last=sub(file.known_frames,1);
        else last=file.reader ? sub(file.reader->frame_count(file.reader->context),1) : -1;
    }
    if (first<last) (void)elastik_original_cache_request(file.cache,client.ahead_window,first,sub(last,first));
    else elastik_original_cache_invalidate(client.ahead_window);
}
void request_client_range(FileClient& client,int first,int count) noexcept {
    auto& file=*client.file;
    if (!file.cache) return;
    const int frames=elastik_original_file_frame_count(&file);
    if (first<0) {
        count=add(count,first);
        if (count<1) return;
        first=0;
        if (count>frames) {
            if (frames<=first) return;
            count=frames;
        }
    } else if (add(first,count)>frames) {
        if (frames<=first) return;
        count=sub(frames,first);
    }
    (void)elastik_original_cache_request(file.cache,client.read_window,first,count);
}
bool FileClients::valid() const noexcept {
    return services_.ensure_cache && services_.drop_cache && services_.refill && services_.file_reference;
}
bool FileClients::attached(const FileClient& client) const noexcept {
    return valid() && owner_ && file_.cache && client.file==&file_ && client.read_window && client.ahead_window &&
        std::find(clients_.begin(),clients_.end(),&client)!=clients_.end();
}
void FileClients::set_file(FileClient& client,ElastikOriginalSampleFile* file) {
    if (client.file==file) return;
    if (client.file) services_.file_reference(services_.context,2,client.file);
    client.file=file;
    if (file) services_.file_reference(services_.context,1,file);
}
bool FileClients::acquire(FileClient& client) {
    if (!valid() || client.file || std::find(clients_.begin(),clients_.end(),&client)!=clients_.end()) return false;
    if (!file_.cache) services_.ensure_cache(services_.context);
    if (!owner_ || !file_.cache) return false;
    int free=owner_->maximum_clients-file_.cache->client_count;
    for (int i=0;i<file_.cache->client_count;++i) free+=!file_.cache->clients[i].active;
    if (free<2) return false; // Native guard before the original over-capacity write.
    initialize_file_client(client);
    set_file(client,&file_);
    client.read_window=elastik_original_cache_acquire_client(owner_);
    client.ahead_window=elastik_original_cache_acquire_client(owner_);
    clients_.push_back(&client);
    return true;
}
bool FileClients::release(FileClient& client) {
    if (!attached(client)) return false;
    // The original frees only the read record here. The ahead record stays
    // active until the cache is dropped, even while other clients remain.
    elastik_original_cache_release_client(client.read_window);
    client.read_window=client.ahead_window=nullptr;
    set_file(client,nullptr);
    clients_.erase(std::find(clients_.begin(),clients_.end(),&client));
    if (clients_.empty() && owner_) {
        services_.drop_cache(services_.context); file_.cache=nullptr; owner_=nullptr;
    }
    return true;
}
bool FileClients::set_range(FileClient& client,int first,int count,double before,double after) {
    if (!attached(client)) return false;
    client.first=first; client.count=count<0 ? 0 : count;
    if (!client.count) return true; // Does not invalidate the old ahead window.
    request_client_ahead(client,before,after);
    if (file_.cache) services_.refill(services_.context);
    return true;
}
bool FileClients::prepare(FileClient& client,int first,int count,double before,double after) {
    if (!attached(client)) return false;
    request_client_range(client,first,count);
    if (file_.cache) services_.refill(services_.context);
    // The full 0x1f0c06 body resumes after 0x1acb1a, despite Ghidra's
    // initial nonreturning-call inference. It expands the read window and
    // invokes the refill a second time, even with zero before/after.
    elastik_original_prepare_file_range(&file_,client.read_window,first,count,before,after);
    if (file_.cache) services_.refill(services_.context);
    return true;
}
bool FileClients::refresh_ahead(FileClient& client,double before,double after) {
    if (!attached(client)) return false;
    request_client_ahead(client,before,after); return true;
}
bool FileClients::invalidate(FileClient& client) {
    if (!attached(client)) return false;
    elastik_original_cache_invalidate(client.read_window); elastik_original_cache_invalidate(client.ahead_window); return true;
}
} // namespace elastik_state
