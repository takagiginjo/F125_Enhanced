#include <reshade.hpp>
#include <windows.h>
#include <cstdio>
#include <mutex>
#include <unordered_set>
#include <cstdint>
#include <filesystem>
using namespace reshade::api;
static std::mutex lock;
static std::unordered_set<uint64_t> seen;
static FILE *out=nullptr;
static uint64_t hash(const void *p,size_t n){uint64_t h=14695981039346656037ull;auto b=static_cast<const unsigned char*>(p);while(n--){h^=*b++;h*=1099511628211ull;}return h;}
static void on_pipeline(device *dev,pipeline_layout layout,uint32_t count,const pipeline_subobject *subs,pipeline p){
 if(dev->get_api()!=device_api::d3d12)return;
 std::lock_guard<std::mutex> g(lock);if(!out)return;
 for(uint32_t i=0;i<count;++i){auto &s=subs[i];if(s.type!=pipeline_subobject_type::pixel_shader && s.type!=pipeline_subobject_type::compute_shader && s.type!=pipeline_subobject_type::vertex_shader)continue;
 if(!s.data||!s.count)continue;auto &d=*static_cast<const shader_desc*>(s.data);if(!d.code||!d.code_size)continue;
 auto h=hash(d.code,d.code_size);const char *stage=s.type==pipeline_subobject_type::pixel_shader?"PS":s.type==pipeline_subobject_type::compute_shader?"CS":"VS";
 fprintf(out,"pipeline=%llx layout=%llx stage=%s hash=%016llx bytes=%zu\n",(unsigned long long)p.handle,(unsigned long long)layout.handle,stage,(unsigned long long)h,d.code_size);
 if(seen.insert(h).second){char path[128];sprintf_s(path,"F1GraphicsProbe/%s_%016llx.bin",stage,(unsigned long long)h);FILE *f=nullptr;if(fopen_s(&f,path,"wb")==0){fwrite(d.code,1,d.code_size,f);fclose(f);}}
 }fflush(out);
}
extern "C" __declspec(dllexport) const char *NAME="F1 25 Graphics Probe";
extern "C" __declspec(dllexport) const char *DESCRIPTION="Read-only D3D12 shader inventory";
extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon,HMODULE runtime){if(!reshade::register_addon(addon,runtime))return false;std::error_code ec;std::filesystem::create_directories("F1GraphicsProbe",ec);fopen_s(&out,"F1GraphicsProbe/pipelines.log","w");if(!out){reshade::unregister_addon(addon,runtime);return false;}reshade::register_event<reshade::addon_event::init_pipeline>(on_pipeline);return true;}
extern "C" __declspec(dllexport) void AddonUninit(HMODULE addon,HMODULE runtime){reshade::unregister_event<reshade::addon_event::init_pipeline>(on_pipeline);reshade::unregister_addon(addon,runtime);std::lock_guard<std::mutex> g(lock);if(out){fclose(out);out=nullptr;}}
