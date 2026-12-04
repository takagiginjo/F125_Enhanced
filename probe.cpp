#include <reshade.hpp>
#include <windows.h>
#include <cstdio>
#include <mutex>
#include <unordered_map>
#include <cstdint>
#include <filesystem>
#include <string>
#include <algorithm>
using namespace reshade::api;
static_assert(RESHADE_API_VERSION == 20, "Build with ReShade 6.8.0 SDK");
struct shaders { uint64_t ps=0, cs=0; };
struct stats { std::string family; uint64_t draws=0,indexed=0,dispatches=0,indirect=0; };
static std::mutex lock;
static std::unordered_map<uint64_t,shaders> pipelines;
static std::unordered_map<command_list*,shaders> bound;
static std::unordered_map<uint64_t,stats> counters;
static uint64_t presents=0;
static uint64_t hash(const void *p,size_t n){uint64_t h=14695981039346656037ull;auto b=static_cast<const unsigned char*>(p);while(n--){h^=*b++;h*=1099511628211ull;}return h;}
static std::string classify(const void *p,size_t n){
 std::string s(static_cast<const char*>(p),n);
 for(char &c:s){if(c>='A'&&c<='Z')c+=32;if(c=='\\')c='/';}
 if(s.find("/cas/")!=std::string::npos||s.find("contrastadaptivesharpen")!=std::string::npos||s.find("ffx_cas")!=std::string::npos)return "CAS";
 if(s.find("motionblur")!=std::string::npos||s.find("motion_blur")!=std::string::npos||s.find("motion blur")!=std::string::npos)return "MB";
 return "other";
}
static void on_pipeline(device *dev,pipeline_layout,uint32_t count,const pipeline_subobject *subs,pipeline p){
 if(dev->get_api()!=device_api::d3d12)return;
 shaders sh;
 std::lock_guard<std::mutex> g(lock);
 for(uint32_t i=0;i<count;++i){const auto &s=subs[i];
 if(s.type!=pipeline_subobject_type::pixel_shader&&s.type!=pipeline_subobject_type::compute_shader)continue;
 if(!s.data||!s.count)continue;
 const auto &d=*static_cast<const shader_desc*>(s.data);if(!d.code||!d.code_size)continue;
 auto h=hash(d.code,d.code_size);
 if(s.type==pipeline_subobject_type::pixel_shader)sh.ps=h;else sh.cs=h;
 if(counters.find(h)==counters.end())counters.emplace(h,stats{classify(d.code,d.code_size)});
 }
 if(sh.ps||sh.cs)pipelines[p.handle]=sh;
}
static void on_destroy_pipeline(device *dev,pipeline p){if(dev->get_api()!=device_api::d3d12)return;std::lock_guard<std::mutex> g(lock);pipelines.erase(p.handle);}
static void on_bind(command_list *cl,pipeline_stage stages,pipeline p){
 if(cl->get_device()->get_api()!=device_api::d3d12)return;
 std::lock_guard<std::mutex> g(lock);auto it=pipelines.find(p.handle);shaders sh=it==pipelines.end()?shaders{}:it->second;
 auto &b=bound[cl];auto mask=static_cast<uint32_t>(stages);
 if(mask&static_cast<uint32_t>(pipeline_stage::pixel_shader))b.ps=sh.ps;
 if(mask&static_cast<uint32_t>(pipeline_stage::compute_shader))b.cs=sh.cs;
}
static void on_reset(command_list *cl){std::lock_guard<std::mutex> g(lock);bound.erase(cl);}
static void count_call(command_list *cl,bool compute,int kind,uint32_t n=1){
 std::lock_guard<std::mutex> g(lock);auto b=bound.find(cl);if(b==bound.end())return;
 uint64_t h=compute?b->second.cs:b->second.ps;if(!h)return;auto it=counters.find(h);if(it==counters.end())return;
 auto &s=it->second;switch(kind){case 0:s.draws+=n;break;case 1:s.indexed+=n;break;case 2:s.dispatches+=n;break;case 3:s.indirect+=n;break;}
}
static bool on_draw(command_list *cl,uint32_t,uint32_t,uint32_t,uint32_t){count_call(cl,false,0);return false;}
static bool on_indexed(command_list *cl,uint32_t,uint32_t,uint32_t,int32_t,uint32_t){count_call(cl,false,1);return false;}
static bool on_dispatch(command_list *cl,uint32_t,uint32_t,uint32_t){count_call(cl,true,2);return false;}
static bool on_indirect(command_list *cl,indirect_command type,resource,uint64_t,uint32_t n,uint32_t){
 if(type==indirect_command::dispatch)count_call(cl,true,3,n);
 else if(type==indirect_command::draw||type==indirect_command::draw_indexed)count_call(cl,false,3,n);
 return false;
}
static void snapshot(){
 FILE *f=nullptr;if(fopen_s(&f,"F1GraphicsProbe/execution.tsv","w")!=0)return;
 fprintf(f,"hash\tfamily\tdraw\tindexed\tdispatch\tindirect_requested\n");
 for(const auto &kv:counters){const auto &s=kv.second;if(s.family=="other"&&!s.draws&&!s.indexed&&!s.dispatches&&!s.indirect)continue;
 fprintf(f,"%016llx\t%s\t%llu\t%llu\t%llu\t%llu\n",(unsigned long long)kv.first,s.family.c_str(),(unsigned long long)s.draws,(unsigned long long)s.indexed,(unsigned long long)s.dispatches,(unsigned long long)s.indirect);}
 fclose(f);
}
static void on_present(command_queue *q,swapchain *,const rect *,const rect *,uint32_t,const rect *){if(q->get_device()->get_api()!=device_api::d3d12)return;std::lock_guard<std::mutex> g(lock);if(++presents%120==0)snapshot();}
extern "C" __declspec(dllexport) const char *NAME="F1 25 Graphics Probe v0.2";
extern "C" __declspec(dllexport) const char *DESCRIPTION="Read-only CAS and motion blur command recording inventory";
extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon,HMODULE runtime){
 if(!reshade::register_addon(addon,runtime))return false;
 std::error_code ec;std::filesystem::create_directories("F1GraphicsProbe",ec);if(ec){reshade::unregister_addon(addon,runtime);return false;}
 reshade::register_event<reshade::addon_event::init_pipeline>(on_pipeline);
 reshade::register_event<reshade::addon_event::destroy_pipeline>(on_destroy_pipeline);
 reshade::register_event<reshade::addon_event::bind_pipeline>(on_bind);
 reshade::register_event<reshade::addon_event::reset_command_list>(on_reset);
 reshade::register_event<reshade::addon_event::destroy_command_list>(on_reset);
 reshade::register_event<reshade::addon_event::draw>(on_draw);
 reshade::register_event<reshade::addon_event::draw_indexed>(on_indexed);
 reshade::register_event<reshade::addon_event::dispatch>(on_dispatch);
 reshade::register_event<reshade::addon_event::draw_or_dispatch_indirect>(on_indirect);
 reshade::register_event<reshade::addon_event::present>(on_present);
 return true;
}
extern "C" __declspec(dllexport) void AddonUninit(HMODULE addon,HMODULE runtime){
 reshade::unregister_event<reshade::addon_event::present>(on_present);
 reshade::unregister_event<reshade::addon_event::draw_or_dispatch_indirect>(on_indirect);
 reshade::unregister_event<reshade::addon_event::dispatch>(on_dispatch);
 reshade::unregister_event<reshade::addon_event::draw_indexed>(on_indexed);
 reshade::unregister_event<reshade::addon_event::draw>(on_draw);
 reshade::unregister_event<reshade::addon_event::destroy_command_list>(on_reset);
 reshade::unregister_event<reshade::addon_event::reset_command_list>(on_reset);
 reshade::unregister_event<reshade::addon_event::bind_pipeline>(on_bind);
 reshade::unregister_event<reshade::addon_event::destroy_pipeline>(on_destroy_pipeline);
 reshade::unregister_event<reshade::addon_event::init_pipeline>(on_pipeline);
 {std::lock_guard<std::mutex> g(lock);snapshot();bound.clear();pipelines.clear();counters.clear();presents=0;}
 reshade::unregister_addon(addon,runtime);
}
