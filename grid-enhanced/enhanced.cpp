#define ImTextureID ImU64
#include <imgui.h>
#include <reshade.hpp>
#include <windows.h>
#include <d3dcompiler.h>
#include <atomic>
#include <mutex>
#include <unordered_map>
#include <cstdio>
#include "dxbc_patch.hpp"
#include "upscaler.hpp"
using namespace reshade::api;
static_assert(RESHADE_API_VERSION==20);
namespace {
constexpr int shutter_steps[]={0,25,50,75,100,150,200};
constexpr int bloom_steps[]={0,50,75,100,125,150,200,250,300,400,600,800};
constexpr int grade_count=11, bloom_count=12;
constexpr int wb_steps[]={0,4000,4500,5000,5500,6000,6500,7000,7500,8000,8500,9000,9500,10000};
constexpr int wb_count=sizeof(wb_steps)/sizeof(wb_steps[0]);
constexpr int presets[7][3]={{3,3,3},{3,3,3},{3,3,3},{3,3,3},{8,5,2},{9,6,3},{5,5,3}};
std::atomic<int> shutter{2},bloom{3},grade{0},radius{3},threshold{3},white_balance{0},vector_mode{0},sharpen{0};
std::atomic<unsigned> mb_ready{0},sharp_ready{0},radius_ready{0},threshold_ready{0},wb_ready{0};
std::mutex mutex;
struct variants{int kind=0;std::array<pipeline,grade_count*bloom_count> p{};};
std::unordered_map<uint64_t,variants> sets;
thread_local bool internal=false;
FILE* grid_logfile=nullptr;
constexpr const char* ini=".\\GRIDLegendsEnhanced.ini";
int nearest(int n,const int* a,int size){int j=0;for(int i=1;i<size;i++)if(abs(a[i]-n)<abs(a[j]-n))j=i;return j;}
void save(const char*key,int v){char s[16];snprintf(s,sizeof(s),"%d",v);WritePrivateProfileStringA("Graphics",key,s,ini);}
void overlay(effect_runtime*){
 int s=shutter.load(),b=bloom.load(),g=grade.load();
 char sl[32],bl[32];snprintf(sl,sizeof(sl),"%d%%%%",shutter_steps[s]);snprintf(bl,sizeof(bl),"%d%%%%",bloom_steps[b]);
 ImGui::TextUnformatted("Native graphics — experimental v0.4.1");
 int vm=vector_mode.load(),sh=sharpen.load();
 if(ImGui::Combo("Motion blur",&vm,"Original\0Vector Quality (16)\0Vector Performance (8)\0")){vector_mode.store(vm);save("Vector",vm);}
 char sf[16];snprintf(sf,sizeof(sf),"%d%%%%",sh*10);
 if(ImGui::SliderInt("Custom sharpening",&sh,0,20,sf)){sharpen.store(sh);save("Sharpening",sh*10);}
 ImGui::Text("Vector variants: %u | Sharpen variants: %u",mb_ready.load(),sharp_ready.load());
 if(ImGui::SliderInt("Shutter speed",&s,0,6,sl)){shutter.store(s);save("ShutterSpeed",shutter_steps[s]);}
 if(ImGui::SliderInt("Bloom intensity",&b,0,11,bl)){bloom.store(b);save("Bloom",bloom_steps[b]);}
 const char* grade_names="Original\0Cold Motorsport\0Rockport 2005\0Natural Broadcast\0Cinematic Golden Hour\0Cinematic Night\0Realistic Rain\0";
 if(g>=7)g=0;
 if(ImGui::Combo("Apply visual preset",&g,grade_names)){grade.store(g);bloom.store(presets[g][0]);radius.store(presets[g][1]);threshold.store(presets[g][2]);save("Grade",g);save("Bloom",bloom_steps[presets[g][0]]);save("Radius",bloom_steps[presets[g][1]]);save("Threshold",bloom_steps[presets[g][2]]);}
 const char* all_grades="Original\0Cold Motorsport\0Rockport 2005\0Natural Broadcast\0Cinematic Golden Hour\0Cinematic Night\0Realistic Rain\0Counter-tint 25%\0Counter-tint 50%\0Counter-tint 75%\0Counter-tint 100%\0";
 g=grade.load();if(ImGui::Combo("Colour grade",&g,all_grades)){grade.store(g);save("Grade",g);}
 int neutral=g>=7?g-6:0;
 if(ImGui::SliderInt("Warm tint compensation",&neutral,0,4,"")){g=neutral?neutral+6:0;grade.store(g);save("Grade",g);}
 ImGui::SameLine();ImGui::Text("%d%%",neutral*25);
 int w=white_balance.load();char wl[24];if(w)snprintf(wl,sizeof(wl),"%d K",wb_steps[w]);else snprintf(wl,sizeof(wl),"Native");
 if(ImGui::SliderInt("Native LUT white balance",&w,0,wb_count-1,wl)){white_balance.store(w);save("WhiteBalance",wb_steps[w]);}
 ImGui::Text("White balance variants: %u (independent of preset)",wb_ready.load());
 ImGui::TextUnformatted("Counter-tint replaces grade only. White balance may require a LUT refresh / scene change.");
 int r=radius.load(),t=threshold.load();char rl[32],tl[32];snprintf(rl,sizeof(rl),"%d%%%%",bloom_steps[r]);snprintf(tl,sizeof(tl),"%d%%%%",bloom_steps[t]);
 if(ImGui::SliderInt("Bloom radius (sigma)",&r,1,9,rl)){radius.store(r);save("Radius",bloom_steps[r]);}
 if(ImGui::SliderInt("Bloom threshold",&t,1,9,tl)){threshold.store(t);save("Threshold",bloom_steps[t]);}
 ImGui::Text("Radius variants: %u | Threshold variants: %u",radius_ready.load(),threshold_ready.load());
 ImGui::TextUnformatted("Grade is RGB balance preview; streaks, lens flare, AO and fog not yet mapped.");
 if(ImGui::Button("Restore defaults")){shutter.store(2);bloom.store(3);radius.store(3);threshold.store(3);white_balance.store(0);save("WhiteBalance",0);grade.store(0);save("Radius",100);save("Threshold",100);vector_mode.store(0);sharpen.store(0);save("Vector",0);save("Sharpening",0);save("ShutterSpeed",50);save("Bloom",100);save("Grade",0);}
 ImGui::TextUnformatted("Original = stock sampling; Vector = native velocity, 8/16 taps. Missing variants fall back to stock.");
 ImGui::Separator();
 ImGui::TextUnformatted("Temporal upscaling (experimental)");
 int backend=grid_upscale::mode();
 if(ImGui::Combo("XeSS backend",&backend,"Native XeSS\0DLSS Super Resolution\0"))grid_upscale::set_mode(backend);
 const char* states[]={"hook unavailable","waiting / native XeSS","DLSS active","XeSS fallback","DLSS error"};
 ImGui::Text("Status: %s",states[grid_upscale::state()]);
 ImGui::Text("Render %ux%u -> %ux%u",grid_upscale::input_width(),grid_upscale::input_height(),grid_upscale::output_width(),grid_upscale::output_height());
 ImGui::Text("DLSS evaluations: %u",grid_upscale::evaluated());
 ImGui::TextUnformatted("Select XeSS in game; quality follows native resolution.");
 if(grid_upscale::needs_restart())ImGui::TextUnformatted("Restart required after error / unsupported resize.");
}
void init_pipeline(device*dev,pipeline_layout layout,uint32_t count,const pipeline_subobject*subs,pipeline orig){
 if(internal||dev->get_api()!=device_api::d3d12||!subs)return;
 for(uint32_t i=0;i<count;i++){
  if((subs[i].type!=pipeline_subobject_type::compute_shader&&subs[i].type!=pipeline_subobject_type::pixel_shader)||subs[i].count!=1||!subs[i].data)continue;
  auto d=*static_cast<const shader_desc*>(subs[i].data);if(!d.code||!d.code_size)continue;
  auto h=grid::fnv(d.code,d.code_size);bool mb=h==0xbbd6b5af64984179ull, sharp=h==0xb26c5d68456ea670ull;int bk=grid::bloom_kind(h);bool wb=h==0x9dcf875c1b898c0full;if(!mb&&!sharp&&!wb&&bk<0&&h!=0x95ba586eec699442ull)continue;
  variants v;v.kind=mb?1:sharp?2:wb?6:bk>=0?bk:0;std::vector<pipeline_subobject> copy(subs,subs+count);internal=true;int ok=0,attempted=0;
  for(int k=0;k<(mb?21:sharp?21:wb?wb_count:bk>=0?10:grade_count*bloom_count);k++){
   int s=mb?k%7:2,b=mb||sharp||wb||bk>=0?3:k%12,g=mb||sharp||wb||bk>=0?0:k/12;
   if(wb&&k==0)continue;
   if(bk>=0&&(k==0||k==3))continue;
   if(!wb&&bk<0&&!sharp&&s==2&&b==3&&g==0&&(!mb||k<7))continue;
   if(sharp&&k==10)continue; // 100% is stock copy kernel
   ++attempted;
   auto bytes=grid::patch(d.code,d.code_size,mb,shutter_steps[s]/50.f,bloom_steps[b]/100.f,g,mb?k/7:0,sharp?k/10.f:-1.f,bk,bk>=0?bloom_steps[k]/100.f:1.f,wb?float(wb_steps[k]):0.f);
   if(bytes.empty())continue;
   ID3DBlob* dis=nullptr;HRESULT hr=D3DDisassemble(bytes.data(),bytes.size(),0,nullptr,&dis);if(dis)dis->Release();if(FAILED(hr))continue;
   shader_desc replacement=d;replacement.code=bytes.data();replacement.code_size=bytes.size();replacement.entry_point=nullptr;copy[i].data=&replacement;
   if(dev->create_pipeline(layout,count,copy.data(),&v.p[k])){++ok;if(mb&&k>=7)++mb_ready;if(sharp)++sharp_ready;if(bk==3||bk==4)++radius_ready;if(bk==5)++threshold_ready;if(wb)++wb_ready;}else v.p[k]={};
  }
  internal=false;
  std::lock_guard<std::mutex> lock(mutex);sets[orig.handle]=v;
  if(grid_logfile){fprintf(grid_logfile,"[grid] %016llx variants %d/%d; original retained\n",(unsigned long long)h,ok,attempted);fflush(grid_logfile);}break;
 }
}
void destroy_pipeline(device*dev,pipeline p){
 if(internal)return;variants v;
 {std::lock_guard<std::mutex>lock(mutex);auto i=sets.find(p.handle);if(i==sets.end())return;v=i->second;sets.erase(i);}
 internal=true;for(auto x:v.p)if(x.handle)dev->destroy_pipeline(x);internal=false;
}
void bind(command_list*cl,pipeline_stage stages,pipeline p){
 if(internal||cl->get_device()->get_api()!=device_api::d3d12||!(uint32_t(stages)&(uint32_t(pipeline_stage::compute_shader)|uint32_t(pipeline_stage::pixel_shader))))return;
 pipeline target{};
 {std::lock_guard<std::mutex>lock(mutex);auto i=sets.find(p.handle);if(i==sets.end())return;auto& v=i->second;int index=v.kind==1?shutter.load()+7*vector_mode.load():v.kind==2?sharpen.load():v.kind==3||v.kind==4?radius.load():v.kind==5?threshold.load():v.kind==6?white_balance.load():grade.load()*12+bloom.load();target=v.p[index];if(!target.handle&&v.kind==1&&index>=7)target=v.p[index%7];}
 if(target.handle){internal=true;cl->bind_pipeline(stages,target);internal=false;}
}
}
extern "C" __declspec(dllexport) const char* NAME="GRID Legends Enhanced v0.4.1";
extern "C" __declspec(dllexport) const char* DESCRIPTION="Native compute shader shutter, bloom and atmospheric tint experiments";
extern "C" __declspec(dllexport) bool AddonInit(HMODULE a,HMODULE r){
 if(!reshade::register_addon(a,r))return false;
 fopen_s(&grid_logfile,"GRIDLegendsEnhanced.log","w");
 shutter.store(nearest(GetPrivateProfileIntA("Graphics","ShutterSpeed",50,ini),shutter_steps,7));
 bloom.store(nearest(GetPrivateProfileIntA("Graphics","Bloom",100,ini),bloom_steps,12));
 radius.store(std::clamp(nearest(GetPrivateProfileIntA("Graphics","Radius",100,ini),bloom_steps,12),1,9));
 threshold.store(std::clamp(nearest(GetPrivateProfileIntA("Graphics","Threshold",100,ini),bloom_steps,12),1,9));
 grade.store(std::clamp(int(GetPrivateProfileIntA("Graphics","Grade",0,ini)),0,grade_count-1));
 white_balance.store(nearest(GetPrivateProfileIntA("Graphics","WhiteBalance",0,ini),wb_steps,wb_count));
 vector_mode.store(GetPrivateProfileIntA("Graphics","Vector",0,ini)%3u);
 sharpen.store(std::clamp(int(GetPrivateProfileIntA("Graphics","Sharpening",0,ini))/10,0,20));
 grid_upscale::init();
 reshade::register_overlay("GRID Legends Enhanced",overlay);
 reshade::register_event<reshade::addon_event::init_pipeline>(init_pipeline);
 reshade::register_event<reshade::addon_event::destroy_pipeline>(destroy_pipeline);
 reshade::register_event<reshade::addon_event::bind_pipeline>(bind);
 return true;
}
extern "C" __declspec(dllexport) void AddonUninit(HMODULE a,HMODULE r){
 grid_upscale::shutdown();
 reshade::unregister_overlay("GRID Legends Enhanced",overlay);
 reshade::unregister_event<reshade::addon_event::bind_pipeline>(bind);
 reshade::unregister_event<reshade::addon_event::destroy_pipeline>(destroy_pipeline);
 reshade::unregister_event<reshade::addon_event::init_pipeline>(init_pipeline);
 if(grid_logfile){fclose(grid_logfile);grid_logfile=nullptr;}reshade::unregister_addon(a,r);
}
