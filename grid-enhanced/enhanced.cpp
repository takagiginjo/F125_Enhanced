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
constexpr int bloom_steps[]={0,50,100,150,200,300};
std::atomic<int> shutter{2},bloom{2},grade{0};
std::mutex mutex;
struct variants{bool mb=false;std::array<pipeline,18> p{};};
std::unordered_map<uint64_t,variants> sets;
thread_local bool internal=false;
FILE* grid_logfile=nullptr;
constexpr const char* ini=".\\GRIDLegendsEnhanced.ini";
int nearest(int n,const int* a,int size){int j=0;for(int i=1;i<size;i++)if(abs(a[i]-n)<abs(a[j]-n))j=i;return j;}
void save(const char*key,int v){char s[16];snprintf(s,sizeof(s),"%d",v);WritePrivateProfileStringA("Graphics",key,s,ini);}
void overlay(effect_runtime*){
 int s=shutter.load(),b=bloom.load(),g=grade.load();
 char sl[32],bl[32];snprintf(sl,sizeof(sl),"%d%%%%",shutter_steps[s]);snprintf(bl,sizeof(bl),"%d%%%%",bloom_steps[b]);
 ImGui::TextUnformatted("Native graphics — experimental v0.2");
 if(ImGui::SliderInt("Shutter speed",&s,0,6,sl)){shutter.store(s);save("ShutterSpeed",shutter_steps[s]);}
 if(ImGui::SliderInt("Bloom intensity",&b,0,5,bl)){bloom.store(b);save("Bloom",bloom_steps[b]);}
 if(ImGui::Combo("Atmosphere",&g,"Original\0Cold Motorsport\0Rockport 2005 (tint preview)\0")){grade.store(g);save("Grade",g);}
 if(ImGui::Button("Restore defaults")){shutter.store(2);bloom.store(2);grade.store(0);save("ShutterSpeed",50);save("Bloom",100);save("Grade",0);}
 ImGui::TextUnformatted("Native sample count retained. Missing variants fall back to stock.");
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
  if(subs[i].type!=pipeline_subobject_type::compute_shader||subs[i].count!=1||!subs[i].data)continue;
  auto d=*static_cast<const shader_desc*>(subs[i].data);if(!d.code||!d.code_size)continue;
  auto h=grid::fnv(d.code,d.code_size);bool mb=h==0xbbd6b5af64984179ull;if(!mb&&h!=0x95ba586eec699442ull)continue;
  variants v;v.mb=mb;std::vector<pipeline_subobject> copy(subs,subs+count);internal=true;int ok=0,attempted=0;
  for(int k=0;k<(mb?7:18);k++){
   int s=mb?k:2,b=mb?2:k%6,g=mb?0:k/6;if(s==2&&b==2&&g==0)continue;++attempted;
   auto bytes=grid::patch(d.code,d.code_size,mb,shutter_steps[s]/50.f,bloom_steps[b]/100.f,g);
   if(bytes.empty())continue;
   ID3DBlob* dis=nullptr;HRESULT hr=D3DDisassemble(bytes.data(),bytes.size(),0,nullptr,&dis);if(dis)dis->Release();if(FAILED(hr))continue;
   shader_desc replacement=d;replacement.code=bytes.data();replacement.code_size=bytes.size();replacement.entry_point=nullptr;copy[i].data=&replacement;
   if(dev->create_pipeline(layout,count,copy.data(),&v.p[k]))++ok;else v.p[k]={};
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
 if(internal||cl->get_device()->get_api()!=device_api::d3d12||!(uint32_t(stages)&uint32_t(pipeline_stage::compute_shader)))return;
 pipeline target{};
 {std::lock_guard<std::mutex>lock(mutex);auto i=sets.find(p.handle);if(i==sets.end())return;target=i->second.p[i->second.mb?shutter.load():grade.load()*6+bloom.load()];}
 if(target.handle){internal=true;cl->bind_pipeline(stages,target);internal=false;}
}
}
extern "C" __declspec(dllexport) const char* NAME="GRID Legends Enhanced v0.2";
extern "C" __declspec(dllexport) const char* DESCRIPTION="Native compute shader shutter, bloom and atmospheric tint experiments";
extern "C" __declspec(dllexport) bool AddonInit(HMODULE a,HMODULE r){
 if(!reshade::register_addon(a,r))return false;
 fopen_s(&grid_logfile,"GRIDLegendsEnhanced.log","w");
 shutter.store(nearest(GetPrivateProfileIntA("Graphics","ShutterSpeed",50,ini),shutter_steps,7));
 bloom.store(nearest(GetPrivateProfileIntA("Graphics","Bloom",100,ini),bloom_steps,6));
 grade.store(std::clamp(int(GetPrivateProfileIntA("Graphics","Grade",0,ini)),0,2));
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
