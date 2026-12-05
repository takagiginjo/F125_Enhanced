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
        bool ps=s.type==pipeline_subobject_type::pixel_shader,cs=s.type==pipeline_subobject_type::compute_shader;
        if((!ps&&!cs)||!s.data||s.count!=1)continue;
        const auto &d=*static_cast<const shader_desc*>(s.data);
        if(!d.code||!d.code_size)continue;
        auto h=hash(d.code,d.code_size);
        auto it=entries.find(h);
        if(it==entries.end()){
            if(entries.size()>=max_shaders)continue;
            it=entries.emplace(h,entry{ps?"PS":"CS",classify(d.code,d.code_size),0,0,0,d.code_size,false}).first;
        }
        dump(h,it->second,d);
        if(ps)sh.ps=h;else sh.cs=h;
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
    if(trace&&(frames>=trace_until||trace_lines>=100000)){fclose(trace);trace=nullptr;snapshot();}
    if(frames%300==0)snapshot();
}
}
extern "C" __declspec(dllexport) const char *NAME="GRID Legends Shader and Lighting Probe v0.1";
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
    {std::lock_guard<std::mutex>g(guard);if(trace){fclose(trace);trace=nullptr;}snapshot();bound.clear();pipelines.clear();entries.clear();}
    reshade::unregister_addon(addon,runtime);
}
