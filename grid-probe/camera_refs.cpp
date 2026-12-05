// GRID camera configuration references: on-disk, read-only PE inspection.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>
#include <iomanip>
namespace {
struct Handle{HANDLE h=nullptr;~Handle(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);}};
struct View{const unsigned char* p=nullptr;~View(){if(p)UnmapViewOfFile(p);}};
struct Section{std::string name;uint32_t rva,off,size,flags;};
template<class T>bool read(const unsigned char* p,uint64_t n,uint64_t at,T& v){if(at>n||sizeof(T)>n-at)return false;memcpy(&v,p+at,sizeof(T));return true;}
bool parse(const unsigned char* p,uint64_t n,std::vector<Section>& sections){
 IMAGE_DOS_HEADER d{};if(!read(p,n,0,d)||d.e_magic!=IMAGE_DOS_SIGNATURE||d.e_lfanew<0)return false;
 IMAGE_NT_HEADERS64 h{};if(!read(p,n,d.e_lfanew,h)||h.Signature!=IMAGE_NT_SIGNATURE||h.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||h.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||h.FileHeader.NumberOfSections>96)return false;
 uint64_t start=uint64_t(d.e_lfanew)+4+sizeof(IMAGE_FILE_HEADER)+h.FileHeader.SizeOfOptionalHeader;
 for(unsigned i=0;i<h.FileHeader.NumberOfSections;++i){
  IMAGE_SECTION_HEADER s{};if(!read(p,n,start+i*sizeof(s),s))return false;
  if(s.PointerToRawData>n||s.SizeOfRawData>n-s.PointerToRawData)return false;
  char name[9]{};memcpy(name,s.Name,8);sections.push_back({name,s.VirtualAddress,s.PointerToRawData,s.SizeOfRawData,s.Characteristics});
 }return true;
}
bool printable(unsigned char c){return c>=32&&c<=126;}
std::string lower(std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;}
int classify(const std::string& raw){
 auto s=lower(raw);
 if(s.find("ai.force_teammate_id")!=std::string::npos)return 1;
 bool cam=s.find("camera")!=std::string::npos||s.find("cockpit")!=std::string::npos||s.find("driverhead")!=std::string::npos||s.find("driver_head")!=std::string::npos||s.find("chase")!=std::string::npos;
 bool fov=s.find("fov")!=std::string::npos||s.find("fieldofview")!=std::string::npos||s.find("field_of_view")!=std::string::npos||s.find("field of view")!=std::string::npos;
 if(cam&&fov)return 2;
 if(fov)return 3;
 if(cam&&(s.find("far")!=std::string::npos||s.find("near")!=std::string::npos||s.find("chase")!=std::string::npos||s.find("driverhead")!=std::string::npos||s.find("driver_head")!=std::string::npos))return 4;
 return 0;
}
struct Hit{uint32_t rva;std::string text;int kind;};
bool self_test(){return classify("camera.chase_fov")==2&&classify("ai.force_teammate_id")==1&&classify("DriverHeadCamera")==4&&classify("whatever")==0;}
}
int wmain(int argc,wchar_t** argv){
 if(argc>1&&std::wstring(argv[1])==L"--self-test"){bool ok=self_test();std::cout<<(ok?"Reference matcher tests passed\n":"Reference matcher tests failed\n");return ok?0:1;}
 if(argc!=2){std::cerr<<"Usage: GRIDCameraRefs.exe <path to GridLegends.exe>\n";return 1;}
 std::filesystem::path path=argv[1];if(lower(path.filename().string())!="gridlegends.exe"){std::cerr<<"Select GridLegends.exe.\n";return 1;}
 Handle file{CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)};
 if(file.h==INVALID_HANDLE_VALUE){std::cerr<<"Cannot open file read-only.\n";return 2;}
 LARGE_INTEGER size{};if(!GetFileSizeEx(file.h,&size)||size.QuadPart<=0||size.QuadPart>1024ll*1024*1024)return 3;
 Handle mapping{CreateFileMappingW(file.h,nullptr,PAGE_READONLY,0,0,nullptr)};if(!mapping.h)return 4;
 View view{static_cast<const unsigned char*>(MapViewOfFile(mapping.h,FILE_MAP_READ,0,0,0))};if(!view.p)return 5;
 std::vector<Section> sections;if(!parse(view.p,size.QuadPart,sections)){std::cerr<<"Not a supported x64 PE.\n";return 6;}
 SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
 std::ofstream out("GRIDCameraRefs.tsv");if(!out)return 7;
 out<<"record\tsection\trva\ttarget_rva\tkind\ttext\n";
 std::map<uint32_t,Hit> hits;std::array<size_t,5> counts{};
 constexpr uint64_t data_cap=128ull*1024*1024, code_cap=192ull*1024*1024;
 uint64_t data_read=0,code_read=0,refs=0;
 auto add=[&](const Section& s,size_t off,std::string str){
  int k=classify(str);if(!k||counts[k]>=256||off>UINT32_MAX-s.rva)return;
  uint32_t rva=s.rva+uint32_t(off);if(!hits.emplace(rva,Hit{rva,str,k}).second)return;
  ++counts[k];out<<"string\t"<<s.name<<"\t0x"<<std::hex<<rva<<"\t-\t"<<std::dec<<k<<'\t'<<str<<'\n';
 };
 // Only ordinary readable non-executable PE data. No unpacking, decryption,
 // process attachment, protected memory or executable modifications.
 for(auto&s:sections){
  out<<"# section="<<s.name<<" raw_bytes="<<s.size<<" flags=0x"<<std::hex<<s.flags<<std::dec<<'\n';
  if(!(s.flags&IMAGE_SCN_MEM_READ)||(s.flags&IMAGE_SCN_MEM_EXECUTE)||!s.size||data_read>=data_cap)continue;
  size_t n=size_t(std::min<uint64_t>(s.size,data_cap-data_read));auto p=view.p+s.off;
  for(size_t i=0;i<n;){
   if(!printable(p[i])){++i;continue;}
   size_t j=i;while(j<n&&printable(p[j]))++j;
   if(j-i>=4&&j-i<=256&&j<n&&p[j]==0)add(s,i,std::string(reinterpret_cast<const char*>(p+i),j-i));i=j<n?j+1:j;
  }
  for(size_t i=0;i+1<n;){
   if(!printable(p[i])||p[i+1]!=0){i+=2;continue;}
   size_t j=i;while(j+1<n&&printable(p[j])&&p[j+1]==0)j+=2;
   if(j-i>=8&&j-i<=512&&j+1<n&&p[j]==0&&p[j+1]==0){std::string str;for(size_t k=i;k<j;k+=2)str.push_back(char(p[k]));add(s,i,std::move(str));}
   i=j>i?j:i+2;
  }
  data_read+=n;out.flush();std::cout<<"Data scanned "<<data_read/(1024*1024)<<" MiB, "<<hits.size()<<" named candidates\n";
 }
 // Conservative x64 RIP-relative LEA/MOV byte signatures, not a full
 // disassembler. A matching address is an unverified code-reference lead.
 for(auto&s:sections){
  if(!(s.flags&IMAGE_SCN_MEM_EXECUTE)||!s.size||hits.empty()||code_read>=code_cap||refs>=4096)continue;
  size_t n=size_t(std::min<uint64_t>(s.size,code_cap-code_read));auto p=view.p+s.off;
  for(size_t i=0;i+7<=n&&refs<4096;++i){
   if((p[i]&0xf8)!=0x48||(p[i+1]!=0x8d&&p[i+1]!=0x8b)||(p[i+2]&0xc7)!=0x05)continue;
   int32_t delta;memcpy(&delta,p+i+3,4);
   int64_t target=int64_t(s.rva)+i+7+delta;if(target<0||target>UINT32_MAX)continue;
   auto h=hits.find(uint32_t(target));if(h==hits.end())continue;
   out<<"possible_xref\t"<<s.name<<"\t0x"<<std::hex<<uint64_t(s.rva)+i<<"\t0x"<<target<<std::dec<<'\t'<<h->second.kind<<'\t'<<h->second.text<<'\n';++refs;
  }
  code_read+=n;out.flush();std::cout<<"Code scanned "<<code_read/(1024*1024)<<" MiB, "<<refs<<" possible references\n";
 }
 out<<"# data_bytes="<<data_read<<" code_bytes="<<code_read<<" strings="<<hits.size()<<" possible_xrefs="<<refs<<"\n";
 out<<"# Ordinary disk PE only. No evidence of a reference does not rule out runtime registration, packed data or indirect references. No verified camera function or teammate ID. No writes.\n";
 out.close();std::cout<<"Done. Send GRIDCameraRefs.tsv\n";return 0;
}
