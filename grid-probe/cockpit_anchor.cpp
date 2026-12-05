// GRID Cockpit FOV Anchor v0.1: offline, read-only, no injection or hooks.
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
#include <cmath>
#include <limits>
namespace {
constexpr SIZE_T chunk=256*1024;
constexpr uint64_t budget=128ull*1024*1024;
constexpr size_t per_kind=4096;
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



struct Region{uintptr_t base,alloc;SIZE_T size;};
struct Hit{uintptr_t addr,alloc;int kind;uint32_t first,last;};
constexpr const char* names[]={"normalized_float","degrees_float","degrees_integer"};
uint32_t bits(float f){uint32_t x;std::memcpy(&x,&f,4);return x;}
float value(uint32_t x,int k){if(k==2)return float(x);float f;std::memcpy(&f,&x,4);return f;}
uint32_t expect(int n,int k){return k==0?bits(n/100.f):k==1?bits(float(n)):uint32_t(n);}
bool matches(uint32_t v,int n,int k){uint32_t e=expect(n,k);return k==0?(v>=e-2&&v<=e+2):v==e;}
uint32_t at(const unsigned char* p){uint32_t x;std::memcpy(&x,p,4);return x;}
bool prompt(const char* s){std::cout<<s<<"\nPress Enter when the change is applied and you have returned to the race. Keep the car stationary.\n"<<std::flush;std::string line;return bool(std::getline(std::cin,line));}
void row(std::ofstream& o,const char* stage,const Hit& h,uint32_t v){o<<stage<<"\t0x"<<std::hex<<h.addr<<"\t0x"<<h.alloc<<std::dec<<'\t'<<names[h.kind]<<'\t'<<std::setprecision(9)<<value(v,h.kind)<<'\t'<<v<<'\n';}
bool self_test(){return matches(bits(.55f),55,0)&&matches(bits(.95f),95,0)&&matches(bits(75.f),75,1)&&matches(75,75,2)&&!matches(bits(.95f),75,0);}
}
int wmain(int argc,wchar_t** argv){
 if(argc>1&&std::wstring(argv[1])==L"--self-test"){bool ok=self_test();std::cout<<(ok?"Anchor encoding tests passed\n":"Anchor encoding tests failed\n");return ok?0:1;}
 unsigned slice=0;
 if(argc>1){try{auto n=std::stoul(argv[1]);if(n>63)return 1;slice=unsigned(n);}catch(...){std::cerr<<"Optional argument: scan slice number 0..63.\n";return 1;}}
 auto ids=processes();if(ids.size()!=1){std::cerr<<"Open one offline GRID Legends session first.\n";return 1;}
 DWORD pid=ids[0];Handle proc{OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,pid)};
 if(!proc.h){std::cerr<<"Read-only access refused. No bypass attempted.\n";return 2;}
 wchar_t exe[32768]{};DWORD n=32768;
 if(!QueryFullProcessImageNameW(proc.h,0,exe,&n)||!grid_name(std::filesystem::path(exe).filename().wstring()))return 3;
 SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
 SYSTEMTIME t{};GetLocalTime(&t);wchar_t filename[160]{};
 swprintf_s(filename,L"GRIDCockpitFovAnchor_%04u%02u%02u_%02u%02u%02u_%lu_slice%u.tsv",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,pid,slice);
 std::ofstream out{std::filesystem::path(filename)};if(!out)return 4;
 out<<"stage\taddress\tallocation_base\tencoding\tvalue\traw_u32\n# pid="<<pid<<" slice="<<slice<<" budget="<<budget<<"\n";out.flush();
 std::cout<<"Read-only, 128 MiB max per run, below-normal priority. Ctrl+C cancels; completed stages stay in the TSV.\n";
 if(!prompt("Step 1/4: DRIVER HEAD CAMERA, set in-game FOV to 55."))return 0;
 SYSTEM_INFO si{};GetNativeSystemInfo(&si);const SIZE_T page=si.dwPageSize;
 uintptr_t addr=reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress),end=reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);
 std::vector<Region> regions;
 while(addr<end&&regions.size()<100000){
  MEMORY_BASIC_INFORMATION m{};if(!VirtualQueryEx(proc.h,reinterpret_cast<void*>(addr),&m,sizeof m))break;
  auto base=reinterpret_cast<uintptr_t>(m.BaseAddress);if(!m.RegionSize||base>UINTPTR_MAX-m.RegionSize||base+m.RegionSize<=addr)break;addr=base+m.RegionSize;
  if(m.State==MEM_COMMIT&&m.Type==MEM_PRIVATE&&readable(m.Protect)&&(m.Protect&0xff)==PAGE_READWRITE)regions.push_back({base,reinterpret_cast<uintptr_t>(m.AllocationBase),m.RegionSize});
 }
 // Prefer small/medium allocations, then large heaps. Stable ordering is best-effort.
 auto bucket=[](SIZE_T n){return n<=1024*1024?0:n<=16*1024*1024?1:2;};
 std::sort(regions.begin(),regions.end(),[&](const Region&a,const Region&b){int x=bucket(a.size),y=bucket(b.size);return x!=y?x<y:a.base<b.base;});
 std::vector<Hit> hits;hits.reserve(3*per_kind);std::array<size_t,3> counts{};std::array<bool,3> capped{};
 std::vector<unsigned char> buf(chunk);
 uint64_t skip=uint64_t(slice)*budget,attempted=0,read=0,failed=0;
 auto start=std::chrono::steady_clock::now();bool timeout=false;
 for(const Region&r:regions){
  if(skip>=r.size){skip-=r.size;continue;}
  SIZE_T off=SIZE_T(skip);skip=0;
  for(;off<r.size&&attempted<budget;){
   if(std::chrono::steady_clock::now()-start>=std::chrono::seconds(12)){timeout=true;break;}
   SIZE_T size=SIZE_T(std::min<uint64_t>(std::min<SIZE_T>(chunk,r.size-off),budget-attempted));if(!size)break;
   SIZE_T got=0;BOOL ok=ReadProcessMemory(proc.h,reinterpret_cast<void*>(r.base+off),buf.data(),size,&got);attempted+=size;
   if(ok&&got>=4){read+=got;
    for(size_t i=0;i+4<=got;i+=4){uint32_t v=at(buf.data()+i);
     for(int k=0;k<3;++k)if(matches(v,55,k)){
      if(counts[k]>=per_kind){capped[k]=true;continue;}
      Hit h{r.base+off+i,r.alloc,k,v,v};hits.push_back(h);++counts[k];row(out,"cockpit55",h,v);
     }
    }
   }else ++failed;
   off+=size;
   if(attempted%(4ull*1024*1024)==0){out.flush();Sleep(2);}
  }
  out.flush();
  if(timeout||attempted>=budget)break;
 }
 out<<"# stage=cockpit55 attempted="<<attempted<<" read="<<read<<" failed="<<failed<<" time_limited="<<timeout<<" hits="<<hits.size()<<" capped_normalized="<<capped[0]<<" capped_float="<<capped[1]<<" capped_integer="<<capped[2]<<"\n";out.flush();
 std::cout<<"Initial candidates: "<<hits.size()<<" (saved)\n";
 if(hits.empty()){std::cout<<"No candidates in this slice. Try the next slice if needed.\n";return 0;}
 // Re-read a page once per group of candidates rather than one syscall per float.
 std::sort(hits.begin(),hits.end(),[](const Hit&a,const Hit&b){return a.addr<b.addr;});
 std::vector<unsigned char> pagebuf(page);
 auto capture=[&](const char* stage,int expected,bool filter){
  std::vector<Hit> next;next.reserve(hits.size());size_t i=0;
  for(;i<hits.size();){
   uintptr_t base=hits[i].addr-(hits[i].addr%page);
   size_t j=i+1;while(j<hits.size()&&hits[j].addr-base<page)++j;
   MEMORY_BASIC_INFORMATION m{};SIZE_T got=0;
   bool ok=VirtualQueryEx(proc.h,reinterpret_cast<void*>(base),&m,sizeof m)&&m.State==MEM_COMMIT&&readable(m.Protect)&&ReadProcessMemory(proc.h,reinterpret_cast<void*>(base),pagebuf.data(),page,&got);
   if(ok)for(size_t k=i;k<j;++k){auto h=hits[k];auto offset=h.addr-base;
    if(h.alloc!=reinterpret_cast<uintptr_t>(m.AllocationBase)||offset+4>got)continue;
    uint32_t v=at(pagebuf.data()+offset);if(filter&&!matches(v,expected,h.kind))continue;
    if(!filter){float f=value(v,h.kind);if(!std::isfinite(f)||f<0||f>200.f)continue;}
    h.last=v;row(out,stage,h,v);next.push_back(h);
   }
   i=j;if(i%256==0)Sleep(1);
  }
  hits.swap(next);out<<"# stage="<<stage<<" survivors="<<hits.size()<<'\n';out.flush();std::cout<<stage<<": "<<hits.size()<<" candidates (saved)\n";
 };
 if(!prompt("Step 2/4: stay in DRIVER HEAD CAMERA, change in-game FOV to 95."))return 0;
 capture("cockpit95",95,true);if(hits.empty())return 0;
 if(!prompt("Step 3/4: stay in DRIVER HEAD CAMERA, change in-game FOV to 75."))return 0;
 capture("cockpit75",75,true);if(hits.empty())return 0;
 if(!prompt("Step 4/4: switch to FAR CHASE, leave in-game FOV at 75."))return 0;
 capture("far75",75,false);
 out<<"# Final addresses are setting-correlated leads, not verified native camera owners. Far stage records whether the same field persists or changes. No writes performed.\n";out.flush();
 std::wcout<<L"Send "<<filename<<L"\n";return 0;
}
