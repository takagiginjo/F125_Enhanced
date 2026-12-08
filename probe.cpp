#define ImTextureID ImU64
#include <imgui.h>
#include <reshade.hpp>
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include "cas_resize.h"
#include "cas_copy.h"
#include "sharp_resize_10.h"
#include "sharp_resize_20.h"
#include "sharp_resize_30.h"
#include "sharp_resize_40.h"
#include "sharp_resize_50.h"
#include "sharp_resize_60.h"
#include "sharp_resize_70.h"
#include "sharp_resize_80.h"
#include "sharp_resize_90.h"
#include "sharp_resize_100.h"
#include "sharp_copy_10.h"
#include "sharp_copy_20.h"
#include "sharp_copy_30.h"
#include "sharp_copy_40.h"
#include "sharp_copy_50.h"
#include "sharp_copy_60.h"
#include "sharp_copy_70.h"
#include "sharp_copy_80.h"
#include "sharp_copy_90.h"
#include "sharp_copy_100.h"
#include <array>
#include <vector>
#include <atomic>
#include <cstdlib>
#include "native_shutter.hpp"
#include <cstring>
#include "lighting.hpp"
#include "fps_limiter.hpp"
#include "mb_0.h"
#include "mb_25.h"
#include "mb_50.h"
#include "mb_75.h"
#include "mb_100.h"
#include "mb_150.h"
#include "mb_200.h"
#include "mb_thin_0.h"
#include "mb_thin_25.h"
#include "mb_thin_50.h"
#include "mb_thin_75.h"
#include "mb_thin_100.h"
#include "mb_thin_150.h"
#include "mb_thin_200.h"
#include "mb_strong_0.h"
#include "mb_strong_25.h"
#include "mb_strong_50.h"
#include "mb_strong_75.h"
#include "mb_strong_100.h"
#include "mb_strong_150.h"
#include "mb_strong_200.h"
#include "mb_unfiltered_0.h"
#include "mb_unfiltered_25.h"
#include "mb_unfiltered_50.h"
#include "mb_unfiltered_75.h"
#include "mb_unfiltered_100.h"
#include "mb_unfiltered_150.h"
#include "mb_unfiltered_200.h"
#include "mb_car_0.h"
#include "mb_car_25.h"
#include "mb_car_50.h"
#include "mb_car_75.h"
#include "mb_car_100.h"
#include "mb_car_150.h"
#include "mb_car_200.h"
using namespace reshade::api;
static_assert(RESHADE_API_VERSION == 20, "Build with ReShade 6.8.0 SDK");
static std::mutex guard;
static FILE *logfile = nullptr;
static std::unordered_map<uint64_t,uint64_t> mb_pipelines;
static std::unordered_map<command_list*,uint64_t> mb_bound;
static std::unordered_set<uint64_t> mb_layouts;
static unsigned binding_lines=0;
// Read-only shader inventory; enabled at startup for this investigation.
static bool ca_probe=true;
struct ca_info { uint64_t ps=0,cs=0; };
static std::unordered_map<uint64_t,ca_info> ca_pipelines;
static std::unordered_map<command_list*,ca_info> ca_bound;
static std::unordered_set<uint64_t> ca_dumped,ca_used;
static size_t ca_bytes=0;
static constexpr size_t ca_limit=256ull*1024*1024;
static void ca_capture(pipeline p,pipeline_layout layout,uint64_t h,const shader_desc &d,bool compute){
    if(!ca_probe)return;
    std::lock_guard<std::mutex> lock(guard);
    auto &info=ca_pipelines[p.handle];if(compute)info.cs=h;else info.ps=h;
    if(ca_dumped.count(h)||d.code_size>ca_limit-ca_bytes)return;
    char path[160];snprintf(path,sizeof(path),"F125CAProbe\\%s_%016llx.cso",compute?"cs":"ps",(unsigned long long)h);
    FILE *out=nullptr;if(fopen_s(&out,path,"wb")!=0||!out)return;
    size_t n=fwrite(d.code,1,d.code_size,out);fclose(out);
    if(n!=d.code_size){DeleteFileA(path);return;}
    ca_dumped.insert(h);ca_bytes+=n;
    if(logfile)fprintf(logfile,"CA shader stage=%s hash=%016llx layout=%016llx bytes=%zu\n",compute?"cs":"ps",(unsigned long long)h,(unsigned long long)layout.handle,n);
}
static void ca_use(command_list *cl,bool compute,const char *kind,uint32_t x,uint32_t y,uint32_t z){
    if(!ca_probe||!cl||cl->get_device()->get_api()!=device_api::d3d12)return;
    std::lock_guard<std::mutex> lock(guard);
    auto it=ca_bound.find(cl);if(it==ca_bound.end())return;
    uint64_t h=compute?it->second.cs:it->second.ps;
    if(h&&ca_used.insert(h).second&&logfile){
        fprintf(logfile,"CA active stage=%s hash=%016llx command=%s dimensions=%u,%u,%u\n",compute?"cs":"ps",(unsigned long long)h,kind,x,y,z);fflush(logfile);
    }
}
static constexpr int steps[]={0,25,50,75,100,150,200};
struct blob { const void *data; size_t size; };
static const blob sharpen_variants[2][10]={{{sharp_resize_10,sizeof(sharp_resize_10)},{sharp_resize_20,sizeof(sharp_resize_20)},{sharp_resize_30,sizeof(sharp_resize_30)},{sharp_resize_40,sizeof(sharp_resize_40)},{sharp_resize_50,sizeof(sharp_resize_50)},{sharp_resize_60,sizeof(sharp_resize_60)},{sharp_resize_70,sizeof(sharp_resize_70)},{sharp_resize_80,sizeof(sharp_resize_80)},{sharp_resize_90,sizeof(sharp_resize_90)},{sharp_resize_100,sizeof(sharp_resize_100)}},{{sharp_copy_10,sizeof(sharp_copy_10)},{sharp_copy_20,sizeof(sharp_copy_20)},{sharp_copy_30,sizeof(sharp_copy_30)},{sharp_copy_40,sizeof(sharp_copy_40)},{sharp_copy_50,sizeof(sharp_copy_50)},{sharp_copy_60,sizeof(sharp_copy_60)},{sharp_copy_70,sizeof(sharp_copy_70)},{sharp_copy_80,sizeof(sharp_copy_80)},{sharp_copy_90,sizeof(sharp_copy_90)},{sharp_copy_100,sizeof(sharp_copy_100)}}};
static std::atomic<int> sharpening{0};
struct sharpen_set {std::array<pipeline,10> variants{};uint64_t hash=0;};
static std::unordered_map<uint64_t,sharpen_set> sharpen_clones;
static std::unordered_set<uint64_t> sharpen_logged;
static std::array<std::atomic<unsigned>,lighting::Count> light_seen{};
static std::array<std::atomic<int>,lighting::Count> light_state{};
static const blob variants[] = {{mb_0,sizeof(mb_0)},{mb_25,sizeof(mb_25)},{mb_50,sizeof(mb_50)},{mb_75,sizeof(mb_75)},{mb_100,sizeof(mb_100)},{mb_150,sizeof(mb_150)},{mb_200,sizeof(mb_200)}};
static const blob thin_variants[]={{mb_thin_0,sizeof(mb_thin_0)},{mb_thin_25,sizeof(mb_thin_25)},{mb_thin_50,sizeof(mb_thin_50)},{mb_thin_75,sizeof(mb_thin_75)},{mb_thin_100,sizeof(mb_thin_100)},{mb_thin_150,sizeof(mb_thin_150)},{mb_thin_200,sizeof(mb_thin_200)}};
static const blob strong_variants[]={{mb_strong_0,sizeof(mb_strong_0)},{mb_strong_25,sizeof(mb_strong_25)},{mb_strong_50,sizeof(mb_strong_50)},{mb_strong_75,sizeof(mb_strong_75)},{mb_strong_100,sizeof(mb_strong_100)},{mb_strong_150,sizeof(mb_strong_150)},{mb_strong_200,sizeof(mb_strong_200)}};
static const blob unfiltered_variants[]={{mb_unfiltered_0,sizeof(mb_unfiltered_0)},{mb_unfiltered_25,sizeof(mb_unfiltered_25)},{mb_unfiltered_50,sizeof(mb_unfiltered_50)},{mb_unfiltered_75,sizeof(mb_unfiltered_75)},{mb_unfiltered_100,sizeof(mb_unfiltered_100)},{mb_unfiltered_150,sizeof(mb_unfiltered_150)},{mb_unfiltered_200,sizeof(mb_unfiltered_200)}};
static const blob car_variants[]={{mb_car_0,sizeof(mb_car_0)},{mb_car_25,sizeof(mb_car_25)},{mb_car_50,sizeof(mb_car_50)},{mb_car_75,sizeof(mb_car_75)},{mb_car_100,sizeof(mb_car_100)},{mb_car_150,sizeof(mb_car_150)},{mb_car_200,sizeof(mb_car_200)}};
static std::unordered_map<uint64_t,std::array<pipeline,7>> car_clones, car_native;
static std::unordered_map<uint64_t,std::array<pipeline,7>> unfiltered_clones, unfiltered_native;
static std::atomic<int> bloom_edge_test{2};
static std::unordered_map<uint64_t,std::array<pipeline,7>> strong_clones;
static std::unordered_map<uint64_t,std::array<pipeline,28>> strong_native;
static std::unordered_map<uint64_t,std::array<pipeline,7>> thin_clones;
static std::unordered_map<uint64_t,std::array<pipeline,7>> clones;
static std::unordered_map<uint64_t,std::array<pipeline,7>> native_clones;
static thread_local bool internal=false;
static std::atomic<int> selected{9};
static std::atomic<int> quality{2};
static constexpr int qualities[]={0,16,32,64};
static std::unordered_map<uint64_t,std::array<pipeline,28>> quality_clones;
static std::atomic<unsigned long long> last_poll{0};
static std::atomic<unsigned> swaps{0};
static std::unordered_set<uint64_t> logged_binds;
static std::atomic<int> soft_rejection{0};
static std::unordered_map<uint64_t,std::array<pipeline,28>> soft_clones;
// Deep-copy the pipeline creation descriptors: callback pointers are temporary.
struct colour_recipe {
    pipeline_layout layout{};
    uint32_t target=0;
    std::vector<pipeline_subobject> subs;
    std::vector<std::shared_ptr<void>> storage;
    template<class T> T *keep(const T *src,size_t n) {
        if(!src||!n)return nullptr;
        auto v=std::make_shared<std::vector<T>>(src,src+n);
        auto ptr=v->data(); storage.emplace_back(std::move(v)); return ptr;
    }
    bool capture(pipeline_layout l,uint32_t count,const pipeline_subobject *src,uint32_t index) {
        layout=l;target=index;subs.assign(src,src+count);
        using S=pipeline_subobject_type;
        for(auto &s:subs){
            if(!s.count){s.data=nullptr;continue;}
            if(!s.data)return false;
            switch(s.type){
            case S::vertex_shader:case S::hull_shader:case S::domain_shader:
            case S::geometry_shader:case S::pixel_shader:case S::compute_shader:
            case S::amplification_shader:case S::mesh_shader:{
                auto d=keep(static_cast<const shader_desc*>(s.data),s.count);
                for(uint32_t i=0;i<s.count;++i){
                    if(d[i].spec_constants)return false;
                    d[i].code=keep(static_cast<const unsigned char*>(d[i].code),d[i].code_size);
                    if(d[i].code_size&&!d[i].code)return false;
                    if(d[i].entry_point)d[i].entry_point=keep(d[i].entry_point,strlen(d[i].entry_point)+1);
                    d[i].spec_constant_ids=nullptr;d[i].spec_constant_values=nullptr;
                }
                s.data=d;break;}
            case S::input_layout:{
                auto d=keep(static_cast<const input_element*>(s.data),s.count);
                for(uint32_t i=0;i<s.count;++i)if(d[i].semantic)d[i].semantic=keep(d[i].semantic,strlen(d[i].semantic)+1);
                s.data=d;break;}
            case S::stream_output_state:s.data=keep(static_cast<const stream_output_desc*>(s.data),s.count);break;
            case S::blend_state:s.data=keep(static_cast<const blend_desc*>(s.data),s.count);break;
            case S::rasterizer_state:s.data=keep(static_cast<const rasterizer_desc*>(s.data),s.count);break;
            case S::depth_stencil_state:s.data=keep(static_cast<const depth_stencil_desc*>(s.data),s.count);break;
            case S::primitive_topology:s.data=keep(static_cast<const primitive_topology*>(s.data),s.count);break;
            case S::depth_stencil_format:case S::render_target_formats:s.data=keep(static_cast<const format*>(s.data),s.count);break;
            case S::dynamic_pipeline_states:s.data=keep(static_cast<const dynamic_state*>(s.data),s.count);break;
            case S::sample_mask:case S::sample_count:case S::viewport_count:case S::max_vertex_count:
                s.data=keep(static_cast<const uint32_t*>(s.data),s.count);break;
            case S::flags:s.data=keep(static_cast<const pipeline_flags*>(s.data),s.count);break;
            default:return false;
            }
        }
        return target<subs.size() && subs[target].count==1;
    }
};
struct light_set { int kind=-1; uint64_t hash=0; std::array<pipeline,lighting::step_count*lighting::grade_variant_count> variants{}; std::unordered_map<int,pipeline> custom; std::shared_ptr<colour_recipe> recipe; pipeline test{}; };
static std::unordered_map<uint64_t,light_set> light_clones;
static std::unordered_set<uint64_t> light_logged;
struct light_record { pipeline original{},bound{}; pipeline_stage stages{}; int v=-1,g=-1;bool test=false; };
struct light_record_pair { light_record ps{},cs{}; };
static std::unordered_map<command_list*,light_record_pair> light_recorded;
static std::array<std::atomic<unsigned>,lighting::Count> light_calls{},light_modified_calls{};
static void log_lighting_ui(const char *reason){
    std::lock_guard<std::mutex> lock(guard);
    if(!logfile)return;
    fprintf(logfile,"Lighting UI %s grade=%d test=%d",reason,lighting::grade.load(),lighting::bloom_test.load()?1:0);
    fprintf(logfile," edge=%d rockport=%d variant=%d",bloom_edge_test.load(),lighting::rockport.load()*25,lighting::grade_variant());
    for(int i=0;i<lighting::Count;++i)fprintf(logfile," %s=%d",lighting::keys[i],lighting::display_value(i,lighting::values[i].load()));
    fprintf(logfile,"\n");fflush(logfile);
}
static void save_bloom_edge(int edge){
    edge=fps_limiter::clamp(edge,0,2);
    bloom_edge_test.store(edge);
    char value[8];snprintf(value,sizeof(value),"%d",edge);
    if(!WritePrivateProfileStringA("Lighting","BloomFenceMode",value,".\\F125Enhanced.ini")){
        std::lock_guard<std::mutex> lock(guard);
        if(logfile){fprintf(logfile,"Lighting: BloomFenceMode save failed (%lu)\n",static_cast<unsigned long>(GetLastError()));fflush(logfile);}
    }
}
// Lazy native PSO cache: never destroy a potentially in-flight clone to evict it.
static pipeline get_custom(device *dev,light_set &s,int n){
    if(auto i=s.custom.find(n);i!=s.custom.end())return i->second;
    if(!s.recipe||n<0||n>=lighting::custom_count)return {};
    auto &r=*s.recipe;
    auto original=*static_cast<const shader_desc*>(r.subs[r.target].data);
    auto bytes=lighting::build(original.code,original.code_size,s.hash,lighting::custom_bloom,0,false,n);
    pipeline out{};
    if(bytes){
        auto copy=r.subs;auto shader=original;
        shader.code=bytes->GetBufferPointer();shader.code_size=bytes->GetBufferSize();shader.entry_point=nullptr;
        copy[r.target].data=&shader;
        const bool was=internal;internal=true;
        if(!dev->create_pipeline(r.layout,static_cast<uint32_t>(copy.size()),copy.data(),&out))out={};
        internal=was;
    }
    s.custom.emplace(n,out);
    if(logfile){fprintf(logfile,"Fine colour clone C=%d V=%d T=%d ready=%d cache=%zu\n",lighting::contrast_value(lighting::contrast_index(n)),lighting::signed_value(lighting::vibrancy_index(n)),lighting::signed_value(lighting::temperature_index(n)),out.handle!=0,s.custom.size());fflush(logfile);}
    return out;
}
static pipeline select_light(device *dev,light_set &s,int &v,int &g,bool &test){
    v=lighting::values[s.kind].load();g=s.kind==lighting::Bloom?lighting::grade_variant():0;
    int edge=bloom_edge_test.load();
    if(edge && s.kind==lighting::Radius)v=edge==1?lighting::neutral:5; // 100 or 150%
    if(edge && s.kind==lighting::Threshold)v=edge==1?lighting::neutral:2; // 100 or 75%
    test=s.kind==lighting::Bloom&&lighting::bloom_test.load();
    if(s.kind==lighting::Bloom&&lighting::grade.load()==6&&!test){
        v=lighting::custom_bloom;
        int n=lighting::custom_index.load();
        g=lighting::grade_variant_count+n; // distinct record identity
        auto custom=get_custom(dev,s,n);return custom.handle?custom:s.variants[v];
    }
    return test?s.test:s.variants[g*lighting::step_count+v];
}
static void poll_controls() {
    auto now=GetTickCount64(); auto last=last_poll.load();
    if(now-last<250 || !last_poll.compare_exchange_strong(last,now)) return;
    int mode=GetPrivateProfileIntA("MotionBlur","Vector",1,".\\F125Enhanced.ini");
    int value=GetPrivateProfileIntA("MotionBlur","ShutterSpeed",50,".\\F125Enhanced.ini");
    value = value < 0 ? 0 : (value > 200 ? 200 : value);
    int index=0; for(int i=1;i<7;++i) if(std::abs(value-steps[i])<std::abs(value-steps[index])) index=i;
    selected.store(mode?index:index+7);
    int q=GetPrivateProfileIntA("MotionBlur","Samples",32,".\\F125Enhanced.ini");
    quality.store(q==16?1:q==64?3:q==0?0:2);
    soft_rejection.store(fps_limiter::clamp(GetPrivateProfileIntA("MotionBlur","SoftRejection",0,".\\F125Enhanced.ini"),0,4));
    sharpening.store((fps_limiter::clamp(GetPrivateProfileIntA("ImageQuality","Sharpening",0,".\\F125Enhanced.ini"),0,100)+5)/10);
    lighting::load();
    bloom_edge_test.store(fps_limiter::clamp(GetPrivateProfileIntA("Lighting","BloomFenceMode",2,".\\F125Enhanced.ini"),0,2));
    log_lighting_ui("startup");
    fps_limiter::load();
}
static void overlay(effect_runtime *) {
    int current=selected.load(), mode=current<7?1:0, preset=current%7;
    bool changed=ImGui::Combo("Motion blur",&mode,"Original\0Vector (native fallback experiment)\0");
    char label[32]; snprintf(label,sizeof(label),"%d%%",steps[preset]);
    changed=ImGui::SliderInt("Shutter speed",&preset,0,6,label) || changed;
    int q=quality.load();
    if(mode) ImGui::TextUnformatted("Samples: 32 (+center), native fallback experiment");
    else changed=ImGui::Combo("Native samples",&q,"Stock\0" "16 (+center)\0" "32 (+center)\0" "64 (+center)\0") || changed;
    int soft=soft_rejection.load();
    if(ImGui::Combo("Sample rejection",&soft,"Stock rejection\0Moderate relaxation\0Aggressive relaxation\0Disabled (Vector experiment)\0Car protection (refined experimental)\0")){
        soft_rejection.store(soft);
        char s[8];snprintf(s,sizeof(s),"%d",soft);
        WritePrivateProfileStringA("MotionBlur","SoftRejection",s,".\\F125Enhanced.ini");
    }
    if(soft==3) ImGui::TextUnformatted("Vector only: custom tap weights off; native fallback depth weight off.");
    if(soft==4) ImGui::TextUnformatted("Vector only: near-car heuristic + moving-wheel boundary rejection; native fallback wider near-depth.");
    ImGui::TextUnformatted("Native CAS: disabled");
    int sharp=sharpening.load();
    char sharp_fmt[16];snprintf(sharp_fmt,sizeof(sharp_fmt),"%d%%%%",sharp*10);
    if(ImGui::SliderInt("Custom sharpening",&sharp,0,10,sharp_fmt)){
        sharpening.store(sharp);
        char s[16];snprintf(s,sizeof(s),"%d",sharp*10);
        WritePrivateProfileStringA("ImageQuality","Sharpening",s,".\\F125Enhanced.ini");
    }
    if(ImGui::Button("Restore defaults")) {mode=0;preset=2;q=2;changed=true;}
    if(changed) {
        selected.store(mode?preset:preset+7);
        quality.store(q);
        char samples[16]; snprintf(samples,sizeof(samples),"%d",qualities[q]);
        WritePrivateProfileStringA("MotionBlur","Samples",samples,".\\F125Enhanced.ini");
        WritePrivateProfileStringA("MotionBlur","Vector",mode?"1":"0",".\\F125Enhanced.ini");
        char value[16]; snprintf(value,sizeof(value),"%d",steps[preset]);
        WritePrivateProfileStringA("MotionBlur","ShutterSpeed",value,".\\F125Enhanced.ini");
        std::lock_guard<std::mutex> g(guard);
        if(logfile){fprintf(logfile,"GUI mode=%d shutter=%d\n",mode,steps[preset]);fflush(logfile);}
    }
    ImGui::Separator();
    ImGui::TextUnformatted("Lighting and colour (experimental)");
    int g=lighting::grade.load();
    if(g==6)g=0;
    if(ImGui::Combo("Apply visual preset",&g,lighting::grade_names)){lighting::apply_preset(g);log_lighting_ui("preset");}
    g=lighting::grade.load();
    if(ImGui::Combo("Colour grade",&g,lighting::colour_names)){lighting::grade.store(g);lighting::save();log_lighting_ui("grade");}
    int rp=lighting::rockport.load();
    char rp_fmt[16];snprintf(rp_fmt,sizeof(rp_fmt),"%d%%%%",rp*25);
    if(ImGui::SliderInt("Rockport atmosphere",&rp,0,8,rp_fmt)){
        lighting::rockport.store(rp);lighting::grade.store(5);lighting::save();log_lighting_ui("rockport");
    }
    if(g==5)ImGui::TextUnformatted("Rockport: warm amber balance and reduced saturation. 0% = native grade.");
    if(ImGui::CollapsingHeader("Native live colour editor",ImGuiTreeNodeFlags_DefaultOpen)){
        int n=lighting::custom_index.load(), c=lighting::contrast_index(n), vib=lighting::vibrancy_index(n), t=lighting::temperature_index(n);
        char a[24],b[24],d[24];
        snprintf(a,sizeof(a),"%d%%%%",lighting::contrast_value(c));
        snprintf(b,sizeof(b),"%+d%%%%",lighting::signed_value(vib));
        snprintf(d,sizeof(d),"%+d%%%%",lighting::signed_value(t));
        bool change=ImGui::SliderInt("Contrast",&c,0,lighting::contrast_count-1,a);
        change=ImGui::SliderInt("Vibrancy",&vib,0,lighting::signed_count-1,b)||change;
        change=ImGui::SliderInt("Colour temperature",&t,0,lighting::signed_count-1,d)||change;
        if(ImGui::Button("Rockport inspired")){c=10;vib=10;t=40;change=true;}
        ImGui::SameLine();
        if(ImGui::Button("Neutral custom")){c=10;vib=20;t=20;change=true;}
        if(change){
            lighting::custom_index.store(lighting::encode_custom(c,vib,t));
            lighting::grade.store(6);lighting::save();
            if(!lighting::save_custom()){ImGui::TextUnformatted("Custom save failed");}
            log_lighting_ui("custom_live");
        }
        if(lighting::grade.load()==6)ImGui::Text("Custom active: bloom fixed at launch value %d%%; other lighting controls remain live.",lighting::steps[lighting::custom_bloom]);
        ImGui::TextUnformatted("5% increments. Cool negative / warm positive. New combinations may briefly compile on first use.");
    }
    for(int i=0;i<lighting::Count;++i){
        int v=lighting::values[i].load();
        ImGui::PushID(i);
        ImGui::TextUnformatted(lighting::names[i]);
        if(ImGui::SliderInt("##lighting_value",&v,(i==lighting::Radius||i==lighting::Threshold)?1:0,lighting::max_step[i],"",ImGuiSliderFlags_NoRoundToFormat)){
            lighting::values[i].store(v);lighting::save();log_lighting_ui(lighting::keys[i]);
        }
        ImGui::SameLine();if(i==lighting::CA&&v==7)ImGui::TextUnformatted("Native");else ImGui::Text("%d%%",lighting::steps[v]);ImGui::PopID();
    }
    int edge=bloom_edge_test.load();
    if(ImGui::Combo("Bloom fence experiment",&edge,"Off\0Native radius/threshold\0Wider, softer bloom\0")){
        save_bloom_edge(edge);log_lighting_ui("bloom_edge");
    }
    if(edge==1)ImGui::TextUnformatted("Saved override: radius 100%, threshold 100%. Intensity remains adjustable.");
    if(edge==2)ImGui::TextUnformatted("Saved override: radius 150%, threshold 75%. Intensity remains adjustable.");
    if(edge)ImGui::TextUnformatted("Select Off to use custom radius and threshold sliders.");
    bool test=lighting::bloom_test.load();
    if(ImGui::Checkbox("Diagnostic bloom boost (800%)",&test)){lighting::bloom_test.store(test);log_lighting_ui("bloom_test");}
    if(ImGui::CollapsingHeader("Lighting diagnostics")){
        for(int i=0;i<lighting::Count;++i){
            unsigned seen=light_seen[i].load();int state=light_state[i].load();
            ImGui::Text("%s: %s | binds %u | calls %u / modified %u",lighting::names[i],!seen?"not seen":state==2?"replacement bound":state==1?"native/default":"replacement unavailable",seen,light_calls[i].load(),light_modified_calls[i].load());
        }
    }
    if(ImGui::Button("Reset lighting to native")){lighting::values[lighting::CA].store(7);save_bloom_edge(0);lighting::bloom_test.store(false);lighting::apply_preset(0);log_lighting_ui("reset");}
    fps_limiter::overlay();
}
static uint64_t hash(const void *p,size_t n) {
    uint64_t h=14695981039346656037ull; auto b=static_cast<const unsigned char*>(p);
    while(n--) { h^=*b++; h*=1099511628211ull; } return h;
}
static bool is_mb(uint64_t h) {
    switch(h) {
    case 0x04780942179e5c07ull: case 0x0fb42390d3d14167ull:
    case 0x4fc01e63ccb6af1aull: case 0x729704b01104a696ull:
    case 0x764433b9fd3fb161ull: case 0x801bc1458756ac41ull:
    case 0xcbff463571d9a97aull: case 0xf99ac6ef7c7b8980ull: return true;
    default: return false;
    }
}
static bool on_create(device *dev,pipeline_layout,uint32_t count,const pipeline_subobject *subs) {
    if(internal || dev->get_api()!=device_api::d3d12) return false;
    bool changed=false;
    for(uint32_t i=0;i<count;++i) {
        if(subs[i].type!=pipeline_subobject_type::compute_shader || subs[i].count!=1 || !subs[i].data) continue;
        auto &d=*static_cast<shader_desc*>(subs[i].data);
        if(!d.code || !d.code_size) continue;
        const auto h=hash(d.code,d.code_size);
        if(h==0xb93bd84c1d322569ull || h==0xcb91b47c928b2113ull) {
            d.code=cas_resize; d.code_size=sizeof(cas_resize);
        } else if(h==0xe60aef3ca52bef61ull) {
            d.code=cas_copy; d.code_size=sizeof(cas_copy);
        } else continue;
        changed=true;
        std::lock_guard<std::mutex> g(guard);
        if(logfile) { fprintf(logfile,"CAS replacement requested %016llx\n",(unsigned long long)h); fflush(logfile); }
    }
    return changed;
}
static void on_pipeline(device *dev,pipeline_layout layout,uint32_t count,const pipeline_subobject *subs,pipeline p) {
    if(internal || dev->get_api()!=device_api::d3d12) return;
    for(uint32_t i=0;i<count;++i) {
        if((subs[i].type!=pipeline_subobject_type::pixel_shader && subs[i].type!=pipeline_subobject_type::compute_shader) || subs[i].count!=1 || !subs[i].data) continue;
        const auto &d=*static_cast<const shader_desc*>(subs[i].data);
        if(!d.code || !d.code_size) continue;
        auto h=hash(d.code,d.code_size);
        ca_capture(p,layout,h,d,subs[i].type==pipeline_subobject_type::compute_shader);
        int sk=-1;
        if(subs[i].type==pipeline_subobject_type::compute_shader){
            if(h==0xb93bd84c1d322569ull||h==0xcb91b47c928b2113ull||h==hash(cas_resize,sizeof(cas_resize)))sk=0;
            else if(h==0xe60aef3ca52bef61ull||h==hash(cas_copy,sizeof(cas_copy)))sk=1;
        }
        if(sk>=0){
            sharpen_set ss;ss.hash=h;
            std::vector<pipeline_subobject> copy(subs,subs+count);
            internal=true;
            for(int j=0;j<10;++j){
                auto &bytes=sharpen_variants[sk][j];shader_desc shader=d;
                shader.code=bytes.data;shader.code_size=bytes.size;shader.entry_point=nullptr;copy[i].data=&shader;
                if(!dev->create_pipeline(layout,count,copy.data(),&ss.variants[j]))ss.variants[j]={};
            }
            internal=false;
            std::lock_guard<std::mutex> lock(guard);
            sharpen_clones[p.handle]=ss;
            if(logfile){fprintf(logfile,"Custom sharpen %016llx variants:",(unsigned long long)h);for(auto x:ss.variants)fprintf(logfile," %d",x.handle!=0);fprintf(logfile,"\n");fflush(logfile);}
            continue;
        }
        const int lk=lighting::kind(h);
        if(lk>=0){
            light_set ls;ls.kind=lk;ls.hash=h;
            std::vector<pipeline_subobject> copy(subs,subs+count);
            internal=true;
            for(int g=0;g<(lk==lighting::Bloom?lighting::grade_variant_count:1);++g)for(int v=0;v<=lighting::max_step[lk];++v){
                if(lighting::is_native(lk,v) && g==0)continue;
                auto bytes=lighting::build(d.code,d.code_size,h,v,g);
                if(!bytes)continue;
                shader_desc shader=d;shader.code=bytes->GetBufferPointer();shader.code_size=bytes->GetBufferSize();shader.entry_point=nullptr;copy[i].data=&shader;
                if(!dev->create_pipeline(layout,count,copy.data(),&ls.variants[g*lighting::step_count+v]))ls.variants[g*lighting::step_count+v]={};
            }
            if(lk==lighting::Bloom){
                auto recipe=std::make_shared<colour_recipe>();
                if(recipe->capture(layout,count,subs,i))ls.recipe=std::move(recipe);
                if(lighting::grade.load()==6&&ls.recipe)get_custom(dev,ls,lighting::custom_index.load());
                auto bytes=lighting::build(d.code,d.code_size,h,11,0,true);
                if(bytes){shader_desc shader=d;shader.code=bytes->GetBufferPointer();shader.code_size=bytes->GetBufferSize();shader.entry_point=nullptr;copy[i].data=&shader;
                if(!dev->create_pipeline(layout,count,copy.data(),&ls.test))ls.test={};}
            }
            internal=false;
            std::lock_guard<std::mutex> lock(guard);
            int ok=0;for(auto x:ls.variants)if(x.handle)++ok;
            if(logfile&&lk==lighting::Bloom){fprintf(logfile,"Fine colour lazy cache available=%d initial=%zu bloom=%d\n",ls.recipe!=nullptr,ls.custom.size(),lighting::steps[lighting::custom_bloom]);fflush(logfile);}
            light_clones[p.handle]=std::move(ls);
            if(logfile){fprintf(logfile,"Lighting %016llx kind=%d clones=%d diagnostic=%d\n",(unsigned long long)h,lk,ok,ls.test.handle!=0);fflush(logfile);}
            continue;
        }
        if(subs[i].type!=pipeline_subobject_type::pixel_shader || !is_mb(h))continue;
        std::array<pipeline,7> replacement{}, native{}, thin{}, strong{}, unfiltered{}, no_depth{}, car_mask{}, car_depth{};
        if(h==0x0fb42390d3d14167ull || h==0x801bc1458756ac41ull) {
            std::vector<pipeline_subobject> copy(subs,subs+count);
            internal=true;
            for(int j=0;j<7;++j) {
                shader_desc shader=d; shader.code=variants[j].data; shader.code_size=variants[j].size; shader.entry_point=nullptr;
                copy[i].data=&shader;
                if(!dev->create_pipeline(layout,count,copy.data(),&replacement[j])) replacement[j]={};
                shader.code=thin_variants[j].data;shader.code_size=thin_variants[j].size;
                if(!dev->create_pipeline(layout,count,copy.data(),&thin[j]))thin[j]={};
                shader.code=strong_variants[j].data;shader.code_size=strong_variants[j].size;
                if(!dev->create_pipeline(layout,count,copy.data(),&strong[j]))strong[j]={};
                shader.code=unfiltered_variants[j].data;shader.code_size=unfiltered_variants[j].size;
                if(!dev->create_pipeline(layout,count,copy.data(),&unfiltered[j]))unfiltered[j]={};
                shader.code=car_variants[j].data;shader.code_size=car_variants[j].size;
                if(!dev->create_pipeline(layout,count,copy.data(),&car_mask[j]))car_mask[j]={};
            }
            internal=false;
        }
        if(h==0x764433b9fd3fb161ull || h==0x729704b01104a696ull || h==0xcbff463571d9a97aull) {
            std::vector<pipeline_subobject> copy(subs,subs+count);
            internal=true;
            for(int j=0;j<7;++j) {
                if(steps[j]==50) continue;
                auto bytes=native_shutter::build(d.code,d.code_size,h,steps[j]);
                if(!bytes) continue;
                shader_desc shader=d; shader.code=bytes->GetBufferPointer(); shader.code_size=bytes->GetBufferSize(); shader.entry_point=nullptr;
                copy[i].data=&shader;
                if(!dev->create_pipeline(layout,count,copy.data(),&native[j])) native[j]={};
            }
            internal=false;
        }
        std::array<pipeline,28> high{};
        if(h==0x729704b01104a696ull || h==0xcbff463571d9a97aull) {
            std::vector<pipeline_subobject> copy(subs,subs+count);
            internal=true;
            for(int q=1;q<4;++q) for(int j=0;j<7;++j) {
                auto bytes=native_shutter::build(d.code,d.code_size,h,steps[j],qualities[q]);
                if(!bytes) continue;
                shader_desc shader=d; shader.code=bytes->GetBufferPointer(); shader.code_size=bytes->GetBufferSize(); shader.entry_point=nullptr;
                copy[i].data=&shader;
                if(!dev->create_pipeline(layout,count,copy.data(),&high[q*7+j])) high[q*7+j]={};
            }
            internal=false;
        }
        std::array<pipeline,28> soft{}, aggressive{};
        if(h==0x729704b01104a696ull || h==0xcbff463571d9a97aull){
            std::vector<pipeline_subobject> copy(subs,subs+count);
            internal=true;
            for(int level=1;level<=2;++level)for(int q=0;q<4;++q)for(int j=0;j<7;++j){
                auto &target=level==1?soft:aggressive;
                auto bytes=native_shutter::build(d.code,d.code_size,h,steps[j],qualities[q],level);
                if(!bytes)continue;
                shader_desc shader=d;shader.code=bytes->GetBufferPointer();shader.code_size=bytes->GetBufferSize();shader.entry_point=nullptr;copy[i].data=&shader;
                if(!dev->create_pipeline(layout,count,copy.data(),&target[q*7+j]))target[q*7+j]={};
            }
            internal=false;
        }
        if(h==0x729704b01104a696ull || h==0xcbff463571d9a97aull){
            std::vector<pipeline_subobject> copy(subs,subs+count);
            internal=true;
            for(int j=0;j<7;++j){
                auto bytes=native_shutter::build(d.code,d.code_size,h,steps[j],32,3);
                if(!bytes)continue;
                shader_desc shader=d;shader.code=bytes->GetBufferPointer();shader.code_size=bytes->GetBufferSize();shader.entry_point=nullptr;
                copy[i].data=&shader;
                if(!dev->create_pipeline(layout,count,copy.data(),&no_depth[j]))no_depth[j]={};
                auto protected_bytes=native_shutter::build(d.code,d.code_size,h,steps[j],32,4);
                if(protected_bytes){
                    shader.code=protected_bytes->GetBufferPointer();shader.code_size=protected_bytes->GetBufferSize();
                    if(!dev->create_pipeline(layout,count,copy.data(),&car_depth[j]))car_depth[j]={};
                }
            }
            internal=false;
        }
        std::lock_guard<std::mutex> g(guard);
        int uc=0,nc=0;for(auto x:unfiltered)if(x.handle)++uc;for(auto x:no_depth)if(x.handle)++nc;
        int cc=0,cd=0;for(auto x:car_mask)if(x.handle)++cc;for(auto x:car_depth)if(x.handle)++cd;
        if(cc)car_clones[p.handle]=car_mask;
        if(cd)car_native[p.handle]=car_depth;
        if(logfile&&(h==0x729704b01104a696ull||h==0xcbff463571d9a97aull||h==0x0fb42390d3d14167ull||h==0x801bc1458756ac41ull)){fprintf(logfile,"Car protection %016llx custom=%d native_near=%d\n",(unsigned long long)h,cc,cd);fflush(logfile);}
        if(uc)unfiltered_clones[p.handle]=unfiltered;
        if(nc)unfiltered_native[p.handle]=no_depth;
        if(logfile&&(h==0x729704b01104a696ull||h==0xcbff463571d9a97aull||h==0x0fb42390d3d14167ull||h==0x801bc1458756ac41ull)){fprintf(logfile,"Rejection bypass %016llx custom=%d native_depth=%d\n",(unsigned long long)h,uc,nc);fflush(logfile);}
        int ok=0;for(auto s:soft)if(s.handle)++ok;
        if(ok)soft_clones[p.handle]=soft;
        int aggressive_ok=0;for(auto s:aggressive)if(s.handle)++aggressive_ok;
        if(aggressive_ok)strong_native[p.handle]=aggressive;
        if(logfile&&aggressive_ok){fprintf(logfile,"Aggressive native %016llx clones=%d\n",(unsigned long long)h,aggressive_ok);fflush(logfile);}
        if(logfile && (h==0x729704b01104a696ull || h==0xcbff463571d9a97aull)){fprintf(logfile,"Soft rejection %016llx clones=%d\n",(unsigned long long)h,ok);fflush(logfile);}
        for(auto q:high) if(q.handle) {quality_clones[p.handle]=high;break;}
        if(logfile && (h==0x729704b01104a696ull || h==0xcbff463571d9a97aull)) {
            fprintf(logfile,"Native sample clones %016llx:",(unsigned long long)h);
            for(int i=7;i<28;++i) fprintf(logfile," %d",high[i].handle!=0);
            fprintf(logfile,"\n");fflush(logfile);
        }
        mb_pipelines[p.handle]=h; mb_layouts.insert(layout.handle);
        for(auto q:native) if(q.handle) { native_clones[p.handle]=native; break; }
        if(logfile && (h==0x764433b9fd3fb161ull || h==0x729704b01104a696ull || h==0xcbff463571d9a97aull)) {
            fprintf(logfile,"Native shutter %016llx clones (50=original):",(unsigned long long)h);
            for(auto q:native) fprintf(logfile," %d",q.handle!=0);
            fprintf(logfile,"\n"); fflush(logfile);
        }
        for(auto q:replacement) if(q.handle) { clones[p.handle]=replacement; break; }
        for(auto q:thin)if(q.handle){thin_clones[p.handle]=thin;break;}
        int strong_ok=0;for(auto q:strong)if(q.handle)++strong_ok;
        if(strong_ok)strong_clones[p.handle]=strong;
        if(logfile&&strong_ok){fprintf(logfile,"Aggressive vector %016llx clones=%d\n",(unsigned long long)h,strong_ok);fflush(logfile);}
        if(logfile && (h==0x0fb42390d3d14167ull || h==0x801bc1458756ac41ull)){fprintf(logfile,"Thin vector %016llx clones:",(unsigned long long)h);for(auto q:thin)fprintf(logfile," %d",q.handle!=0);fprintf(logfile,"\n");fflush(logfile);}
        if(logfile) { fprintf(logfile,"MB pipeline %016llx layout=%016llx clones:",(unsigned long long)h,(unsigned long long)layout.handle); for(auto q:replacement) fprintf(logfile," %d",q.handle!=0); fprintf(logfile,"\n"); fflush(logfile); }
    }
}
static void on_destroy_pipeline(device *dev,pipeline p) {
    if(internal) return;
    pipeline light_test{};std::unordered_map<int,pipeline> custom;std::array<pipeline,lighting::step_count*lighting::grade_variant_count> lights{};std::array<pipeline,28> soft{}, aggressive{};std::array<pipeline,10> sharp{};
    {std::lock_guard<std::mutex> g(guard);
    ca_pipelines.erase(p.handle);
    auto sh=sharpen_clones.find(p.handle);if(sh!=sharpen_clones.end()){sharp=sh->second.variants;sharpen_clones.erase(sh);}
    auto l=light_clones.find(p.handle);if(l!=light_clones.end()){lights=l->second.variants;custom=std::move(l->second.custom);light_test=l->second.test;light_clones.erase(l);}
    auto s=soft_clones.find(p.handle);if(s!=soft_clones.end()){soft=s->second;soft_clones.erase(s);}
    auto a=strong_native.find(p.handle);if(a!=strong_native.end()){aggressive=a->second;strong_native.erase(a);}}
    internal=true;for(auto x:sharp)if(x.handle)dev->destroy_pipeline(x);for(auto x:lights)if(x.handle)dev->destroy_pipeline(x);for(auto &x:custom)if(x.second.handle)dev->destroy_pipeline(x.second);if(light_test.handle)dev->destroy_pipeline(light_test);for(auto x:soft)if(x.handle)dev->destroy_pipeline(x);for(auto x:aggressive)if(x.handle)dev->destroy_pipeline(x);internal=false;
    std::array<pipeline,7> replacement{}, native{}, thin{}, strong{}, unfiltered{}, no_depth{}, car_mask{}, car_depth{};
    std::array<pipeline,28> high{};
    { std::lock_guard<std::mutex> g(guard); auto hi=quality_clones.find(p.handle); if(hi!=quality_clones.end()){high=hi->second;quality_clones.erase(hi);} auto cm=car_clones.find(p.handle);if(cm!=car_clones.end()){car_mask=cm->second;car_clones.erase(cm);} auto cn=car_native.find(p.handle);if(cn!=car_native.end()){car_depth=cn->second;car_native.erase(cn);} auto u=unfiltered_clones.find(p.handle);if(u!=unfiltered_clones.end()){unfiltered=u->second;unfiltered_clones.erase(u);} auto nd=unfiltered_native.find(p.handle);if(nd!=unfiltered_native.end()){no_depth=nd->second;unfiltered_native.erase(nd);} mb_pipelines.erase(p.handle); auto ti=thin_clones.find(p.handle);if(ti!=thin_clones.end()){thin=ti->second;thin_clones.erase(ti);} auto si=strong_clones.find(p.handle);if(si!=strong_clones.end()){strong=si->second;strong_clones.erase(si);} auto i=clones.find(p.handle); if(i!=clones.end()){replacement=i->second;clones.erase(i);} auto n=native_clones.find(p.handle); if(n!=native_clones.end()){native=n->second;native_clones.erase(n);} }
    internal=true; for(auto q:car_mask)if(q.handle)dev->destroy_pipeline(q);for(auto q:car_depth)if(q.handle)dev->destroy_pipeline(q); for(auto q:unfiltered)if(q.handle)dev->destroy_pipeline(q);for(auto q:no_depth)if(q.handle)dev->destroy_pipeline(q); for(auto q:strong)if(q.handle)dev->destroy_pipeline(q); for(auto q:thin)if(q.handle)dev->destroy_pipeline(q); for(auto q:high) if(q.handle) dev->destroy_pipeline(q); for(auto q:replacement) if(q.handle) dev->destroy_pipeline(q); for(auto q:native) if(q.handle) dev->destroy_pipeline(q); internal=false;
}
static void on_bind(command_list *cl,pipeline_stage stages,pipeline p) {
    if(internal || cl->get_device()->get_api()!=device_api::d3d12)return;
    if(ca_probe){std::lock_guard<std::mutex> g(guard);auto it=ca_pipelines.find(p.handle);auto &b=ca_bound[cl];auto mask=static_cast<uint32_t>(stages);if(mask&static_cast<uint32_t>(pipeline_stage::pixel_shader))b.ps=it==ca_pipelines.end()?0:it->second.ps;if(mask&static_cast<uint32_t>(pipeline_stage::compute_shader))b.cs=it==ca_pipelines.end()?0:it->second.cs;}
    pipeline sharp{};bool is_sharp=false;
    {std::lock_guard<std::mutex> g(guard);auto it=sharpen_clones.find(p.handle);
    if(it!=sharpen_clones.end()){
        is_sharp=true;int v=sharpening.load();if(v>0)sharp=it->second.variants[v-1];
        uint64_t key=it->second.hash^(uint64_t(v+1)<<56);
        if(logfile&&sharpen_logged.insert(key).second){fprintf(logfile,"Custom sharpen bind %016llx value=%d replacement=%d\n",(unsigned long long)it->second.hash,v*10,sharp.handle!=0);fflush(logfile);}
    }}
    if(is_sharp){{std::lock_guard<std::mutex> g(guard);auto i=light_recorded.find(cl);if(i!=light_recorded.end()){i->second.cs={};if(!i->second.ps.original.handle)light_recorded.erase(i);}}if(sharp.handle){internal=true;cl->bind_pipeline(stages,sharp);internal=false;}return;}
    pipeline light{};bool is_light=false;
    {std::lock_guard<std::mutex> g(guard);
    auto it=light_clones.find(p.handle);
    auto mask=static_cast<uint32_t>(stages);
    bool ps=(mask&static_cast<uint32_t>(pipeline_stage::pixel_shader))!=0;
    bool cs=(mask&static_cast<uint32_t>(pipeline_stage::compute_shader))!=0;
    auto prior=light_recorded.find(cl);
    if(prior!=light_recorded.end()){
        if(ps)prior->second.ps={};
        if(cs)prior->second.cs={};
        if(!prior->second.ps.original.handle&&!prior->second.cs.original.handle)light_recorded.erase(prior);
    }
    if(it!=light_clones.end()){
        is_light=true;auto &s=it->second;int v,gidx;bool test;
        light=select_light(cl->get_device(),s,v,gidx,test);
        light_seen[s.kind].fetch_add(1,std::memory_order_relaxed);
        light_state[s.kind].store(light.handle?2:(!test&&lighting::is_native(s.kind,v)&&gidx==0?1:0),std::memory_order_relaxed);
        if(ps||cs){auto &rec=light_recorded[cl];light_record item{p,light,stages,v,gidx,test};if(ps)rec.ps=item;if(cs)rec.cs=item;}
        uint64_t key=s.hash^(uint64_t(gidx*lighting::step_count+v+1+(test?lighting::grade_variant_count*lighting::step_count:0))*0x9e3779b97f4a7c15ull);
        if(logfile&&light_logged.insert(key).second){fprintf(logfile,"Lighting bind %016llx value=%d grade=%d test=%d replacement=%d\n",(unsigned long long)s.hash,lighting::display_value(s.kind,v),gidx,test?1:0,light.handle!=0);fflush(logfile);}
    }}
    if(is_light){if(light.handle){internal=true;cl->bind_pipeline(stages,light);internal=false;}return;}
    if(!(static_cast<uint32_t>(stages)&static_cast<uint32_t>(pipeline_stage::pixel_shader)))return;
    pipeline replacement{}; int index=selected.load(); int q=quality.load(); uint64_t shader_hash=0;
    { std::lock_guard<std::mutex> g(guard); auto i=mb_pipelines.find(p.handle);
      if(i==mb_pipelines.end()) mb_bound.erase(cl); else { mb_bound[cl]=i->second; shader_hash=i->second; }
      if(index<7) {
          if(shader_hash==0x729704b01104a696ull || shader_hash==0xcbff463571d9a97aull) {
              auto hi=quality_clones.find(p.handle);
              if(hi!=quality_clones.end()) replacement=hi->second[14+index];
              if(!replacement.handle) {auto j=native_clones.find(p.handle); if(j!=native_clones.end()) replacement=j->second[index];}
          } else if(shader_hash==0x764433b9fd3fb161ull) {
              auto j=native_clones.find(p.handle);if(j!=native_clones.end()) replacement=j->second[index];
          } else {auto j=clones.find(p.handle);if(j!=clones.end()) replacement=j->second[index];}
      }
      else { auto j=native_clones.find(p.handle); if(j!=native_clones.end()) replacement=j->second[index-7]; auto hi=quality_clones.find(p.handle); if(q && hi!=quality_clones.end() && hi->second[q*7+index-7].handle) replacement=hi->second[q*7+index-7]; } }
    if(shader_hash==0x729704b01104a696ull || shader_hash==0xcbff463571d9a97aull || shader_hash==0x0fb42390d3d14167ull || shader_hash==0x801bc1458756ac41ull)fps_limiter::mark(cl);
    int thin_active=0, level=soft_rejection.load();
    if(level==4&&index<7){
        std::lock_guard<std::mutex> g(guard);
        // Fallback to prior unrestricted variant if protected clone failed.
        auto n=unfiltered_native.find(p.handle);if(n!=unfiltered_native.end()&&n->second[index].handle){replacement=n->second[index];thin_active=3;}
        auto u=unfiltered_clones.find(p.handle);if(u!=unfiltered_clones.end()&&u->second[index].handle){replacement=u->second[index];thin_active=3;}
        auto cn=car_native.find(p.handle);if(cn!=car_native.end()&&cn->second[index].handle){replacement=cn->second[index];thin_active=4;}
        auto cm=car_clones.find(p.handle);if(cm!=car_clones.end()&&cm->second[index].handle){replacement=cm->second[index];thin_active=4;}
    }else if(level==3&&index<7){
        std::lock_guard<std::mutex> g(guard);
        auto n=unfiltered_native.find(p.handle);if(n!=unfiltered_native.end()&&n->second[index].handle){replacement=n->second[index];thin_active=3;}
        auto u=unfiltered_clones.find(p.handle);if(u!=unfiltered_clones.end()&&u->second[index].handle){replacement=u->second[index];thin_active=3;}
    }else if(level==1||level==2){
        std::lock_guard<std::mutex> g(guard);auto s=soft_clones.find(p.handle);
        if(s!=soft_clones.end()){auto x=s->second[(index<7?2:q)*7+index%7];if(x.handle){replacement=x;thin_active=1;}}
        if(index<7){auto t=thin_clones.find(p.handle);if(t!=thin_clones.end()){auto x=t->second[index];if(x.handle){replacement=x;thin_active=1;}}}
        if(level==2){
            auto a=strong_native.find(p.handle);if(a!=strong_native.end()){auto x=a->second[(index<7?2:q)*7+index%7];if(x.handle){replacement=x;thin_active=2;}}
            if(index<7){auto t=strong_clones.find(p.handle);if(t!=strong_clones.end()){auto x=t->second[index];if(x.handle){replacement=x;thin_active=2;}}}
        }
    }
    if(replacement.handle) {
        internal=true; cl->bind_pipeline(stages,replacement); internal=false;
        
    }
    if(shader_hash) {
        std::lock_guard<std::mutex> g(guard);
        const uint64_t key=shader_hash ^ (uint64_t(index+1+q*16+(level*80))*0x9e3779b97f4a7c15ull);
        if(logfile && logged_binds.insert(key).second) {
            fprintf(logfile,"MB bind hash=%016llx mode=%s shutter=%d samples=%d soft=%d thin_active=%d replacement=%d\n",(unsigned long long)shader_hash,index<7?"Vector":"Original",steps[index%7],index<7?32:qualities[q],level,thin_active,replacement.handle!=0);
            fflush(logfile);
        }
    }
}
// Record submitted draw/dispatch commands, not GPU completion. Re-evaluate
// a previously bound lighting PSO if UI changed since the bind.
static void light_call(command_list *cl,bool compute){
    if(internal)return;
    pipeline target{};pipeline_stage stages{};bool rebind=false;
    {
        std::lock_guard<std::mutex> lock(guard);
        auto i=light_recorded.find(cl);if(i==light_recorded.end())return;
        auto &r=compute?i->second.cs:i->second.ps;
        if(!r.original.handle)return;
        auto it=light_clones.find(r.original.handle);if(it==light_clones.end())return;
        auto &s=it->second;int v,g;bool test;
        auto chosen=select_light(cl->get_device(),s,v,g,test);
        if(r.v!=v||r.g!=g||r.test!=test||r.bound.handle!=chosen.handle){
            target=chosen.handle?chosen:r.original;stages=r.stages;rebind=true;
            r.bound=chosen;r.v=v;r.g=g;r.test=test;
            if(logfile){fprintf(logfile,"Lighting reselect %016llx value=%d grade=%d test=%d replacement=%d\n",(unsigned long long)s.hash,lighting::display_value(s.kind,v),g,test?1:0,chosen.handle!=0);fflush(logfile);}
        }
        light_state[s.kind].store(chosen.handle?2:(!test&&lighting::is_native(s.kind,v)&&g==0?1:0),std::memory_order_relaxed);
        unsigned n=light_calls[s.kind].fetch_add(1,std::memory_order_relaxed);
        unsigned m=chosen.handle?light_modified_calls[s.kind].fetch_add(1,std::memory_order_relaxed):0;
        if(logfile&&(!n||(chosen.handle&&!m))){
            fprintf(logfile,"Lighting command %016llx type=%s value=%d grade=%d test=%d replacement=%d\n",(unsigned long long)s.hash,compute?"dispatch":"draw",lighting::display_value(s.kind,v),g,test?1:0,chosen.handle!=0);fflush(logfile);
        }
    }
    if(rebind){internal=true;cl->bind_pipeline(stages,target);internal=false;}
}
static bool light_draw(command_list *cl,uint32_t vertices,uint32_t instances,uint32_t,uint32_t){if(!internal)ca_use(cl,false,"draw",vertices,instances,0);light_call(cl,false);return false;}
static bool light_indexed(command_list *cl,uint32_t indices,uint32_t instances,uint32_t,int32_t,uint32_t){if(!internal)ca_use(cl,false,"indexed",indices,instances,0);light_call(cl,false);return false;}
static bool light_dispatch(command_list *cl,uint32_t x,uint32_t y,uint32_t z){if(!internal)ca_use(cl,true,"dispatch",x,y,z);light_call(cl,true);return false;}
static bool light_indirect(command_list *cl,indirect_command t,resource,uint64_t,uint32_t,uint32_t){
    if(t==indirect_command::dispatch){if(!internal)ca_use(cl,true,"indirect",0,0,0);light_call(cl,true);}
    else if(t==indirect_command::draw||t==indirect_command::draw_indexed){if(!internal)ca_use(cl,false,"indirect",0,0,0);light_call(cl,false);}
    return false;
}
static void on_reset(command_list *cl) { fps_limiter::reset(cl); std::lock_guard<std::mutex> g(guard); mb_bound.erase(cl);light_recorded.erase(cl);ca_bound.erase(cl); }
static void on_layout(device *dev,uint32_t n,const pipeline_layout_param *p,pipeline_layout layout) {
    if(dev->get_api()!=device_api::d3d12) return;
    std::lock_guard<std::mutex> g(guard); if(!logfile) return;
    for(uint32_t i=0;i<n;++i) {
        fprintf(logfile,"layout=%016llx param=%u type=%u",(unsigned long long)layout.handle,i,(unsigned)p[i].type);
        if(p[i].type==pipeline_layout_param_type::push_constants) {
            auto &r=p[i].push_constants; fprintf(logfile," root_constants reg=%u space=%u count=%u",r.dx_register_index,r.dx_register_space,r.count);
        } else if(p[i].type==pipeline_layout_param_type::push_descriptors) {
            auto &r=p[i].push_descriptors; fprintf(logfile," root_descriptor reg=%u space=%u type=%u",r.dx_register_index,r.dx_register_space,(unsigned)r.type);
        } else if(p[i].type==pipeline_layout_param_type::descriptor_table) {
            for(uint32_t j=0;j<p[i].descriptor_table.count;++j) { auto &r=p[i].descriptor_table.ranges[j]; fprintf(logfile," range(reg=%u space=%u type=%u binding=%u count=%u)",r.dx_register_index,r.dx_register_space,(unsigned)r.type,r.binding,r.count); }
        } else if(p[i].type==pipeline_layout_param_type::descriptor_table_with_flags || p[i].type==pipeline_layout_param_type::push_descriptors_with_ranges_and_flags) {
            for(uint32_t j=0;j<p[i].descriptor_table_with_flags.count;++j) { auto &r=p[i].descriptor_table_with_flags.ranges[j]; fprintf(logfile," range(reg=%u space=%u type=%u binding=%u count=%u)",r.dx_register_index,r.dx_register_space,(unsigned)r.type,r.binding,r.count); }
        }
        fprintf(logfile,"\n");
    }
    fflush(logfile);
}
static void binding(command_list *cl,pipeline_layout l,uint32_t param,const char *kind,uint32_t first,uint32_t count) {
    if(cl->get_device()->get_api()!=device_api::d3d12) return;
    std::lock_guard<std::mutex> g(guard);
    if(!logfile || binding_lines>=128 || (!mb_layouts.count(l.handle) && !mb_bound.count(cl))) return;
    ++binding_lines; fprintf(logfile,"MB binding %s layout=%016llx param=%u first=%u count=%u\n",kind,(unsigned long long)l.handle,param,first,count); fflush(logfile);
}
static void on_constants(command_list *cl,shader_stage,pipeline_layout l,uint32_t param,uint32_t first,uint32_t count,const void*) { binding(cl,l,param,"constants",first,count); }
static void on_descriptors(command_list *cl,shader_stage,pipeline_layout l,uint32_t param,const descriptor_table_update &u) { binding(cl,l,param,"push_descriptors",u.binding,u.count); }
static void on_tables(command_list *cl,shader_stage,pipeline_layout l,uint32_t first,uint32_t count,const descriptor_table*,uint32_t,const uint32_t*) { binding(cl,l,first,"tables",first,count); }
extern "C" __declspec(dllexport) const char *NAME="F125 Enhanced v0.4.23 fine live colour experiment";
extern "C" __declspec(dllexport) const char *DESCRIPTION="Native CAS bypass and experimental Vector Motion Blur";
extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon,HMODULE runtime) {
    if(!reshade::register_addon(addon,runtime)) return false;
    fopen_s(&logfile,"F125Enhanced.log","w");
    ca_probe=GetPrivateProfileIntA("Diagnostics","ChromaticProbe",1,".\\F125Enhanced.ini")!=0;
    if(ca_probe)CreateDirectoryA("F125CAProbe",nullptr);
    if(logfile)fprintf(logfile,"CA probe enabled=%d max_bytes=%zu\n",ca_probe?1:0,ca_limit);
    const bool dxc_ready=native_shutter::init(addon);
    if(logfile){fprintf(logfile,"Native shutter DXC runtime: %s\n",dxc_ready?"loaded":"unavailable; original fallback");fflush(logfile);}
    poll_controls();
    lighting::load_custom();lighting::custom_bloom=lighting::values[lighting::Bloom].load();
    reshade::register_overlay("F125 Enhanced",overlay);
    reshade::register_event<reshade::addon_event::execute_command_list>(fps_limiter::execute);
    reshade::register_event<reshade::addon_event::execute_secondary_command_list>(fps_limiter::secondary);
    reshade::register_event<reshade::addon_event::destroy_command_queue>(fps_limiter::destroy_queue);
    reshade::register_event<reshade::addon_event::destroy_swapchain>(fps_limiter::destroy_swapchain);
    reshade::register_event<reshade::addon_event::present>(fps_limiter::present);
    reshade::register_event<reshade::addon_event::create_pipeline>(on_create);
    reshade::register_event<reshade::addon_event::init_pipeline>(on_pipeline);
    reshade::register_event<reshade::addon_event::destroy_pipeline>(on_destroy_pipeline);
    reshade::register_event<reshade::addon_event::bind_pipeline>(on_bind);
    reshade::register_event<reshade::addon_event::draw>(light_draw);
    reshade::register_event<reshade::addon_event::draw_indexed>(light_indexed);
    reshade::register_event<reshade::addon_event::dispatch>(light_dispatch);
    reshade::register_event<reshade::addon_event::draw_or_dispatch_indirect>(light_indirect);
    reshade::register_event<reshade::addon_event::reset_command_list>(on_reset);
    reshade::register_event<reshade::addon_event::destroy_command_list>(on_reset);
    reshade::register_event<reshade::addon_event::init_pipeline_layout>(on_layout);
    reshade::register_event<reshade::addon_event::push_constants>(on_constants);
    reshade::register_event<reshade::addon_event::push_descriptors>(on_descriptors);
    reshade::register_event<reshade::addon_event::bind_descriptor_tables>(on_tables);
    return true;
}
extern "C" __declspec(dllexport) void AddonUninit(HMODULE addon,HMODULE runtime) {
    reshade::unregister_overlay("F125 Enhanced",overlay);
    reshade::unregister_event<reshade::addon_event::present>(fps_limiter::present);
    reshade::unregister_event<reshade::addon_event::destroy_swapchain>(fps_limiter::destroy_swapchain);
    reshade::unregister_event<reshade::addon_event::destroy_command_queue>(fps_limiter::destroy_queue);
    reshade::unregister_event<reshade::addon_event::execute_secondary_command_list>(fps_limiter::secondary);
    reshade::unregister_event<reshade::addon_event::execute_command_list>(fps_limiter::execute);
    reshade::unregister_event<reshade::addon_event::bind_descriptor_tables>(on_tables);
    reshade::unregister_event<reshade::addon_event::push_descriptors>(on_descriptors);
    reshade::unregister_event<reshade::addon_event::push_constants>(on_constants);
    reshade::unregister_event<reshade::addon_event::init_pipeline_layout>(on_layout);
    reshade::unregister_event<reshade::addon_event::destroy_command_list>(on_reset);
    reshade::unregister_event<reshade::addon_event::reset_command_list>(on_reset);
    reshade::unregister_event<reshade::addon_event::draw>(light_draw);
    reshade::unregister_event<reshade::addon_event::draw_indexed>(light_indexed);
    reshade::unregister_event<reshade::addon_event::dispatch>(light_dispatch);
    reshade::unregister_event<reshade::addon_event::draw_or_dispatch_indirect>(light_indirect);
    reshade::unregister_event<reshade::addon_event::bind_pipeline>(on_bind);
    reshade::unregister_event<reshade::addon_event::destroy_pipeline>(on_destroy_pipeline);
    reshade::unregister_event<reshade::addon_event::init_pipeline>(on_pipeline);
    reshade::unregister_event<reshade::addon_event::create_pipeline>(on_create);
    { std::lock_guard<std::mutex> g(guard); if(logfile) fclose(logfile); logfile=nullptr; mb_pipelines.clear(); mb_bound.clear(); mb_layouts.clear(); ca_pipelines.clear();ca_bound.clear();ca_dumped.clear();ca_used.clear();ca_bytes=0; binding_lines=0; }
    native_shutter::shutdown();
    reshade::unregister_addon(addon,runtime);
}
