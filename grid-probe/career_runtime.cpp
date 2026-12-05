// GRID Career Runtime Probe v0.2: offline, read-only, no injection or hooks.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <set>
#include <chrono>
#include <cwctype>
#include <iomanip>
namespace {
constexpr SIZE_T chunk=1024*1024, overlap=128;
constexpr uint64_t budget=8ull*1024*1024*1024;
constexpr size_t max_hits=1500;
struct Handle {HANDLE h=nullptr;~Handle(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);}};
bool grid_name(std::wstring name){
 for(auto& c:name)c=static_cast<wchar_t>(towlower(c));
 return name==L"gridlegends.exe"||name==L"grid_legends.exe"||name==L"grid legends.exe";
}
std::vector<DWORD> processes(){
 Handle snap{CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0)};std::vector<DWORD> ids;
 if(snap.h==INVALID_HANDLE_VALUE)return ids;
 PROCESSENTRY32W e{};e.dwSize=sizeof(e);
 if(Process32FirstW(snap.h,&e))do{if(grid_name(e.szExeFile))ids.push_back(e.th32ProcessID);}while(Process32NextW(snap.h,&e));
 return ids;
}
bool readable(DWORD p){
 if(p&(PAGE_GUARD|PAGE_NOACCESS))return false;
 switch(p&0xff){case PAGE_READONLY:case PAGE_READWRITE:case PAGE_WRITECOPY:case PAGE_EXECUTE_READ:case PAGE_EXECUTE_READWRITE:case PAGE_EXECUTE_WRITECOPY:return true;default:return false;}
}
unsigned char lower(unsigned char c){return c>='A'&&c<='Z'?c+32:c;}
struct Pattern{const char* name;std::vector<unsigned char> bytes;bool wide;};
std::vector<Pattern> patterns(){
 std::vector<Pattern> p;
 for(auto s:{"mckane","manzi","nathan mckane","valentin manzi","ai.force_teammate_id","force_teammate_id","driver_profile","driver_id","driverid","entrant_id","roster"}){
  for(bool wide:{false,true}){Pattern x{s,{},wide};for(const char* c=s;*c;++c){x.bytes.push_back(*c);if(wide)x.bytes.push_back(0);}p.push_back(std::move(x));}
 }
 return p;
}
bool letter(unsigned char c){c=lower(c);return c>='a'&&c<='z';}
bool ident(unsigned char c){return letter(c)||c=='_'||(c>='0'&&c<='9');}
bool word(const std::vector<unsigned char>&b,size_t n,size_t i,const Pattern&p){
 const size_t len=p.bytes.size();if(i+len>n)return false;
 const bool name=std::strcmp(p.name,"mckane")==0||std::strcmp(p.name,"manzi")==0||std::strcmp(p.name,"nathan mckane")==0||std::strcmp(p.name,"valentin manzi")==0;
 auto boundary=[&](unsigned char c){return name?ident(c):letter(c);};
 for(size_t j=0;j<len;++j)if(lower(b[i+j])!=p.bytes[j])return false;
 if(p.wide){
  if(i>=2&&b[i-1]==0&&boundary(b[i-2]))return false;
  if(i+len+1<n&&b[i+len+1]==0&&boundary(b[i+len]))return false;
 }else{
  if(i&&boundary(b[i-1]))return false;
  if(i+len<n&&boundary(b[i+len]))return false;
 }
 return true;
}
// Only short printable runs that contain the known search anchor. No
// memory dumps, unrelated strings, pointers or save contents.
std::string context(const std::vector<unsigned char>& b,size_t n,size_t i,const Pattern&p){
 const size_t step=p.wide?2:1;
 auto valid=[&](size_t j){return j+step<=n&&b[j]>=32&&b[j]<=126&&(!p.wide||b[j+1]==0);};
 size_t a=i,z=i+p.bytes.size();
 while(a>=step&&i-a<40*step&&valid(a-step))a-=step;
 while(z+step<=n&&z-i<80*step&&valid(z))z+=step;
 std::string s;for(size_t j=a;j<z;j+=step)s.push_back(char(b[j]));return s;
}
std::string hex(uint64_t a){char x[32];std::snprintf(x,sizeof x,"%llx",(unsigned long long)a);return x;}
}
int wmain(int argc,wchar_t**argv){
 auto ids=processes();
 if(ids.size()!=1){std::wcerr<<L"Expected exactly one GRID Legends process, found "<<ids.size()<<L". Launch the game in offline career first.\n";return 1;}
 DWORD pid=ids[0];Handle proc{OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,pid)};
 if(!proc.h){std::cerr<<"Read-only process access refused ("<<GetLastError()<<"). No bypass attempted.\n";return 2;}
 wchar_t path[32768]{};DWORD pathlen=32768;
 if(!QueryFullProcessImageNameW(proc.h,0,path,&pathlen)||!grid_name(std::filesystem::path(path).filename().wstring())){std::cerr<<"Executable identity could not be verified.\n";return 3;}
 std::wstring label=argc>1?argv[1]:L"career";
 if(label.empty()||label.size()>32||label.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::wstring::npos){std::cerr<<"Use a short label (career, race, roster).\n";return 4;}
 SYSTEMTIME t{};GetLocalTime(&t);wchar_t filename[160]{};
 swprintf_s(filename,L"GRIDCareerRuntime_%ls_%04u%02u%02u_%02u%02u%02u_%lu.tsv",label.c_str(),t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,pid);
 std::ofstream out{std::filesystem::path(filename)};if(!out){std::cerr<<"Cannot create log.\n";return 5;}
 out<<"pattern\tencoding\taddress\tallocation_base\tallocation_offset\tregion_type\tcontext\tnearby_small_dwords_unverified\n";
 auto pats=patterns();std::vector<size_t> counts(pats.size());
 std::vector<unsigned char> buf(chunk+overlap);
 SYSTEM_INFO si{};GetNativeSystemInfo(&si);
 uintptr_t addr=reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress),end=reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);
 uint64_t bytes=0,attempted=0,regions=0,failures=0,skipped=0;size_t hits=0;
 const auto start=std::chrono::steady_clock::now();auto next_progress=uint64_t(256)*1024*1024;
 // Prefer heap and file-backed data; image code is excluded. No suspend,
 // write, allocation in target, remote thread or protection changes.
 while(addr<end&&attempted<budget&&hits<max_hits&&std::chrono::steady_clock::now()-start<std::chrono::minutes(3)){
  MEMORY_BASIC_INFORMATION m{};if(!VirtualQueryEx(proc.h,reinterpret_cast<void*>(addr),&m,sizeof m))break;
  auto base=reinterpret_cast<uintptr_t>(m.BaseAddress);
  if(m.RegionSize==0||base>UINTPTR_MAX-m.RegionSize)break;
  auto next=base+m.RegionSize;if(next<=addr)break;addr=next;
  if(m.State!=MEM_COMMIT||!readable(m.Protect)||(m.Type!=MEM_PRIVATE&&m.Type!=MEM_MAPPED)){++skipped;continue;}
  ++regions;
  for(SIZE_T off=0;off<m.RegionSize&&attempted<budget&&hits<max_hits;){
   if(std::chrono::steady_clock::now()-start>=std::chrono::minutes(3))break;
   SIZE_T size=static_cast<SIZE_T>(std::min<uint64_t>(std::min<SIZE_T>(chunk,m.RegionSize-off),budget-attempted));
   if(!size)break;
   SIZE_T want=std::min<SIZE_T>(size+overlap,m.RegionSize-off),got=0;
   BOOL ok=ReadProcessMemory(proc.h,reinterpret_cast<void*>(base+off),buf.data(),want,&got);
   attempted+=size;
   if(!ok||got==0){++failures;off+=size;continue;}
   bytes+=std::min(got,size);
   const size_t limit=std::min(got,size);
   for(size_t i=0;i<limit&&hits<max_hits;++i){
    unsigned char c=lower(buf[i]);if(c!='m'&&c!='r'&&c!='t'&&c!='d'&&c!='e'&&c!='a'&&c!='f'&&c!='n'&&c!='v')continue;
    for(size_t k=0;k<pats.size()&&hits<max_hits;++k){
     const auto&p=pats[k];if(counts[k]>=(k>=8&&k<12?150u:75u)||p.bytes[0]!=c||!word(buf,got,i,p))continue;
     auto at=base+off+i;auto alloc=reinterpret_cast<uintptr_t>(m.AllocationBase);
     out<<p.name<<'\t'<<(p.wide?"utf16le":"ascii")<<"\t0x"<<hex(at)<<"\t0x"<<hex(alloc)<<"\t0x"<<hex(at-alloc)<<'\t'<<(m.Type==MEM_PRIVATE?"private":"mapped")<<'\t'<<context(buf,got,i,p)<<'\t';
     // Candidate small integers only for actual surname anchors, not
     // a guessed ID. Report offsets relative to anchor, never raw pointers.
     if(k<8){for(int delta=-32;delta<=32;delta+=4){
       if(delta>=0&&size_t(delta)<p.bytes.size())continue;
       int64_t j=int64_t(i)+delta;if(j<0||uint64_t(j)+4>got)continue;
       uint32_t v;std::memcpy(&v,buf.data()+j,4);if(v>0&&v<=1000000)out<<delta<<':'<<v<<';';
     }}
     out<<'\n';++counts[k];++hits;
    }
   }
   off+=size;
   if(attempted>=next_progress){std::cout<<"Scanned "<<attempted/(1024*1024)<<" MiB; candidate matches "<<hits<<"\n";out.flush();next_progress+=256ull*1024*1024;}
  }
 }
 out<<"# pid="<<pid<<" attempted="<<attempted<<" read="<<bytes<<" regions="<<regions<<" failed_reads="<<failures<<" skipped_regions="<<skipped<<" matches="<<hits<<" limit_bytes="<<budget<<" max_seconds=180\n";
 for(size_t i=0;i<pats.size();++i)out<<"# "<<pats[i].name<<' '<<(pats[i].wide?"utf16le":"ascii")<<'='<<counts[i]<<'\n';
 out<<"# Names and nearby integers are unverified leads; not driver IDs. No match does not rule out hashed/localized/packed data. Address stability only within same game process.\n";
 out.close();std::wcout<<L"Done. Send "<<filename<<L"\n";return 0;
}
