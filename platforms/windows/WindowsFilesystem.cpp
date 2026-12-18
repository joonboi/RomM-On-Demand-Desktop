#include "../../src/platform/ContentPaths.hpp"
#include "../../src/engine/EngineApi.hpp"
#include "WindowsFilesystem.hpp"
#include <winfsp/winfsp.h>
#include <sddl.h>
#include <QString>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <map>
#include <mutex>
#include <atomic>
#include <vector>
#include <algorithm>
#include <stdexcept>
#include <cstring>
#include <cwctype>
#include <set>

namespace desktop {
namespace fs = std::filesystem;
namespace {
struct Less {
    bool operator()(const std::wstring& a,const std::wstring& b) const {
        return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_LESS_THAN;
    }
};
std::wstring safeName(std::wstring s) {
    for(auto& c:s) if(c<32 || std::wstring(L"<>:\"/\\|?*").find(c)!=std::wstring::npos) c=L'_';
    while(!s.empty() && (s.back()==L'.'||s.back()==L' ')) s.pop_back();
    if(s.empty()) s=L"_";
    auto stem=s.substr(0,s.find(L'.'));
    for(auto& c:stem) c=static_cast<wchar_t>(towupper(c));
    if(stem==L"CON"||stem==L"PRN"||stem==L"AUX"||stem==L"NUL"||
       (stem.size()==4 && (stem.substr(0,3)==L"COM"||stem.substr(0,3)==L"LPT") && stem[3]>=L'1'&&stem[3]<=L'9')) s=L"_"+s;
    if(s.size()>240) {auto ext=fs::path(s).extension().wstring(); if(ext.size()>32) ext.clear(); s=s.substr(0,240-ext.size())+ext;}
    return s;
}
void check(NTSTATUS s,const char* message) {if(s<0) throw std::runtime_error(std::string(message)+" (NTSTATUS "+std::to_string(static_cast<unsigned long>(s))+")");}
}
struct WindowsFilesystem::Impl {
    struct Node {bool dir=true; romm_file_id_t id=0; uint64_t size=0; std::wstring path;};
    using Catalog=std::map<std::wstring,Node,Less>;
    struct Handle {Node node; romm_handle_t handle=0; bool opened=false;};
    Catalog catalog;
    std::mutex mutex;
    std::atomic<bool> running{false};
    bool accepting=false;
    std::atomic<unsigned> openFiles{0};
    std::set<Handle*> handles;
    romm_engine_t* engine=nullptr;
    FSP_FILE_SYSTEM* instance=nullptr;
    PSECURITY_DESCRIPTOR security=nullptr;
    FSP_FILE_SYSTEM_INTERFACE ops{};
    static Impl& self(FSP_FILE_SYSTEM* f){return *static_cast<Impl*>(f->UserContext);}
    static NTSTATUS error(romm_result_t r){switch(r){case ROMM_OK:return STATUS_SUCCESS;case ROMM_ERROR_NOT_FOUND:return STATUS_OBJECT_NAME_NOT_FOUND;case ROMM_ERROR_INVALID_HANDLE:return STATUS_INVALID_HANDLE;case ROMM_ERROR_AUTHENTICATION:return STATUS_ACCESS_DENIED;case ROMM_ERROR_CANCELLED:return STATUS_CANCELLED;default:return STATUS_IO_DEVICE_ERROR;}}
    void load(){
        size_t n=0; auto r=desktop::engineApi().listContent(engine,nullptr,0,&n);
        std::vector<char> buf;
        while(r==ROMM_ERROR_BUFFER_TOO_SMALL){buf.resize(n);r=desktop::engineApi().listContent(engine,buf.data(),buf.size(),&n);}
        if(r!=ROMM_OK||buf.empty()) throw std::runtime_error("Unable to list catalog");
        Catalog next; next.emplace(L"\\",Node{true,0,0,L"\\"});
        std::map<std::wstring,std::wstring> mapped;
        next.emplace(L"\\ROMs",Node{true,0,0,L"\\ROMs"});
        next.emplace(L"\\Firmware",Node{true,0,0,L"\\Firmware"});
        mapped.emplace(L"/ROMs",L"\\ROMs");
        mapped.emplace(L"/Firmware",L"\\Firmware");
        auto entries=nlohmann::json::parse(buf.data());
        std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){return a.at("virtual_path")<b.at("virtual_path");});
        for(const auto& e:entries){
            auto raw=QString::fromStdString(
                desktop::mountedContentPath(e)).toStdWString();
            if(raw.empty()||raw.front()!=L'/') throw std::runtime_error("Invalid catalog path");
            std::wstring parent=L"\\", original;
            size_t pos=1;
            while(pos<raw.size()){
                auto end=raw.find(L'/',pos); bool dir=end!=std::wstring::npos;
                auto part=raw.substr(pos,dir?end-pos:std::wstring::npos);
                if(part.empty()||part==L"."||part==L"..") throw std::runtime_error("Unsafe catalog path");
                original+=L"/"+part;
                auto found=mapped.find(original);
                if(dir&&found!=mapped.end()) parent=found->second;
                else {
                    auto name=safeName(part); auto prefix=parent==L"\\"?parent:parent+L"\\";
                    auto path=prefix+name; unsigned i=1;
                    while(next.count(path)){auto p=fs::path(name);path=prefix+p.stem().wstring()+L"~"+std::to_wstring(i++)+p.extension().wstring();}
                    Node node{dir,0,0,path};
                    if(!dir){node.id=e.at("file_id").get<romm_file_id_t>();node.size=e.at("size_bytes").get<uint64_t>();}
                    next.emplace(path,node); if(dir)mapped.emplace(original,path); parent=path;
                }
                if(!dir)break; pos=end+1;
            }
        }
        catalog.swap(next);
    }
    static UINT32 attributes(const Node& n){return (n.dir?FILE_ATTRIBUTE_DIRECTORY:FILE_ATTRIBUTE_READONLY)|FILE_ATTRIBUTE_NOT_CONTENT_INDEXED;}
    static void info(const Node& n,FSP_FSCTL_FILE_INFO* out){*out={};out->FileAttributes=attributes(n);out->FileSize=n.size;out->AllocationSize=(n.size+4095)&~uint64_t(4095);out->IndexNumber=n.dir?0:n.id;out->CreationTime=out->LastAccessTime=out->LastWriteTime=out->ChangeTime=116444736000000000ULL;}
    NTSTATUS copySecurity(PSECURITY_DESCRIPTOR dest,SIZE_T* size){if(!size)return STATUS_SUCCESS;auto n=GetSecurityDescriptorLength(security);auto capacity=*size;*size=n;if(!dest||capacity<n)return STATUS_BUFFER_OVERFLOW;memcpy(dest,security,n);return STATUS_SUCCESS;}
    static NTSTATUS volume(FSP_FILE_SYSTEM* f,FSP_FSCTL_VOLUME_INFO* out){try{auto& s=self(f);std::lock_guard l(s.mutex);*out={};for(auto& p:s.catalog)out->TotalSize+=p.second.size;const wchar_t label[]=L"RomM Library";out->VolumeLabelLength=sizeof(label)-sizeof(wchar_t);memcpy(out->VolumeLabel,label,sizeof(label));return STATUS_SUCCESS;}catch(...){return STATUS_IO_DEVICE_ERROR;}}
    static NTSTATUS securityByName(FSP_FILE_SYSTEM* f,PWSTR name,PUINT32 attr,PSECURITY_DESCRIPTOR sd,SIZE_T* size){try{auto& s=self(f);std::lock_guard l(s.mutex);auto it=s.catalog.find(name);if(it==s.catalog.end())return STATUS_OBJECT_NAME_NOT_FOUND;if(attr)*attr=attributes(it->second);return s.copySecurity(sd,size);}catch(...){return STATUS_IO_DEVICE_ERROR;}}
    static NTSTATUS getSecurity(FSP_FILE_SYSTEM* f,PVOID,PSECURITY_DESCRIPTOR sd,SIZE_T* size){return self(f).copySecurity(sd,size);}
    static NTSTATUS open(FSP_FILE_SYSTEM* f,PWSTR name,UINT32 options,UINT32 access,PVOID* ctx,FSP_FSCTL_FILE_INFO* out){try{
        auto& s=self(f);std::lock_guard l(s.mutex);if(!s.accepting)return STATUS_DEVICE_BUSY;
        if(access&(FILE_WRITE_DATA|FILE_APPEND_DATA|FILE_WRITE_ATTRIBUTES|FILE_WRITE_EA|DELETE|WRITE_DAC|WRITE_OWNER))return STATUS_MEDIA_WRITE_PROTECTED;
        auto it=s.catalog.find(name);if(it==s.catalog.end())return STATUS_OBJECT_NAME_NOT_FOUND;
        auto h=std::make_unique<Handle>();h->node=it->second;
        if((options&FILE_DIRECTORY_FILE)&&!h->node.dir)return STATUS_NOT_A_DIRECTORY;
        if((options&FILE_NON_DIRECTORY_FILE)&&h->node.dir)return STATUS_FILE_IS_A_DIRECTORY;
        s.handles.insert(h.get());
        if(!h->node.dir){auto r=desktop::engineApi().romm_engine_open_file(s.engine,h->node.id,&h->handle);if(r!=ROMM_OK){s.handles.erase(h.get());return error(r);}h->opened=true;++s.openFiles;}
        info(h->node,out);*ctx=h.release();return STATUS_SUCCESS;
    }catch(...){return STATUS_INSUFFICIENT_RESOURCES;}}
    static VOID close(FSP_FILE_SYSTEM* f,PVOID ctx){auto& s=self(f);std::lock_guard l(s.mutex);auto h=static_cast<Handle*>(ctx);if(!s.handles.erase(h))return;if(h->opened){desktop::engineApi().romm_engine_close_file(s.engine,h->handle);--s.openFiles;}delete h;}
    static VOID cleanup(FSP_FILE_SYSTEM*,PVOID,PWSTR,ULONG){}
    static NTSTATUS read(FSP_FILE_SYSTEM* f,PVOID ctx,PVOID buf,UINT64 offset,ULONG length,PULONG count){auto h=static_cast<Handle*>(ctx);*count=0;if(!h->opened)return STATUS_INVALID_DEVICE_REQUEST;if(offset>=h->node.size)return STATUS_END_OF_FILE;size_t n=0;auto r=desktop::engineApi().romm_engine_read_at(self(f).engine,h->handle,offset,buf,static_cast<size_t>(std::min<uint64_t>(length,h->node.size-offset)),&n);*count=static_cast<ULONG>(n);return error(r);}
    static NTSTATUS getInfo(FSP_FILE_SYSTEM*,PVOID ctx,FSP_FSCTL_FILE_INFO* out){info(static_cast<Handle*>(ctx)->node,out);return STATUS_SUCCESS;}
    static NTSTATUS directory(FSP_FILE_SYSTEM* f,PVOID ctx,PWSTR,PWSTR marker,PVOID buf,ULONG length,PULONG count){try{
        auto& s=self(f);auto h=static_cast<Handle*>(ctx);*count=0;if(!h->node.dir)return STATUS_NOT_A_DIRECTORY;std::lock_guard l(s.mutex);
        auto emitEntry=[&](const std::wstring& name,const Node& node){if(marker&&!Less{}(marker,name))return true;alignas(FSP_FSCTL_DIR_INFO) unsigned char data[sizeof(FSP_FSCTL_DIR_INFO)+512*sizeof(wchar_t)]{};auto d=reinterpret_cast<FSP_FSCTL_DIR_INFO*>(data);d->Size=static_cast<UINT16>(sizeof(FSP_FSCTL_DIR_INFO)+name.size()*sizeof(wchar_t));info(node,&d->FileInfo);memcpy(d->FileNameBuf,name.data(),name.size()*sizeof(wchar_t));return !!FspFileSystemAddDirInfo(d,buf,length,count);};
        if(h->node.path!=L"\\"){if(!emitEntry(L".",h->node)||!emitEntry(L"..",Node{}))return STATUS_SUCCESS;}
        auto prefix=h->node.path==L"\\"?h->node.path:h->node.path+L"\\";
        for(auto it=s.catalog.lower_bound(prefix);it!=s.catalog.end();++it){auto& path=it->first;if(path.size()<prefix.size()||CompareStringOrdinal(path.data(),static_cast<int>(prefix.size()),prefix.data(),static_cast<int>(prefix.size()),TRUE)!=CSTR_EQUAL)break;auto name=path.substr(prefix.size());if(!name.empty()&&name.find(L'\\')==std::wstring::npos&&!emitEntry(name,it->second))return STATUS_SUCCESS;}
        FspFileSystemAddDirInfo(nullptr,buf,length,count);return STATUS_SUCCESS;
    }catch(...){return STATUS_IO_DEVICE_ERROR;}}
    void stop(){ {std::lock_guard l(mutex);accepting=false;running=false;} if(instance){FspFileSystemStopDispatcher(instance);FspFileSystemRemoveMountPoint(instance);FspFileSystemDelete(instance);instance=nullptr;}std::lock_guard l(mutex);for(auto h:handles){if(h->opened)desktop::engineApi().romm_engine_close_file(engine,h->handle);delete h;}handles.clear();openFiles=0;engine=nullptr;catalog.clear();if(security){LocalFree(security);security=nullptr;}}
};
WindowsFilesystem::WindowsFilesystem():impl_(std::make_unique<Impl>()){}
WindowsFilesystem::~WindowsFilesystem(){impl_->stop();}
void WindowsFilesystem::mount(romm_engine_t* engine,const std::string& location){
    auto& s=*impl_;if(!engine||s.instance)throw std::runtime_error("Invalid mount state");
    check(FspLoad(nullptr),"WinFsp is not installed or could not load");
    auto path=fs::path(QString::fromStdString(location).toStdWString());
    if(!path.is_absolute()||path==path.root_path())throw std::runtime_error("Invalid library mount location");
    path=path.lexically_normal();
    auto attrs=GetFileAttributesW(path.c_str());
    if(attrs!=INVALID_FILE_ATTRIBUTES){if((attrs&FILE_ATTRIBUTE_REPARSE_POINT)||!fs::is_directory(path)||!fs::is_empty(path))throw std::runtime_error("Library location must be an empty ordinary directory");}
    else if(GetLastError()!=ERROR_FILE_NOT_FOUND&&GetLastError()!=ERROR_PATH_NOT_FOUND)throw std::runtime_error("Cannot inspect mount location");
    fs::create_directories(path.parent_path());
    try{
        s.engine=engine;s.load();
        HANDLE token=nullptr;if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token))throw std::runtime_error("Cannot query current user");
        DWORD bytes=0;GetTokenInformation(token,TokenUser,nullptr,0,&bytes);std::vector<unsigned char> tokenData(bytes);BOOL ok=GetTokenInformation(token,TokenUser,tokenData.data(),bytes,&bytes);CloseHandle(token);if(!ok)throw std::runtime_error("Cannot read current user");
        LPWSTR sid=nullptr;if(!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(tokenData.data())->User.Sid,&sid))throw std::runtime_error("Cannot convert user SID");
        std::wstring acl=L"O:"+std::wstring(sid)+L"G:"+sid+L"D:P(A;;0x1200A9;;;"+sid+L")(A;;0x1200A9;;;SY)(A;;0x1200A9;;;BA)";LocalFree(sid);
        if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(acl.c_str(),SDDL_REVISION_1,&s.security,nullptr))throw std::runtime_error("Cannot create user security descriptor");
        FSP_FSCTL_VOLUME_PARAMS params{};params.Version=sizeof(params);params.SectorSize=512;params.SectorsPerAllocationUnit=8;params.MaxComponentLength=510;params.CasePreservedNames=1;params.UnicodeOnDisk=1;params.PersistentAcls=1;params.ReadOnlyVolume=1;params.UmFileContextIsUserContext2=1;params.FileInfoTimeout=0;wcscpy_s(params.FileSystemName,L"RomM");
        s.ops.GetVolumeInfo=Impl::volume;s.ops.GetSecurityByName=Impl::securityByName;s.ops.GetSecurity=Impl::getSecurity;s.ops.Create=[](FSP_FILE_SYSTEM*, PWSTR, UINT32, UINT32, UINT32, PSECURITY_DESCRIPTOR, UINT64, PVOID*, FSP_FSCTL_FILE_INFO*) -> NTSTATUS { return STATUS_MEDIA_WRITE_PROTECTED; };s.ops.Overwrite=[](FSP_FILE_SYSTEM*, PVOID, UINT32, BOOLEAN, UINT64, FSP_FSCTL_FILE_INFO*) -> NTSTATUS { return STATUS_MEDIA_WRITE_PROTECTED; };s.ops.Open=Impl::open;s.ops.Close=Impl::close;s.ops.Cleanup=Impl::cleanup;s.ops.Read=Impl::read;s.ops.GetFileInfo=Impl::getInfo;s.ops.ReadDirectory=Impl::directory;
        check(FspFileSystemCreate(const_cast<PWSTR>(L"WinFsp.Disk"),&params,&s.ops,&s.instance),"Cannot create WinFsp filesystem");s.instance->UserContext=&s;
        // WinFsp creates the directory junction itself. Remove only an empty directory.
        if(attrs!=INVALID_FILE_ATTRIBUTES&&!RemoveDirectoryW(path.c_str()))throw std::runtime_error("Cannot prepare empty mount directory");
        auto target=path.wstring();check(FspFileSystemSetMountPoint(s.instance,target.data()),"Cannot mount library");s.accepting=true;
        check(FspFileSystemStartDispatcher(s.instance,0),"Cannot start filesystem dispatcher");s.running=true;
    }catch(...){s.stop();throw;}
}
void WindowsFilesystem::unmount(){auto& s=*impl_;{std::lock_guard l(s.mutex);if(s.openFiles)throw std::runtime_error("Close all running games before disconnecting");s.accepting=false;}s.stop();}
bool WindowsFilesystem::isMounted()const noexcept{return impl_->running;}
bool WindowsFilesystem::hasOpenFiles()const noexcept{return impl_->running&&impl_->openFiles!=0;}
bool WindowsFilesystem::refreshCatalog(bool reuseStaged){auto& s=*impl_;std::lock_guard l(s.mutex);if(!s.running)throw std::runtime_error("Virtual library is not mounted");int published=0;auto r=desktop::engineApi().romm_engine_refresh_catalog(s.engine,reuseStaged?1:0,&published);if(r!=ROMM_OK)throw std::runtime_error(desktop::engineApi().romm_result_string(r));if(!published)return false;try{s.load();}catch(...){s.accepting=false;throw;}s.accepting=true;return true;}
}
