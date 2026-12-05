// GRID Chase Camera Watch v0.1: offline, read-only, no injection or hooks.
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
#include <map>
#include <sstream>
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

constexpr SIZE_T allocation_window=2*1024*1024;
constexpr size_t max_allocations=3;
struct Seed{DWORD pid=0;std::map<uintptr_t,size_t> counts;};
bool load_seed(const std::filesystem::path& path,Seed& s){
 std::ifstream in(path);if(!in)return false;
 std::string line;if(!std::getline(in,line)||line.rfind("projection_address\tallocation_base\tallocation_offset\t",0)!=0)return false;
 size_t rows=0;
 while(std::getline(in,line)&&rows<8192){
  if(line.rfind("# pid=",0)==0){try{s.pid=std::stoul(line.substr(6));}catch(...){return false;}break;}
  if(line.empty()||line[0]=='#')continue;
  std::istringstream row(line);std::string address,base,offset;
  if(!std::getline(row,address,'\t')||!std::getline(row,base,'\t')||!std::getline(row,offset,'\t'))continue;
  try{auto a=std::stoull(address,nullptr,16),b=std::stoull(base,nullptr,16),o=std::stoull(offset,nullptr,16);
   if(b&&o<allocation_window-416&&a>=b&&a-b==o)++s.counts[uintptr_t(b)];
  }catch(...){continue;}++rows;
 }
 return s.pid!=0&&!s.counts.empty();
}
bool main_view(const float* p,int orientation){
 return orientation==0&&std::abs(std::abs(p[5]/p[0])-16.f/9.f)<0.01f&&std::abs(p[10])<.001f&&
 std::abs(p[11]+1.f)<.001f&&(std::abs(p[14]-.2f)<.001f||std::abs(p[14]-.02f)<.001f||std::abs(p[14]-.05f)<.001f||std::abs(p[14]-.11f)<.001f);
}
bool self_test(){
 float p[16]={1.1917536f,0,0,0,0,2.118673f,0,0,0,0,0,-1,0,0,.2f,0};
 std::array<unsigned char,416> data{};memcpy(data.data(),p,64);memcpy(data.data()+64,p,64);
 float a[16],b[16],pos[4];int l=-1;
 return candidate(data.data(),a,b,pos,l)&&main_view(b,l)&&!main_view(b,1);
}
}
int wmain(int argc,wchar_t** argv){
 if(argc>1&&std::wstring(argv[1])==L"--self-test"){bool ok=self_test();std::cout<<(ok?"Chase matcher tests passed\n":"Chase matcher tests failed\n");return ok?0:1;}
 auto ids=processes();if(ids.size()!=1){std::cerr<<"Start exactly one offline GRID Legends process first.\n";return 1;}
 DWORD pid=ids[0];Handle proc{OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,pid)};
 if(!proc.h){std::cerr<<"Read-only access refused. No bypass attempted.\n";return 2;}
 wchar_t exe[32768]{};DWORD n=32768;
 if(!QueryFullProcessImageNameW(proc.h,0,exe,&n)||!grid_name(std::filesystem::path(exe).filename().wstring()))return 3;
 SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
 Seed seed;std::filesystem::path selected;
 if(argc>1){
  selected=argv[1];if(!load_seed(selected,seed)||seed.pid!=pid){std::cerr<<"Seed missing or from another game PID. Run GRIDCameraRuntimeProbe.exe far once in this session.\n";return 4;}
 }else{
  std::error_code ec;std::filesystem::file_time_type latest{};
  for(std::filesystem::directory_iterator it(".",ec),end;!ec&&it!=end;it.increment(ec)){
   if(!it->is_regular_file(ec))continue;
   auto p=it->path();auto name=p.filename().wstring();
   if(name.rfind(L"GRIDCameraRuntime_",0)!=0||p.extension()!=L".tsv")continue;
   Seed test;if(!load_seed(p,test)||test.pid!=pid)continue;
   auto stamp=it->last_write_time(ec);if(ec)break;
   if(selected.empty()||stamp>latest){selected=p;seed=std::move(test);latest=stamp;}
  }
  if(selected.empty()){std::cerr<<"No matching seed TSV in this directory. Run GRIDCameraRuntimeProbe.exe far once, or pass the path to a current-PID capture.\n";return 4;}
 }
 std::vector<std::pair<uintptr_t,size_t>> ranked(seed.counts.begin(),seed.counts.end());
 std::sort(ranked.begin(),ranked.end(),[](auto a,auto b){return a.second!=b.second?a.second>b.second:a.first<b.first;});
 std::vector<uintptr_t> bases;
 for(auto v:ranked){
  MEMORY_BASIC_INFORMATION m{};
  if(VirtualQueryEx(proc.h,reinterpret_cast<void*>(v.first),&m,sizeof m)&&reinterpret_cast<uintptr_t>(m.AllocationBase)==v.first){
   bases.push_back(v.first);if(bases.size()>=max_allocations)break;
  }
 }
 if(bases.empty()){std::cerr<<"Seed allocations no longer exist. Generate one new far capture.\n";return 5;}
 SYSTEMTIME t{};GetLocalTime(&t);wchar_t filename[160]{};
 swprintf_s(filename,L"GRIDChaseWatch_%04u%02u%02u_%02u%02u%02u_%lu.tsv",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,pid);
 std::ofstream out{std::filesystem::path(filename)};if(!out)return 6;
 out<<"stage\tsample\telapsed_ms\taddress\tallocation_base\toffset\thfov\tvfov\tnear_clip\tjitter_x\tjitter_y\tposition_x_candidate\tposition_y_candidate\tposition_z_candidate\n";
 out<<"# pid="<<pid<<" allocations="<<bases.size()<<" bytes_per_snapshot_max="<<bases.size()*allocation_window<<"\n";out.flush();
 std::wcout<<L"Using seed "<<selected.wstring()<<L"\n";
 std::cout<<"Return to GRID. F6 captures the next view; F7 exits. Press F6 in FAR chase, NEAR chase, FAR chase again, then COCKPIT. Hold each view for about two seconds. No writes or debugger.\n"<<std::flush;
 std::vector<unsigned char> buf(allocation_window);
 const char* stages[]={"far","near","far_repeat","cockpit"};
 const auto started=std::chrono::steady_clock::now();
 auto snapshot=[&](const char* stage,int sample){
  uint64_t bytes=0,failed=0,hits=0,chase=0;
  for(uintptr_t base:bases){
   uintptr_t addr=base,end=base+allocation_window;
   while(addr<end){
    MEMORY_BASIC_INFORMATION m{};if(!VirtualQueryEx(proc.h,reinterpret_cast<void*>(addr),&m,sizeof m))break;
    auto region=reinterpret_cast<uintptr_t>(m.BaseAddress);
    if(reinterpret_cast<uintptr_t>(m.AllocationBase)!=base||!m.RegionSize||region>UINTPTR_MAX-m.RegionSize||region+m.RegionSize<=addr)break;
    uintptr_t next=std::min<uintptr_t>(end,region+m.RegionSize);
    SIZE_T size=next-addr,got=0;
    if(m.State==MEM_COMMIT&&readable(m.Protect)&&(m.Type==MEM_PRIVATE||m.Type==MEM_MAPPED)&&size>=416){
     if(ReadProcessMemory(proc.h,reinterpret_cast<void*>(addr),buf.data(),size,&got)&&got>=416){
      bytes+=got;
      for(size_t i=(16-addr%16)%16;i+416<=got&&hits<8192;i+=16){
       // Fast reject before matrix validation. These row-major reverse-Z
       // planes and 16:9 ratios were measured in actual user captures.
       float clip=readf(buf.data()+i,120);
       if(!(std::abs(clip-.2f)<.001f||std::abs(clip-.02f)<.001f||std::abs(clip-.05f)<.001f||std::abs(clip-.11f)<.001f))continue;
       float a[16],b[16],pos[4];int l=-1;
       if(!candidate(buf.data()+i,a,b,pos,l)||!main_view(b,l))continue;
       auto at=addr+i;float x=std::abs(b[0]),y=std::abs(b[5]);
       out<<stage<<'\t'<<sample<<'\t'<<std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count()<<"\t0x"<<std::hex<<at<<"\t0x"<<base<<"\t0x"<<at-base<<std::dec<<'\t'<<std::setprecision(9)
       <<2.f*std::atan(1.f/x)*57.295779513f<<'\t'<<2.f*std::atan(1.f/y)*57.295779513f<<'\t'<<b[14]<<'\t'<<a[8]<<'\t'<<a[9]<<'\t'<<pos[0]<<'\t'<<pos[1]<<'\t'<<pos[2]<<'\n';
       ++hits;if(std::abs(b[14]-.2f)<.001f)++chase;
      }
     }else ++failed;
    }
    addr=next;
   }
  }
  out<<"# stage="<<stage<<" sample="<<sample<<" bytes="<<bytes<<" failed_reads="<<failed<<" main_view_candidates="<<hits<<" chase_candidates="<<chase<<'\n';out.flush();
  std::cout<<stage<<" sample "<<sample<<": "<<hits<<" candidates, "<<chase<<" chase (saved)\n"<<std::flush;
 };
 bool f6=false;int step=0;
 while(step<4&&std::chrono::steady_clock::now()-started<std::chrono::minutes(10)){
  DWORD exit_code=0;if(!GetExitCodeProcess(proc.h,&exit_code)||exit_code!=STILL_ACTIVE)break;
  if(GetAsyncKeyState(VK_F7)&0x8000)break;
  DWORD foreground=0;GetWindowThreadProcessId(GetForegroundWindow(),&foreground);
  bool down=(GetAsyncKeyState(VK_F6)&0x8000)!=0;
  if(down&&!f6&&foreground==pid){
   for(int sample=0;sample<3;++sample){snapshot(stages[step],sample);if(sample<2)Sleep(250);}
   ++step;if(step<4)std::cout<<"Next: "<<stages[step]<<" then F6.\n"<<std::flush;
  }
  f6=down;Sleep(30);
 }
 out<<"# completed_stages="<<step<<" ; projection copies only, not a verified native FOV owner. No modifications.\n";out.flush();
 std::wcout<<L"Send "<<filename<<L"\n";return 0;
}
