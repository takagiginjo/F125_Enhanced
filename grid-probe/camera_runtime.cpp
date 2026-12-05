// GRID Camera Runtime Probe v0.1: offline, read-only, no injection or hooks.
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
constexpr size_t max_hits=8192;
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

float readf(const unsigned char* b,size_t n){float x;std::memcpy(&x,b+n,4);return x;}
bool close(float a,float b,float epsilon=0.0001f){return std::isfinite(a)&&std::isfinite(b)&&std::abs(a-b)<=epsilon;}
bool plausible(const float* p,int& orientation){
 for(int j=0;j<16;++j)if(!std::isfinite(p[j]))return false;
 float x=std::abs(p[0]),y=std::abs(p[5]);
 if(x<0.2f||x>12.f||y<0.2f||y>12.f||y/x<0.5f||y/x>4.f)return false;
 for(int j:{1,3,4,7,12,13,15})if(std::abs(p[j])>0.0001f)return false;
 if(std::abs(p[10])>2.f)return false;
 bool row=close(std::abs(p[11]),1.f),col=close(std::abs(p[14]),1.f);
 if(!row&&!col)return false;
 // Row/column-major projections, including small temporal jitter.
 if(row&&std::abs(p[2])<0.0001f&&std::abs(p[6])<0.0001f&&std::abs(p[8])<0.5f&&std::abs(p[9])<0.5f&&std::abs(p[14])>1e-7f&&std::abs(p[14])<10000.f){orientation=0;return true;}
 if(col&&std::abs(p[8])<0.0001f&&std::abs(p[9])<0.0001f&&std::abs(p[2])<0.5f&&std::abs(p[6])<0.5f&&std::abs(p[11])>1e-7f&&std::abs(p[11])<10000.f){orientation=1;return true;}
 return false;
}
bool candidate(const unsigned char* p,float* a,float* b,float* pos,int& layout){
 // The reflected g_scene projections are adjacent: +576 and +640.
 // First reject non-projection data with cheap scalar tests.
 const float x=std::abs(readf(p,0)), y=std::abs(readf(p,20));
 if(!(x>=0.2f&&x<=12.f&&y>=0.2f&&y<=12.f)||!close(readf(p,0),readf(p,64))||!close(readf(p,20),readf(p,84))||!close(readf(p,60),0.f)||!close(readf(p,124),0.f))return false;
 std::memcpy(a,p,64);std::memcpy(b,p+64,64);std::memcpy(pos,p+400,16);
 int other=-1;
 if(!plausible(a,layout)||!plausible(b,other)||layout!=other||!close(a[10],b[10])||!close(a[11],b[11])||!close(a[14],b[14]))return false;
 for(int j=0;j<4;++j)if(!std::isfinite(pos[j])||std::abs(pos[j])>1e8f)return false;
 return true;
}
bool self_test(){
 float row[16]={1.2f,0,0,0,0,2.1f,0,0,.001f,-.002f,1.001f,1,0,0,-.1f,0};
 std::array<unsigned char,416> data{};std::memcpy(data.data(),row,64);
 row[8]=row[9]=0;std::memcpy(data.data()+64,row,64);
 float a[16],b[16],pos[4];int l=-1;
 if(!candidate(data.data(),a,b,pos,l)||l!=0)return false;
 data[64+20]=0; // perturb the second projection beyond tolerance
 float bad=3.f;std::memcpy(data.data()+84,&bad,4);
 if(candidate(data.data(),a,b,pos,l))return false;
 float col[16]={1.2f,0,.001f,0,0,2.1f,-.002f,0,0,0,1.001f,-.1f,0,0,1,0};
 std::memcpy(data.data(),col,64);col[2]=col[6]=0;std::memcpy(data.data()+64,col,64);
 return candidate(data.data(),a,b,pos,l)&&l==1;
}
}
int wmain(int argc,wchar_t** argv){
 if(argc>1&&std::wstring(argv[1])==L"--self-test"){bool ok=self_test();std::cout<<(ok?"Projection tests passed\n":"Projection tests failed\n");return ok?0:1;}
 auto ids=processes();
 if(ids.size()!=1){std::cerr<<"Expected exactly one GRID Legends process. Use offline single-player.\n";return 1;}
 DWORD pid=ids[0];Handle proc{OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,pid)};
 if(!proc.h){std::cerr<<"Read-only process access refused ("<<GetLastError()<<"). No bypass attempted.\n";return 2;}
 wchar_t path[32768]{};DWORD pathlen=32768;
 if(!QueryFullProcessImageNameW(proc.h,0,path,&pathlen)||!grid_name(std::filesystem::path(path).filename().wstring()))return 3;
 std::wstring label=argc>1?argv[1]:L"camera";
 if(label.empty()||label.size()>32||label.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::wstring::npos){std::cerr<<"Use a short camera label.\n";return 4;}
 const bool fine=argc>2&&std::wstring(argv[2])==L"--fine";
 const size_t stride=fine?4:16;
 SYSTEMTIME t{};GetLocalTime(&t);wchar_t filename[160]{};
 swprintf_s(filename,L"GRIDCameraRuntime_%ls_%04u%02u%02u_%02u%02u%02u_%lu.tsv",label.c_str(),t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,pid);
 std::ofstream out{std::filesystem::path(filename)};if(!out)return 5;
 out<<"projection_address\tallocation_base\tallocation_offset\tregion_type\tlayout\thfov_deg\tvfov_deg\taspect\tcamera_x_candidate\tcamera_y_candidate\tcamera_z_candidate";
 for(int j=0;j<16;++j)out<<"\tprojection_"<<j;
 for(int j=0;j<16;++j)out<<"\tprojection_nj_"<<j;
 out<<'\n'<<std::setprecision(9);
 std::vector<unsigned char> buf(chunk+overlap);
 SYSTEM_INFO si{};GetNativeSystemInfo(&si);
 uintptr_t addr=reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress),end=reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);
 uint64_t attempted=0,bytes=0,regions=0,failures=0,skipped=0,hits=0;
 const auto start=std::chrono::steady_clock::now();
 uint64_t next_progress=512ull*1024*1024;
 auto timed_out=[&](){return std::chrono::steady_clock::now()-start>=std::chrono::minutes(3);};
 while(addr<end&&attempted<budget&&hits<max_hits&&!timed_out()){
  MEMORY_BASIC_INFORMATION m{};if(!VirtualQueryEx(proc.h,reinterpret_cast<void*>(addr),&m,sizeof m))break;
  auto base=reinterpret_cast<uintptr_t>(m.BaseAddress);
  if(!m.RegionSize||base>UINTPTR_MAX-m.RegionSize||base+m.RegionSize<=addr)break;
  addr=base+m.RegionSize;
  if(m.State!=MEM_COMMIT||!readable(m.Protect)||(m.Type!=MEM_PRIVATE&&m.Type!=MEM_MAPPED)){++skipped;continue;}
  ++regions;
  for(SIZE_T off=0;off<m.RegionSize&&attempted<budget&&hits<max_hits&&!timed_out();){
   SIZE_T size=static_cast<SIZE_T>(std::min<uint64_t>(std::min<SIZE_T>(chunk,m.RegionSize-off),budget-attempted));if(!size)break;
   SIZE_T want=std::min<SIZE_T>(size+overlap,m.RegionSize-off),got=0;
   BOOL ok=ReadProcessMemory(proc.h,reinterpret_cast<void*>(base+off),buf.data(),want,&got);attempted+=size;
   if(!ok||got<416){++failures;off+=size;continue;}
   bytes+=std::min(got,size);
   const size_t limit=std::min<SIZE_T>(size,got-415);
   const size_t first=(stride-(base+off)%stride)%stride;
   for(size_t i=first;i<limit&&hits<max_hits;i+=stride){
    float a[16],b[16],pos[4];int layout=-1;
    if(!candidate(buf.data()+i,a,b,pos,layout))continue;
    uintptr_t at=base+off+i,alloc=reinterpret_cast<uintptr_t>(m.AllocationBase);
    float x=std::abs(b[0]),y=std::abs(b[5]);
    out<<"0x"<<std::hex<<at<<"\t0x"<<alloc<<"\t0x"<<at-alloc<<std::dec<<'\t'<<(m.Type==MEM_PRIVATE?"private":"mapped")<<'\t'<<(layout?"column":"row")<<'\t'
      <<2.f*std::atan(1.f/x)*57.295779513f<<'\t'<<2.f*std::atan(1.f/y)*57.295779513f<<'\t'<<y/x<<'\t'<<pos[0]<<'\t'<<pos[1]<<'\t'<<pos[2];
    for(float v:a)out<<'\t'<<v;for(float v:b)out<<'\t'<<v;out<<'\n';++hits;
   }
   off+=size;
   if(attempted>=next_progress){std::cout<<"Scanned "<<attempted/(1024*1024)<<" MiB; candidate pairs "<<hits<<"\n";out.flush();next_progress+=512ull*1024*1024;}
  }
 }
 out<<"# pid="<<pid<<" attempted="<<attempted<<" read="<<bytes<<" regions="<<regions<<" failed_reads="<<failures<<" skipped_regions="<<skipped<<" candidates="<<hits<<" stride="<<stride<<" budget="<<budget<<" elapsed_ms="<<std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count()<<'\n';
 out<<"# Candidate pairs only; position offset hypothesis +400. No camera owner or writable FOV field verified. Addresses comparable only within same process. GPU-only, packed, other matrix layouts and unscanned regions are not covered.\n";
 out.close();std::wcout<<L"Done. Send "<<filename<<L"\n";return 0;
}
