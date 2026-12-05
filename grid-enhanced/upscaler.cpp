#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <MinHook.h>
#include <xess/xess_d3d12.h>
#include <nvsdk_ngx.h>
#include <atomic>
#include <mutex>
#include <unordered_map>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include "upscaler.hpp"
using Microsoft::WRL::ComPtr;
namespace grid_upscale {
namespace {
std::mutex lock;
std::atomic<int> enabled{0},status{0};
std::atomic<unsigned> inw{0},inh{0},outw{0},outh{0},frames{0};
std::atomic<bool> restart_required{false};
FILE* log_file=nullptr;
HMODULE module=nullptr;
void* targets[3]{};
bool mh_owned=false, hooked=false, ngx_ready=false;
ComPtr<ID3D12Device> device;
std::wstring game_path;
constexpr char ini[]=".\\GRIDLegendsEnhanced.ini";
decltype(&xessD3D12Execute) real_execute=nullptr;
decltype(&xessD3D12Init) real_init=nullptr;
decltype(&xessDestroyContext) real_destroy=nullptr;
decltype(&xessD3D12GetInitParams) get_init=nullptr;
decltype(&xessGetVelocityScale) get_velocity=nullptr;
decltype(&xessGetJitterScale) get_jitter=nullptr;
decltype(&xessGetVersion) get_version=nullptr;
struct Context {
 NVSDK_NGX_Handle* feature=nullptr;
 NVSDK_NGX_Parameter* params=nullptr;
 unsigned w=0,h=0,ow=0,oh=0,flags=0,quality=0;
 bool failed=false, used_dlss=false, logged=false;
};
std::unordered_map<xess_context_handle_t,Context> contexts;
void release(Context& c){
 if(c.feature)NVSDK_NGX_D3D12_ReleaseFeature(c.feature);
 if(c.params)NVSDK_NGX_D3D12_DestroyParameters(c.params);
 c={};
}
void report(const char* msg,long code=0){
 if(log_file){fprintf(log_file,"[ngx] %s (0x%08lx)\n",msg,static_cast<unsigned long>(code));fflush(log_file);}
}
bool ok(NVSDK_NGX_Result r){return r==NVSDK_NGX_Result_Success;}
bool init_ngx(ID3D12GraphicsCommandList* cl){
 ComPtr<ID3D12Device> dev;
 if(FAILED(cl->GetDevice(IID_PPV_ARGS(&dev))))return false;
 if(ngx_ready)return device.Get()==dev.Get();
 // Own project identifier; no application-ID spoof or vendor impersonation.
 NVSDK_NGX_FeatureCommonInfo info{};
 auto r=NVSDK_NGX_D3D12_Init_with_ProjectID("fc935845-6b55-4e37-92db-1cfc98bc68ec",NVSDK_NGX_ENGINE_TYPE_CUSTOM,"GRID Enhanced 0.2",game_path.c_str(),dev.Get(),&info);
 report("NGX init",r);
 if(!ok(r))return false;
 device=dev;ngx_ready=true;
 return true;
}
bool rect(ID3D12Resource* r,xess_coord_t b,unsigned w,unsigned h){
 if(!r||!w||!h)return false;
 auto d=r->GetDesc();
 return d.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.SampleDesc.Count==1 &&
 d.DepthOrArraySize==1 && uint64_t(b.x)+w<=d.Width && uint64_t(b.y)+h<=d.Height;
}
void log_resource(const char* name,ID3D12Resource* p){
 if(!log_file)return;
 if(!p){fprintf(log_file," %s=null",name);return;}
 auto d=p->GetDesc();fprintf(log_file," %s=%llux%u/fmt%d/flags%x",name,(unsigned long long)d.Width,d.Height,int(d.Format),unsigned(d.Flags));
}
NVSDK_NGX_PerfQuality_Value quality(const xess_d3d12_init_params_t& i,unsigned w,unsigned h){
 if(w==i.outputResolution.x&&h==i.outputResolution.y)return NVSDK_NGX_PerfQuality_Value_DLAA;
 switch(i.qualitySetting){
 case XESS_QUALITY_SETTING_ULTRA_PERFORMANCE:return NVSDK_NGX_PerfQuality_Value_UltraPerformance;
 case XESS_QUALITY_SETTING_PERFORMANCE:return NVSDK_NGX_PerfQuality_Value_MaxPerf;
 case XESS_QUALITY_SETTING_BALANCED:return NVSDK_NGX_PerfQuality_Value_Balanced;
 default:return NVSDK_NGX_PerfQuality_Value_MaxQuality;
 }
}
xess_result_t hook_init(xess_context_handle_t h,const xess_d3d12_init_params_t* p){
 // XeSS documents that pending command lists must be complete before init.
 auto r=real_init(h,p);
 if(r==XESS_RESULT_SUCCESS){std::lock_guard<std::mutex> g(lock);auto it=contexts.find(h);if(it!=contexts.end()){release(it->second);contexts.erase(it);}}
 return r;
}
xess_result_t hook_destroy(xess_context_handle_t h){
 // Same quiescence contract as init; release feature before context teardown.
 {std::lock_guard<std::mutex> g(lock);auto it=contexts.find(h);if(it!=contexts.end()){release(it->second);contexts.erase(it);}}
 return real_destroy(h);
}
xess_result_t hook_execute(xess_context_handle_t h,ID3D12GraphicsCommandList* cl,const xess_d3d12_execute_params_t* p){
 if(!cl||!p)return real_execute(h,cl,p);
 std::lock_guard<std::mutex> g(lock);
 auto& c=contexts[h];
 auto native=[&](){
  status.store(enabled.load()?3:1);
  if(c.used_dlss){auto copy=*p;copy.resetHistory=1;c.used_dlss=false;return real_execute(h,cl,&copy);}
  return real_execute(h,cl,p);
 };
 xess_d3d12_init_params_t ip{};
 if(get_init(h,&ip)!=XESS_RESULT_SUCCESS)return native();
 unsigned w=p->inputWidth,hh=p->inputHeight,ow=ip.outputResolution.x,oh=ip.outputResolution.y;
 inw.store(w);inh.store(hh);outw.store(ow);outh.store(oh);
 float vx=1,vy=1,jx=1,jy=1;
 bool scales=get_velocity(h,&vx,&vy)==XESS_RESULT_SUCCESS&&get_jitter(h,&jx,&jy)==XESS_RESULT_SUCCESS;
 if(!c.logged){
  c.logged=true;
  if(log_file){fprintf(log_file,"[xess] input=%ux%u output=%ux%u quality=%d flags=0x%x velocity=%g,%g jitter_scale=%g,%g jitter=%g,%g exposure=%g reset=%u",w,hh,ow,oh,int(ip.qualitySetting),ip.initFlags,vx,vy,jx,jy,p->jitterOffsetX,p->jitterOffsetY,p->exposureScale,p->resetHistory);
  log_resource("color",p->pColorTexture);log_resource("mv",p->pVelocityTexture);log_resource("depth",p->pDepthTexture);log_resource("exposure",p->pExposureScaleTexture);log_resource("mask",p->pResponsivePixelMaskTexture);log_resource("output",p->pOutputTexture);fputc('\n',log_file);fflush(log_file);}
 }
 if(!enabled.load()||c.failed)return native();
 // No guessed depth, no dimension changes, no command-list type mismatch.
 // Old XeSS context flags are authoritative. A true depth texture is required.
 bool low=(ip.initFlags&XESS_INIT_FLAG_HIGH_RES_MV)==0;
 unsigned mw=low?w:ow,mh=low?hh:oh;
 auto fail=[&](const char* why){report(why);c.failed=true;return native();};
 if(!scales||!std::isfinite(vx)||!std::isfinite(vy)||!std::isfinite(jx)||!std::isfinite(jy)||!std::isfinite(p->jitterOffsetX)||!std::isfinite(p->jitterOffsetY)||!std::isfinite(p->exposureScale)||
  vx==0||vy==0||!w||!hh||!ow||!oh||w>ow||hh>oh||cl->GetType()!=D3D12_COMMAND_LIST_TYPE_DIRECT)return fail("unsupported scale/dimensions/list");
 if(!rect(p->pColorTexture,p->inputColorBase,w,hh)||!rect(p->pVelocityTexture,p->inputMotionVectorBase,mw,mh)||
  !rect(p->pDepthTexture,p->inputDepthBase,w,hh)||!rect(p->pOutputTexture,p->outputColorBase,ow,oh)||
  !(p->pOutputTexture->GetDesc().Flags&D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))return fail("unsupported resource contract");
 if(ip.initFlags&~0x1ffu)return fail("unknown XeSS flags");
 if((ip.initFlags&XESS_INIT_FLAG_EXPOSURE_SCALE_TEXTURE)&&!p->pExposureScaleTexture)return fail("exposure texture missing");
 if((ip.initFlags&XESS_INIT_FLAG_RESPONSIVE_PIXEL_MASK)&&!p->pResponsivePixelMaskTexture)return fail("responsive mask missing");
 unsigned flags=0;
 if(!(ip.initFlags&XESS_INIT_FLAG_LDR_INPUT_COLOR))flags|=NVSDK_NGX_DLSS_Feature_Flags_IsHDR;
 if(low)flags|=NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
 if(ip.initFlags&XESS_INIT_FLAG_INVERTED_DEPTH)flags|=NVSDK_NGX_DLSS_Feature_Flags_DepthInverted;
 if(ip.initFlags&XESS_INIT_FLAG_JITTERED_MV)flags|=NVSDK_NGX_DLSS_Feature_Flags_MVJittered;
 if(ip.initFlags&XESS_INIT_FLAG_ENABLE_AUTOEXPOSURE)flags|=NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
 auto q=quality(ip,w,hh);
 if(c.feature&&(c.w!=w||c.h!=hh||c.ow!=ow||c.oh!=oh||c.flags!=flags||c.quality!=unsigned(q))){
  restart_required.store(true);return fail("resolution/flags changed without XeSS reinit; restart required");
 }
 if(!c.feature){
  if(!init_ngx(cl))return fail("NGX unavailable");
  NVSDK_NGX_Parameter* cap=nullptr;
  auto r=NVSDK_NGX_D3D12_GetCapabilityParameters(&cap);
  int available=0;
  bool supported=ok(r)&&cap&&ok(cap->Get(NVSDK_NGX_Parameter_SuperSampling_Available,&available))&&available;
  if(cap)NVSDK_NGX_D3D12_DestroyParameters(cap);
  if(!supported)return fail("DLSS not available");
  r=NVSDK_NGX_D3D12_AllocateParameters(&c.params);
  if(!ok(r)||!c.params)return fail("parameter allocation failed");
  auto a=c.params;
  a->Set(NVSDK_NGX_Parameter_Width,w);a->Set(NVSDK_NGX_Parameter_Height,hh);
  a->Set(NVSDK_NGX_Parameter_OutWidth,ow);a->Set(NVSDK_NGX_Parameter_OutHeight,oh);
  a->Set(NVSDK_NGX_Parameter_PerfQualityValue,int(q));
  a->Set(NVSDK_NGX_Parameter_DLSS_Feature_Create_Flags,flags);
  a->Set(NVSDK_NGX_Parameter_CreationNodeMask,ip.creationNodeMask?ip.creationNodeMask:1u);
  a->Set(NVSDK_NGX_Parameter_VisibilityNodeMask,ip.visibleNodeMask?ip.visibleNodeMask:1u);
  a->Set(NVSDK_NGX_Parameter_DLSS_Enable_Output_Subrects,1);
  r=NVSDK_NGX_D3D12_CreateFeature(cl,NVSDK_NGX_Feature_SuperSampling,a,&c.feature);
  report("DLSS create",r);
  if(!ok(r)||!c.feature)return fail("feature creation failed");
  c.w=w;c.h=hh;c.ow=ow;c.oh=oh;c.flags=flags;c.quality=unsigned(q);
 }
 auto a=c.params;
 if(ip.initFlags&XESS_INIT_FLAG_USE_NDC_VELOCITY){vx*=float(mw)*.5f;vy*=float(mh)*-.5f;}
 a->Set(NVSDK_NGX_Parameter_Color,p->pColorTexture);
 a->Set(NVSDK_NGX_Parameter_MotionVectors,p->pVelocityTexture);
 a->Set(NVSDK_NGX_Parameter_Depth,p->pDepthTexture);
 a->Set(NVSDK_NGX_Parameter_Output,p->pOutputTexture);
 a->Set(NVSDK_NGX_Parameter_ExposureTexture,p->pExposureScaleTexture);
 a->Set(NVSDK_NGX_Parameter_DLSS_Input_Bias_Current_Color_Mask,p->pResponsivePixelMaskTexture);
 a->Set(NVSDK_NGX_Parameter_Jitter_Offset_X,p->jitterOffsetX*jx);
 a->Set(NVSDK_NGX_Parameter_Jitter_Offset_Y,p->jitterOffsetY*jy);
 a->Set(NVSDK_NGX_Parameter_MV_Scale_X,vx);a->Set(NVSDK_NGX_Parameter_MV_Scale_Y,vy);
 a->Set(NVSDK_NGX_Parameter_DLSS_Pre_Exposure,1.f);
 a->Set(NVSDK_NGX_Parameter_DLSS_Exposure_Scale,p->exposureScale>0?p->exposureScale:1.f);
 a->Set(NVSDK_NGX_Parameter_Reset,int(p->resetHistory||!c.used_dlss));
 a->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Width,w);
 a->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Height,hh);
 a->Set(NVSDK_NGX_Parameter_DLSS_Input_Color_Subrect_Base_X,p->inputColorBase.x);
 a->Set(NVSDK_NGX_Parameter_DLSS_Input_Color_Subrect_Base_Y,p->inputColorBase.y);
 a->Set(NVSDK_NGX_Parameter_DLSS_Input_Depth_Subrect_Base_X,p->inputDepthBase.x);
 a->Set(NVSDK_NGX_Parameter_DLSS_Input_Depth_Subrect_Base_Y,p->inputDepthBase.y);
 a->Set(NVSDK_NGX_Parameter_DLSS_Input_MV_SubrectBase_X,p->inputMotionVectorBase.x);
 a->Set(NVSDK_NGX_Parameter_DLSS_Input_MV_SubrectBase_Y,p->inputMotionVectorBase.y);
 a->Set(NVSDK_NGX_Parameter_DLSS_Output_Subrect_Base_X,p->outputColorBase.x);
 a->Set(NVSDK_NGX_Parameter_DLSS_Output_Subrect_Base_Y,p->outputColorBase.y);
 a->Set(NVSDK_NGX_Parameter_DLSS_Input_Bias_Current_Color_SubrectBase_X,p->inputResponsiveMaskBase.x);
 a->Set(NVSDK_NGX_Parameter_DLSS_Input_Bias_Current_Color_SubrectBase_Y,p->inputResponsiveMaskBase.y);
 auto r=NVSDK_NGX_D3D12_EvaluateFeature(cl,c.feature,a,nullptr);
 if(!ok(r)){
  // Do not record a second upscaler into a potentially partially modified list.
  report("DLSS evaluate failed; disable bridge and restart",r);c.failed=true;restart_required.store(true);status.store(4);return XESS_RESULT_ERROR_UNKNOWN;
 }
 c.used_dlss=true;status.store(2);
 unsigned frame=frames.fetch_add(1);if(frame==0||frame%600==0)report("DLSS evaluation recorded",r);
 return XESS_RESULT_SUCCESS;
}
template<class T> T resolve(const char* n){return reinterpret_cast<T>(GetProcAddress(module,n));}
template<class T> bool make_hook(int i,const char* name,T detour,T& original){
 targets[i]=reinterpret_cast<void*>(GetProcAddress(module,name));
 return targets[i]&&MH_CreateHook(targets[i],reinterpret_cast<void*>(detour),reinterpret_cast<void**>(&original))==MH_OK;
}
}
void init(){
 enabled.store(GetPrivateProfileIntA("Upscaler","DLSS",0,ini)!=0);
 fopen_s(&log_file,"GRIDLegendsUpscale.log","w");
 wchar_t exe[32768]{};
 auto len=GetModuleFileNameW(nullptr,exe,32768);
 if(!len||len>=32768){report("executable path unavailable");return;}
 auto path=std::filesystem::path(exe).parent_path();game_path=path.wstring();
 module=GetModuleHandleW(L"libxess.dll");
 if(!module)module=LoadLibraryExW((path/L"libxess.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
 if(!module){report("original libxess.dll not found");return;}
 get_init=resolve<decltype(get_init)>("xessD3D12GetInitParams");
 get_velocity=resolve<decltype(get_velocity)>("xessGetVelocityScale");get_jitter=resolve<decltype(get_jitter)>("xessGetJitterScale");get_version=resolve<decltype(get_version)>("xessGetVersion");
 xess_version_t version{};
 if(!get_init||!get_velocity||!get_jitter||!get_version||get_version(&version)!=XESS_RESULT_SUCCESS||version.major!=1){report("unsupported XeSS version or exports; original untouched");return;}
 if(log_file){fprintf(log_file,"[xess] version %u.%u.%u\n",version.major,version.minor,version.patch);fflush(log_file);}
 auto m=MH_Initialize();mh_owned=m==MH_OK;
 if(m!=MH_OK&&m!=MH_ERROR_ALREADY_INITIALIZED){report("hook library init failed",m);return;}
 if(make_hook(0,"xessD3D12Execute",hook_execute,real_execute)&&make_hook(1,"xessD3D12Init",hook_init,real_init)&&make_hook(2,"xessDestroyContext",hook_destroy,real_destroy)){
  bool ready=true;for(auto t:targets)if(MH_QueueEnableHook(t)!=MH_OK)ready=false;
  if(ready&&MH_ApplyQueued()==MH_OK){hooked=true;status.store(1);report("XeSS hooks ready");return;}
 }
 for(auto t:targets)if(t){MH_DisableHook(t);MH_RemoveHook(t);}
 report("hook installation failed");
}
void shutdown(){
 if(hooked)for(auto t:targets)if(t)MH_DisableHook(t);
 if(hooked)for(auto t:targets)if(t)MH_RemoveHook(t);
 if(mh_owned)MH_Uninitialize();
 // No manual unload of the addon during play; context destroy owns NGX cleanup.
 // At process shutdown the OS reclaims any still-live feature/device resources.
 if(log_file){fclose(log_file);log_file=nullptr;}
}
int mode(){return enabled.load();}
void set_mode(int v){enabled.store(v!=0);WritePrivateProfileStringA("Upscaler","DLSS",v?"1":"0",ini);}
int state(){return status.load();}
unsigned input_width(){return inw.load();}unsigned input_height(){return inh.load();}
unsigned output_width(){return outw.load();}unsigned output_height(){return outh.load();}
unsigned evaluated(){return frames.load();}
bool needs_restart(){return restart_required.load();}
}
