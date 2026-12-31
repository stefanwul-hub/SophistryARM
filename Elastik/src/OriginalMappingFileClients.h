#pragma once
#include <cstdint>

namespace elastik_state {
using FileIdentity=std::uintptr_t;
using ClientIdentity=std::uintptr_t;
struct MappingFileClientServices {
    void* context;
    bool (*cache_available)(void*);
    FileIdentity (*client_file)(void*,ClientIdentity);
    bool (*is_cached)(void*,FileIdentity);
    void (*usage)(void*,int operation,FileIdentity); // 1 retain, 2 release
    void (*close)(void*,FileIdentity);
    ClientIdentity (*acquire)(void*,FileIdentity);
    void (*release)(void*,FileIdentity,ClientIdentity);
    void (*reference)(void*,int operation,int kind,std::uintptr_t); // kind1 file, kind2 client
    int (*frames)(void*,FileIdentity);
    double (*rate)(void*,FileIdentity);
    void (*prepare)(void*,ClientIdentity,int first,int count,double before,double after);
    void (*range)(void*,ClientIdentity,int first,int count,double before,double after);
    void (*diagnostic)(void*,int first,int last);
};

// Client ownership part of 0x14b252, and full range preparation 0x14ad4e.
// Serialized, nonthrowing callbacks; original GN reference/list semantics and
// file close are explicit services. Live client identities remain valid until
// the reference service releases them. Usable acquisitions must succeed.
class MappingFileClients {
public:
    explicit MappingFileClients(MappingFileClientServices services):s_(services){}
    bool replace(FileIdentity);
    bool adjust(int first,int last);
    ClientIdentity primary()const noexcept{return clients_[0];}
    ClientIdentity secondary()const noexcept{return clients_[1];}
private:
    bool valid()const noexcept;
    void assign(int,ClientIdentity);
    MappingFileClientServices s_;
    ClientIdentity clients_[2]{};
};
} // namespace elastik_state
