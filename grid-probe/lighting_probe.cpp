#include <reshade.hpp>
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <array>
#include <cmath>
#include <cstring>
using namespace reshade::api;
static_assert(RESHADE_API_VERSION == 20, "ReShade 6.8.0 required");
namespace {
struct entry { std::string stage, tags; uint64_t draws=0, dispatches=0, indirect=0; size_t bytes=0; bool dumped=false; };
struct shaders { uint64_t ps=0,cs=0; };
std::mutex guard;
std::unordered_map<uint64_t,entry> entries;
std::unordered_map<uint64_t,shaders> pipelines;
std::unordered_map<command_list*,shaders> bound;
std::filesystem::path folder;
uint64_t frames=0, saved_bytes=0;
uint64_t budget=512ull*1024*1024;
constexpr size_t max_shaders=32768;
FILE *trace=nullptr;
uint64_t trace_until=0, trace_lines=0;
bool f8_down=false;
bool capture_all=false;
bool f9_down=false;
uint64_t camera_until=0,camera_samples=0;
FILE* camera_file=nullptr;
struct map_record {const void* data=nullptr;uint64_t bytes=0;};
std::unordered_map<uint64_t,map_record> camera_maps;
// Capture only exact-sized reflected scene-buffer uploads. No arbitrary
// process reads, no GPU mapping initiated by us and no writes.
void camera_sample(const void* data,uint64_t bytes,const char* source){
 if(!camera_file||frames>=camera_until||camera_samples>=2048||!data||
    (bytes!=10528&&bytes!=10752))return;
 const auto* b=static_cast<const unsigned char*>(data);
 float proj[16],plain[16],position[4];
 memcpy(proj,b+576,sizeof proj);memcpy(plain,b+640,sizeof plain);memcpy(position,b+976,sizeof position);
 for(float v:plain)if(!std::isfinite(v))return;
 for(float v:position)if(!std::isfinite(v))return;
 float x=std::abs(plain[0]),y=std::abs(plain[5]);
 // Perspective matrix candidate, in either row/column order; reject
 // orthographic matrices and impossible FOV/aspect values.
 if(x<0.2f||x>12.f||y<0.2f||y>12.f||y/x<0.5f||y/x>4.f||
    std::abs(plain[15])>0.001f||
    (std::abs(std::abs(plain[11])-1.f)>0.01f&&std::abs(std::abs(plain[14])-1.f)>0.01f))return;
 fprintf(camera_file,"%llu\t%s\t%llu\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f",
  (unsigned long long)frames,source,(unsigned long long)bytes,2.f*std::atan(1.f/x)*57.2957795f,
  2.f*std::atan(1.f/y)*57.2957795f,y/x,position[0],position[1],position[2]);
 for(float v:proj)fprintf(camera_file,"\t%.8g",v);
 for(float v:plain)fprintf(camera_file,"\t%.8g",v);
 fputc('\n',camera_file);++camera_samples;
}
void camera_map(device* d,resource r,uint64_t offset,uint64_t size,map_access,void** data){
 if(d->get_api()!=device_api::d3d12||!data||!*data)return;
 if(size!=10528&&size!=10752)return;
 std::lock_guard<std::mutex> g(guard);
 if(camera_maps.size()<256)camera_maps[r.handle]={*data,size};
}
void camera_unmap(device* d,resource r){
 if(d->get_api()!=device_api::d3d12)return;
 std::lock_guard<std::mutex> g(guard);auto i=camera_maps.find(r.handle);
 if(i==camera_maps.end())return;camera_sample(i->second.data,i->second.bytes,"unmap");camera_maps.erase(i);
}
bool camera_update(device* d,const void* data,resource,uint64_t,uint64_t size){
 if(d->get_api()!=device_api::d3d12|| (size!=10528&&size!=10752))return false;
 std::lock_guard<std::mutex> g(guard);camera_sample(data,size,"update");return false;
}
void camera_destroy(device*,resource r){std::lock_guard<std::mutex> g(guard);camera_maps.erase(r.handle);}

uint64_t hash(const void *p,size_t n) {
    uint64_t h=14695981039346656037ull;
    auto b=static_cast<const unsigned char*>(p);
    while(n--) {h^=*b++;h*=1099511628211ull;} return h;
}
std::string classify(const void *p,size_t n) {
    std::string s(static_cast<const char*>(p),n),out;
    for(char &c:s) {if(c>='A'&&c<='Z')c+=32;if(c=='\\')c='/';}
    const std::pair<const char*,const char*> terms[]={
        {"motionblur","motion_blur"},{"motion_blur","motion_blur"},{"motionvector","velocity"},{"motion_vector","velocity"},{"velocity","velocity"},{"sharpen","sharpening"},{"ffx_cas","sharpening"},{"temporal","temporal"},{"taa","temporal"},{"depth_of_field","dof"},{"depthoffield","dof"},{"bokeh","dof"},{"colorgrading","color_grade"},{"colourgrading","color_grade"},{"color_grading","color_grade"},{"colour_grading","color_grade"},{"whitebalance","white_balance"},{"white_balance","white_balance"},{"lut","lut"},{"temperature","temperature"},{"bloom","bloom"},{"glare","glare"},{"lensflare","lens_flare"},{"lens_flare","lens_flare"},
        {"tonemap","tone_map"},{"tone_map","tone_map"},{"exposure","exposure"},{"luminance","luminance"},
        {"volumetric","volumetric"},{"fog","fog"},{"ambientocclusion","ao"},{"ambient_occlusion","ao"},
        {"ssao","ao"},{"gtao","ao"},{"hbao","ao"},{"screen_space_reflection","ssr"},{"screenspacereflection","ssr"},
        {"ssr","ssr"},{"reflection","reflection"},{"lighting","lighting"},{"lightshaft","light_shafts"},
        {"light_shaft","light_shafts"},{"godray","light_shafts"},{"specular","specular"},{"shadow","shadow"},
        {"hdr","hdr"},{"rain","rain"},{"wetness","wetness"},{"filmgrain","film_grain"},{"film_grain","film_grain"}
    };
    std::unordered_set<std::string> seen;
    for(auto &t:terms) if(s.find(t.first)!=std::string::npos && seen.insert(t.second).second) {
        if(!out.empty())out+=",";out+=t.second;
    }
    return out;
}
void dump(uint64_t h,entry &e,const shader_desc &d) {
    if(e.dumped || (!capture_all && e.tags.empty()) || d.code_size>budget-saved_bytes) return;
    char name[64];snprintf(name,sizeof(name),"%s_%016llx.bin",e.stage.c_str(),(unsigned long long)h);
    FILE *f=nullptr;
    if(_wfopen_s(&f,(folder/L"shaders"/name).c_str(),L"wb") || !f)return;
    size_t n=fwrite(d.code,1,d.code_size,f);fclose(f);
    if(n==d.code_size){e.dumped=true;saved_bytes+=n;}
    else {std::error_code ec;std::filesystem::remove(folder/L"shaders"/name,ec);}
}
void on_pipeline(device *dev,pipeline_layout,uint32_t count,const pipeline_subobject *subs,pipeline p) {
    if(dev->get_api()!=device_api::d3d12)return;
    std::lock_guard<std::mutex> g(guard);
    shaders sh;
    for(uint32_t i=0;i<count;++i){
        const auto &s=subs[i];
        bool ps=s.type==pipeline_subobject_type::pixel_shader,cs=s.type==pipeline_subobject_type::compute_shader,vs=s.type==pipeline_subobject_type::vertex_shader;
        if((!ps&&!cs&&!vs)||!s.data||s.count!=1)continue;
        const auto &d=*static_cast<const shader_desc*>(s.data);
        if(!d.code||!d.code_size)continue;
        auto h=hash(d.code,d.code_size);
        auto it=entries.find(h);
        if(it==entries.end()){
            if(entries.size()>=max_shaders)continue;
            it=entries.emplace(h,entry{ps?"PS":cs?"CS":"VS",classify(d.code,d.code_size),0,0,0,d.code_size,false}).first;
        }
        dump(h,it->second,d);
        if(ps)sh.ps=h;else if(cs)sh.cs=h;
    }
    if(sh.ps||sh.cs)pipelines[p.handle]=sh;
}
void on_destroy(device*,pipeline p){std::lock_guard<std::mutex>g(guard);pipelines.erase(p.handle);}
void on_bind(command_list *cl,pipeline_stage stages,pipeline p){
    if(cl->get_device()->get_api()!=device_api::d3d12)return;
    std::lock_guard<std::mutex>g(guard);
    auto it=pipelines.find(p.handle);shaders sh=it==pipelines.end()?shaders{}:it->second;
    auto &b=bound[cl];auto mask=static_cast<uint32_t>(stages);
    if(mask&static_cast<uint32_t>(pipeline_stage::pixel_shader))b.ps=sh.ps;
    if(mask&static_cast<uint32_t>(pipeline_stage::compute_shader))b.cs=sh.cs;
}
void on_reset(command_list *cl){std::lock_guard<std::mutex>g(guard);bound.erase(cl);}
void record(command_list *cl,bool cs,int kind,uint32_t n=1){
    std::lock_guard<std::mutex>g(guard);
    auto b=bound.find(cl);if(b==bound.end())return;
    auto i=entries.find(cs?b->second.cs:b->second.ps);if(i==entries.end())return;
    if(kind==0)i->second.draws+=n;else if(kind==1)i->second.dispatches+=n;else i->second.indirect+=n;
    if(trace && frames<trace_until && trace_lines<100000){
        fprintf(trace,"%llu\t%p\t%s\t%d\t%016llx\t%u\n",(unsigned long long)frames,(void*)cl,cs?"CS":"PS",kind,(unsigned long long)i->first,n);
        ++trace_lines;
    }
}
bool on_draw(command_list *cl,uint32_t,uint32_t,uint32_t,uint32_t){record(cl,false,0);return false;}
bool on_indexed(command_list *cl,uint32_t,uint32_t,uint32_t,int32_t,uint32_t){record(cl,false,0);return false;}
bool on_dispatch(command_list *cl,uint32_t,uint32_t,uint32_t){record(cl,true,1);return false;}
bool on_indirect(command_list *cl,indirect_command t,resource,uint64_t,uint32_t n,uint32_t){
    if(t==indirect_command::dispatch)record(cl,true,2,n);
    else if(t==indirect_command::draw||t==indirect_command::draw_indexed)record(cl,false,2,n);
    return false;
}
void snapshot(){
    FILE *f=nullptr;if(_wfopen_s(&f,(folder/L"inventory.tsv").c_str(),L"w")||!f)return;
    fprintf(f,"hash\tstage\ttags\tbytes\tdumped\tdraws\tdispatches\tindirect_requested\n");
    for(auto &kv:entries){auto &e=kv.second;fprintf(f,"%016llx\t%s\t%s\t%zu\t%d\t%llu\t%llu\t%llu\n",(unsigned long long)kv.first,e.stage.c_str(),e.tags.c_str(),e.bytes,e.dumped?1:0,(unsigned long long)e.draws,(unsigned long long)e.dispatches,(unsigned long long)e.indirect);}
    fclose(f);
}
void on_present(command_queue *q,swapchain*,const rect*,const rect*,uint32_t,const rect*){
    if(q->get_device()->get_api()!=device_api::d3d12)return;
    std::lock_guard<std::mutex>g(guard);++frames;
    bool down=(GetAsyncKeyState(VK_F8)&0x8000)!=0;
    if(down&&!f8_down){
        if(trace)fclose(trace);
        trace=nullptr;
        auto name=std::wstring(L"draw_trace_")+std::to_wstring(frames)+L".tsv";
        if(!_wfopen_s(&trace,(folder/name).c_str(),L"w")&&trace){
            fprintf(trace,"present_index\tcommand_list\tstage\tkind\thash\trequested_count\n");
            trace_until=frames+120;trace_lines=0;
        }
        snapshot();
    }
    f8_down=down;
    bool cam=(GetAsyncKeyState(VK_F9)&0x8000)!=0;
    if(cam&&!f9_down){
        if(camera_file)fclose(camera_file);camera_file=nullptr;
        auto name=std::wstring(L"camera_candidates_")+std::to_wstring(frames)+L".tsv";
        if(!_wfopen_s(&camera_file,(folder/name).c_str(),L"w")&&camera_file){
            fprintf(camera_file,"frame\tsource\tbytes\thfov_deg\tvfov_deg\taspect\tcamera_x\tcamera_y\tcamera_z");
            for(int j=0;j<16;j++)fprintf(camera_file,"\tprojection_%d",j);
            for(int j=0;j<16;j++)fprintf(camera_file,"\tprojection_nj_%d",j);
            fputc('\n',camera_file);camera_until=frames+120;camera_samples=0;
        }
    }
    f9_down=cam;
    if(camera_file&&(frames>=camera_until||camera_samples>=2048)){fclose(camera_file);camera_file=nullptr;}
    if(trace&&(frames>=trace_until||trace_lines>=100000)){fclose(trace);trace=nullptr;snapshot();}
    if(frames%300==0)snapshot();
}
}
extern "C" __declspec(dllexport) const char *NAME="GRID Legends Camera and Shader Probe v0.2";
extern "C" __declspec(dllexport) const char *DESCRIPTION="Read-only D3D12 lighting shader inventory and targeted capture";
extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon,HMODULE runtime){
    if(!reshade::register_addon(addon,runtime))return false;
    std::error_code ec;
    SYSTEMTIME tm{};GetLocalTime(&tm);
    wchar_t run[96];swprintf(run,96,L"run_%04u%02u%02u_%02u%02u%02u_%lu",(unsigned)tm.wYear,(unsigned)tm.wMonth,(unsigned)tm.wDay,(unsigned)tm.wHour,(unsigned)tm.wMinute,(unsigned)tm.wSecond,(unsigned long)GetCurrentProcessId());
    folder=std::filesystem::absolute(std::filesystem::path(L"GRIDLegendsProbe")/run,ec);
    if(!ec)std::filesystem::create_directories(folder/L"shaders",ec);
    if(ec){reshade::unregister_addon(addon,runtime);return false;}
    capture_all=GetPrivateProfileIntA("Capture","AllShaders",1,".\\GRIDLegendsProbe.ini")!=0;
    budget=uint64_t(std::clamp<unsigned>(GetPrivateProfileIntA("Capture","BudgetMiB",512,".\\GRIDLegendsProbe.ini"),64,2048))*1024*1024;
    reshade::register_event<reshade::addon_event::map_buffer_region>(camera_map);
    reshade::register_event<reshade::addon_event::unmap_buffer_region>(camera_unmap);
    reshade::register_event<reshade::addon_event::update_buffer_region>(camera_update);
    reshade::register_event<reshade::addon_event::destroy_resource>(camera_destroy);
    reshade::register_event<reshade::addon_event::init_pipeline>(on_pipeline);
    reshade::register_event<reshade::addon_event::destroy_pipeline>(on_destroy);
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
    reshade::unregister_event<reshade::addon_event::map_buffer_region>(camera_map);
    reshade::unregister_event<reshade::addon_event::unmap_buffer_region>(camera_unmap);
    reshade::unregister_event<reshade::addon_event::update_buffer_region>(camera_update);
    reshade::unregister_event<reshade::addon_event::destroy_resource>(camera_destroy);
    reshade::unregister_event<reshade::addon_event::present>(on_present);
    reshade::unregister_event<reshade::addon_event::draw_or_dispatch_indirect>(on_indirect);
    reshade::unregister_event<reshade::addon_event::dispatch>(on_dispatch);
    reshade::unregister_event<reshade::addon_event::draw_indexed>(on_indexed);
    reshade::unregister_event<reshade::addon_event::draw>(on_draw);
    reshade::unregister_event<reshade::addon_event::destroy_command_list>(on_reset);
    reshade::unregister_event<reshade::addon_event::reset_command_list>(on_reset);
    reshade::unregister_event<reshade::addon_event::bind_pipeline>(on_bind);
    reshade::unregister_event<reshade::addon_event::destroy_pipeline>(on_destroy);
    reshade::unregister_event<reshade::addon_event::init_pipeline>(on_pipeline);
    {std::lock_guard<std::mutex>g(guard);if(trace){fclose(trace);trace=nullptr;}if(camera_file){fclose(camera_file);camera_file=nullptr;}camera_maps.clear();snapshot();bound.clear();pipelines.clear();entries.clear();}
    reshade::unregister_addon(addon,runtime);
}
