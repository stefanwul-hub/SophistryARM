#include "../src/OriginalRenderCacheDirectory.h"
#include "../src/OriginalLegacyPath.h"
#include "RenderCacheIntegration.h"
#include <cstdio>
#include <cstring>

namespace {
using namespace elastik_state;
struct Event { int type; std::u16string text; int a=0,b=0; double value=0; };
struct Runtime : elastik_test::RenderCacheIntegration {
    std::vector<Event>& events;
    explicit Runtime(std::vector<Event>& trace) : events(trace) {}
    void clear() override { entries.clear(); events.push_back({22,{}}); }
    void sort_oldest_first(std::vector<RenderCacheFileInfo>& info) const override {
        events.push_back({11,{},int(info.size())}); RenderCacheIntegration::sort_oldest_first(info);
    }
};
struct Node { std::u16string path; int bytes=0,step=0,flags=0; double date=0; std::vector<int> children; };
struct Fixture {
    std::vector<Node> files;
    int fallback;
    double clock;
    std::vector<Event> events;
    Runtime runtime;
    RenderCache cache;
    RenderCacheDirectory index;
    Fixture(std::u16string root,int limit,double used,double now,int default_id,std::vector<Node> nodes)
      : files(std::move(nodes)),fallback(default_id),clock(now),runtime(events),cache(std::move(root),runtime,platform(),limit,used),index(cache,directories()) {}
    Node* file(std::u16string_view path) { for (auto& f:files) if(f.path==path)return &f;return nullptr; }
    static Fixture& self(void* p) { return *static_cast<Fixture*>(p); }
    static std::u16string append(void*,std::u16string_view root,std::u16string_view part) {
        std::u16string out(root);if((root.empty()||!original_path::is(root.back(),'/'))&&(part.empty()||!original_path::is(part.front(),'/')))out+=u'/';out+=part;return out;
    }
    static bool directory(void* p,std::u16string_view path) {
        auto& f=self(p);auto* item=f.file(path);bool value=item&&(item->flags&16);f.events.push_back({2,std::u16string(path),int(value)});return value;
    }
    static bool create(void* p,std::u16string_view path) {
        auto& f=self(p);auto* item=f.file(path);bool value=item&&(item->flags&32);f.events.push_back({3,std::u16string(path),int(value)});if(value)item->flags|=16|128;return value;
    }
    static bool is_file(void* p,std::u16string_view path) {
        auto& f=self(p);auto* item=f.file(path);bool value=item&&(item->flags&1);f.events.push_back({4,std::u16string(path),int(value)});return value;
    }
    static int32_t size(void* p,std::u16string_view path) {
        auto& f=self(p);auto* item=f.file(path);int value=item?item->bytes:0;f.events.push_back({5,std::u16string(path),value});
        if(item){uint32_t bits=uint32_t(value)+uint32_t(item->step);std::memcpy(&item->bytes,&bits,4);}return value;
    }
    static std::optional<double> date(void* p,std::u16string_view path) {
        auto& f=self(p);auto* item=f.file(path);bool present=item&&(item->flags&8);double value=present?item->date:0.0;
        f.events.push_back({6,std::u16string(path),int(present),0,value});return present?std::optional<double>(value):std::nullopt;
    }
    static bool remove(void* p,std::u16string_view path) {
        auto& f=self(p);auto* item=f.file(path);bool value=item&&(item->flags&2);if(value)item->flags&=~(1|128);
        f.events.push_back({7,std::u16string(path),int(value)});return value;
    }
    static OpenedSample open(void*,std::u16string_view) { return {}; }
    static double now(void* p) { auto& f=self(p);f.events.push_back({9,{},0,0,f.clock});return f.clock; }
    static void limit(void*,int32_t) {}
    RenderCachePlatform platform() { return {this,append,directory,create,is_file,size,date,remove,open,now,limit}; }
    static std::vector<std::u16string> children(void* p,std::u16string_view path) {
        auto& f=self(p);auto* item=f.file(path);std::vector<std::u16string> result;
        if(item)for(int id:item->children)if(f.files[id-1].flags&128)result.push_back(f.files[id-1].path);
        f.events.push_back({20,std::u16string(path),int(result.size())});return result;
    }
    static bool sound(void* p,std::u16string_view path) {
        auto& f=self(p);auto* item=f.file(path);bool value=item&&(item->flags&4);f.events.push_back({21,std::u16string(path),int(value)});return value;
    }
    static std::optional<std::u16string> default_directory(void* p) {
        auto& f=self(p);if(!f.fallback)return std::nullopt;
        auto name=f.files[f.fallback-1].path;f.events.push_back({25,name});return name;
    }
    static void store(void* p,std::u16string_view path) { self(p).events.push_back({23,std::u16string(path)}); }
    static bool remove_directory(void* p,std::u16string_view path) {
        auto& f=self(p);auto* item=f.file(path);bool value=item&&(item->flags&64);if(value)item->flags&=~(16|128);
        f.events.push_back({24,std::u16string(path),int(value)});return value;
    }
    static void failed(void* p,std::u16string_view path) { self(p).events.push_back({26,std::u16string(path)}); }
    RenderCacheDirectoryPlatform directories() { return {this,children,sound,default_directory,store,remove_directory,failed}; }
};
template<class T> bool write(T value) { return std::fwrite(&value,sizeof(value),1,stdout)==1; }
template<class T> bool read(T& value) { return std::fread(&value,sizeof(value),1,stdin)==1; }
bool text(std::u16string_view value) { return write(int(value.size()))&&(value.empty()||std::fwrite(value.data(),2,value.size(),stdout)==value.size()); }
bool read_text(std::u16string& value) { int n;if(!read(n)||n<0||n>65536)return false;value.resize(n);return !n||std::fread(value.data(),2,n,stdin)==std::size_t(n); }
bool snapshot(Fixture& f) {
    if(!text(f.index.path())||!write(f.cache.accounted_mebibytes())||!write(f.cache.metadata_mebibytes())||!write(f.cache.limit_mebibytes())||!write(f.clock)||!write(int(f.runtime.entries.size())))return false;
    for(const auto& item:f.runtime.entries){const auto& v=item.second;if(!text(item.first)||!text(v.path)||!write(v.bytes)||!write(int(bool(v.date)))||!write(v.date.value_or(0.0)))return false;}
    for(const auto& file:f.files){auto use=f.runtime.usage(file.path);if(!write(int(bool(use)))||!write(use.value_or(0)))return false;}
    for(const auto& file:f.files)if(!write(file.bytes)||!write(file.step)||!write(file.flags)||!write(file.date))return false;
    if(!write(int(f.events.size())))return false;
    for(const auto& e:f.events)if(!write(e.type)||!text(e.text)||!write(e.a)||!write(e.b)||!write(e.value))return false;
    return true;
}
bool validation() {
    Fixture f(u"/cache",100,99.0,1000,0,{});RenderCacheDirectory missing(f.cache,{});int passed=0;
    passed+=!missing.rebuild();passed+=!missing.set_directory(u"/other");passed+=!missing.clear_unused();
    passed+=!f.index.set_directory(std::u16string(u"a\0b",3));passed+=!f.index.set_directory(std::nullopt);
    RenderCache invalid(u"/cache",f.runtime,{},100);RenderCacheDirectory bad(invalid,f.directories());
    passed+=!bad.rebuild();passed+=!bad.set_directory(u"/other");passed+=!bad.clear_unused();
    return write(passed)&&write(int(f.index.path()==u"/cache"&&f.cache.accounted_mebibytes()==99.0&&f.runtime.entries.empty()));
}
bool run(int commands) {
    if(!commands)return validation();
    if(commands<0||commands>1024)return false;
    std::u16string root;int limit,default_id,n;double used,clock;
    if(!read_text(root)||!read(limit)||!read(used)||!read(clock)||!read(default_id)||!read(n)||n<1||n>255||default_id<0||default_id>n)return false;
    std::vector<Node> files(n);
    for(auto& f:files){int children;if(!read_text(f.path)||!read(f.bytes)||!read(f.step)||!read(f.flags)||!read(f.date)||!read(children)||children<0||children>256)return false;
        f.children.resize(children);for(auto& id:f.children)if(!read(id)||id<1||id>n)return false;}
    Fixture f(std::move(root),limit,used,clock,default_id,std::move(files));if(!write(0)||!snapshot(f))return false;
    for(int i=0;i<commands;++i){int op,a,b,c;double value;std::u16string name;
        if(!read(op)||!read(a)||!read(b)||!read(c)||!read(value)||!read_text(name))return false;
        if(op>=1&&op<=7&&op!=2&&(a<0||a>n||(op!=1&&a==0)))return false;
        bool ok=true;int type=1;std::optional<std::u16string> path;
        if(op==0)ok=f.index.rebuild();
        else if(op==1)ok=f.index.set_directory(a?std::optional<std::u16string>(f.files[a-1].path):std::nullopt);
        else if(op==2)ok=f.index.clear_unused();
        else if(op==3)ok=f.cache.publish(f.files[a-1].path);
        else if(op==4)ok=f.cache.retain_path(f.files[a-1].path);
        else if(op==5)ok=f.cache.release_path(f.files[a-1].path);
        else if(op==6){f.runtime.set_usage(f.files[a-1].path,b);type=0;}
        else if(op==7){auto& item=f.files[a-1];item.flags=b;item.bytes=c;item.date=value;type=0;}
        else if(op==8){f.clock=value;type=0;}
        else if(op==9){path=f.cache.lookup_path(name);type=2;}
        else return false;
        if(!write(type))return false;
        if(type==1&&!write(int(ok)))return false;
        if(type==2&&!(path?text(*path):write(-1)))return false;
        if(!snapshot(f))return false;
    }
    return true;
}
}
int main(){int count;if(!read(count))return 2;return run(count)&&std::fflush(stdout)==0?0:2;}
