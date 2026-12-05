// GRID FOV source experiment v0.1: offline, read-only, no injection or hooks.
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
constexpr SIZE_T chunk=1024*1024, overlap=416;
constexpr uint64_t budget=8ull*1024*1024*1024;
constexpr size_t max_hits=400000;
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


enum Encoding{Degrees,Radians,VerticalDegrees,VerticalRadians,TanHalf,CotHalf};
constexpr float pi=3.14159265358979323846f;
constexpr float aspect=16.f/9.f;
const char* names[]={"horizontal_degrees","horizontal_radians","vertical_degrees","vertical_radians","tan_half_horizontal","cot_half_horizontal"};
float to_fov(float x,int k){
 if(!std::isfinite(x)||x<=0.f)return 0.f;
 switch(k){
 case Degrees:return x;
 case Radians:return x*180.f/pi;
 case VerticalDegrees:return 2.f*std::atan(std::tan(x*pi/360.f)*aspect)*180.f/pi;
 case VerticalRadians:return 2.f*std::atan(std::tan(x/2.f)*aspect)*180.f/pi;
 case TanHalf:return 2.f*std::atan(x)*180.f/pi;
 case CotHalf:return 2.f*std::atan(1.f/x)*180.f/pi;
 default:return 0.f;
 }
}
float encode(float h,int k){
 float rad=h*pi/180.f;float v=2.f*std::atan(std::tan(rad/2.f)/aspect);
 switch(k){case Degrees:return h;case Radians:return rad;case VerticalDegrees:return v*180.f/pi;case VerticalRadians:return v;case TanHalf:return std::tan(rad/2.f);case CotHalf:return 1.f/std::tan(rad/2.f);default:return 0;}
}
struct Candidate{uintptr_t addr,alloc;int k;float values[4];};
struct Range{float lo,hi;};
bool match(float x,int k,Range r){float a=to_fov(x,k);return a>=r.lo&&a<=r.hi;}
bool read_value(HANDLE h,uintptr_t addr,float &v){SIZE_T got=0;return ReadProcessMemory(h,reinterpret_cast<void*>(addr),&v,sizeof v,&got)&&got==sizeof v&&std::isfinite(v);}
void prompt(const char* s){std::cout<<s<<"\nPress Enter here AFTER setting the camera in GRID, then leave the camera unchanged until capture finishes.\n"<<std::flush;std::string line;std::getline(std::cin,line);}
bool self_test(){for(int k=0;k<6;++k)for(float x:{80.f,89.f,100.f})if(std::abs(to_fov(encode(x,k),k)-x)>0.01f)return false;return true;}
}
int wmain(int argc,wchar_t** argv){
 if(argc>1&&std::wstring(argv[1])==L"--self-test"){bool ok=self_test();std::cout<<(ok?"FOV encoding tests passed\n":"FOV encoding tests failed\n");return ok?0:1;}
 auto ids=processes();if(ids.size()!=1){std::cerr<<"Open one offline GRID Legends session first.\n";return 1;}
 DWORD pid=ids[0];Handle proc{OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,pid)};
 if(!proc.h){std::cerr<<"Read-only access refused. No bypass attempted.\n";return 2;}
 wchar_t exe[32768]{};DWORD n=32768;
 if(!QueryFullProcessImageNameW(proc.h,0,exe,&n)||!grid_name(std::filesystem::path(exe).filename().wstring()))return 3;
 SYSTEMTIME t{};GetLocalTime(&t);wchar_t filename[160]{};
 swprintf_s(filename,L"GRIDFovSource_%04u%02u%02u_%02u%02u%02u_%lu.tsv",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,pid);
 std::ofstream out{std::filesystem::path(filename)};if(!out)return 4;
 out<<"address\tallocation_base\tencoding\tfar_raw\tcockpit_raw\tnear_raw\tfar_repeat_raw\tfar_hfov\tcockpit_hfov\tnear_hfov\tfar_repeat_hfov\tpossible_projection_copy\n"<<std::setprecision(9);
 std::vector<Candidate> candidates;candidates.reserve(100000);
 std::vector<unsigned char> buf(chunk);
 // Prior snapshots show 80 degree far, 89 cockpit and near roughly 97-100.
 // Keep the first scan narrow, and never treat a correlated scalar as proof
 // of a camera owner. Search degrees, radians and common projection forms.
 constexpr Range ranges[]={{79.5f,81.f},{88.5f,89.5f},{96.f,102.f},{79.5f,81.f}};
 prompt("Step 1/4: FAR chase, stationary if possible (native FOV, 16:9).");
 SYSTEM_INFO si{};GetNativeSystemInfo(&si);
 uintptr_t addr=reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress),end=reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);
 uint64_t scanned=0,attempted=0,failed=0;bool capped=false;
 std::array<float,6> lo{},hi{};for(int k=0;k<6;++k){auto a=encode(ranges[0].lo,k),b=encode(ranges[0].hi,k);lo[k]=std::min(a,b);hi[k]=std::max(a,b);}
 auto start=std::chrono::steady_clock::now();
 uint64_t progress=512ull*1024*1024;
 while(addr<end&&attempted<budget&&!capped&&std::chrono::steady_clock::now()-start<std::chrono::minutes(3)){
  MEMORY_BASIC_INFORMATION m{};if(!VirtualQueryEx(proc.h,reinterpret_cast<void*>(addr),&m,sizeof m))break;
  auto base=reinterpret_cast<uintptr_t>(m.BaseAddress);if(!m.RegionSize||base>UINTPTR_MAX-m.RegionSize||base+m.RegionSize<=addr)break;addr=base+m.RegionSize;
  // writable CPU-private data, never image code, read-only GPU mappings, guard pages or process modification.
  if(m.State!=MEM_COMMIT||m.Type!=MEM_PRIVATE||!readable(m.Protect)||(m.Protect&0xff)!=PAGE_READWRITE)continue;
  for(SIZE_T off=0;off<m.RegionSize&&attempted<budget&&!capped;){
   if(std::chrono::steady_clock::now()-start>=std::chrono::minutes(3))break;
   SIZE_T size=static_cast<SIZE_T>(std::min<uint64_t>(std::min<SIZE_T>(chunk,m.RegionSize-off),budget-attempted)),got=0;if(!size)break;
   attempted+=size;
   if(!ReadProcessMemory(proc.h,reinterpret_cast<void*>(base+off),buf.data(),size,&got)||got<4){++failed;off+=size;continue;}
   scanned+=got;
   for(size_t i=0;i+4<=got&&!capped;i+=4){
    float x;std::memcpy(&x,buf.data()+i,4);
    for(int k=0;k<6;++k)if(x>=lo[k]&&x<=hi[k]){
     if(candidates.size()>=max_hits){capped=true;break;}
     candidates.push_back({base+off+i,reinterpret_cast<uintptr_t>(m.AllocationBase),k,{x,0,0,0}});
    }
   }
   off+=size;if(attempted>=progress){std::cout<<"Scanned "<<attempted/(1024*1024)<<" MiB, first-pass candidates "<<candidates.size()<<"\n";progress+=512ull*1024*1024;}
  }
 }
 std::cout<<"First-pass candidates: "<<candidates.size()<<"\n";
 const char* prompts[]={"Step 2/4: COCKPIT.","Step 3/4: NEAR chase.","Step 4/4: FAR chase again."};
 for(int step=1;step<=3;++step){
  prompt(prompts[step-1]);
  candidates.erase(std::remove_if(candidates.begin(),candidates.end(),[&](Candidate& c){
   MEMORY_BASIC_INFORMATION m{};if(!VirtualQueryEx(proc.h,reinterpret_cast<void*>(c.addr),&m,sizeof m)||m.State!=MEM_COMMIT||reinterpret_cast<uintptr_t>(m.AllocationBase)!=c.alloc||!readable(m.Protect))return true;
   float v;if(!read_value(proc.h,c.addr,v)||!match(v,c.k,ranges[step]))return true;c.values[step]=v;return false;
  }),candidates.end());
  std::cout<<"Survivors: "<<candidates.size()<<"\n";if(candidates.empty())break;
 }
 for(auto& c:candidates){
  // If both adjacent 4x4 matrices have matching X scale, label likely render copy,
  // not native scalar source. This is a heuristic; other copies may remain.
  float p[32]{};SIZE_T got=0;bool copy=false;
  if(ReadProcessMemory(proc.h,reinterpret_cast<void*>(c.addr),p,sizeof p,&got)&&got==sizeof p){
   copy=(c.k==CotHalf&&std::abs(p[0]-p[16])<.0001f&&std::abs(p[5]-p[21])<.0001f&&std::abs(p[15])<.0001f&&std::abs(p[31])<.0001f);
  }
  out<<"0x"<<std::hex<<c.addr<<"\t0x"<<c.alloc<<std::dec<<'\t'<<names[c.k];
  for(float v:c.values)out<<'\t'<<v;for(float v:c.values)out<<'\t'<<to_fov(v,c.k);out<<'\t'<<(copy?"yes":"unknown")<<'\n';
 }
 out<<"# pid="<<pid<<" scanned="<<scanned<<" attempted="<<attempted<<" failed_reads="<<failed<<" capped="<<capped<<" final_candidates="<<candidates.size()<<'\n';
 out<<"# Read-only source candidates, not verified native owner. No FOV write performed. Native 16:9 angle hypotheses from prior snapshots; dynamic camera or other aspect can yield no matches.\n";
 out.close();std::wcout<<L"Send "<<filename<<L"\n";return 0;
}
