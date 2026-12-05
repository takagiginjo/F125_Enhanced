// Experimental renderer-side FOV preview. Offline single-player only.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define ImTextureID ImU64
#include <windows.h>
#include <d3d12.h>
#include <DirectXPackedVector.h>
#include <imgui.h>
#include <reshade.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
using namespace reshade::api;
namespace {
using Mat=std::array<float,16>;
constexpr size_t scene_bytes=10528, padded_bytes=10752, view_bytes=1184;
constexpr uint64_t pool_bytes=32ull*1024*1024;
constexpr float pi=3.14159265358979323846f;
std::atomic<int> offset_deg{15};
std::atomic<bool> armed_hotkeys{false};
std::atomic<uint64_t> until{0}, copies{0}, readable_copies{0}, matches{0}, rejected{0}, replaced{0}, allocation_failed{0};
std::mutex lock;
ID3D12Resource* pool=nullptr; // retained to process exit; slots are never overwritten
ID3D12Device* pool_device=nullptr; // non-owning identity; pool owns device
unsigned char* mapped=nullptr;
uint64_t used=0;
thread_local bool inside=false;
FILE* log_file=nullptr;
bool f6_was=false;
Mat get(const unsigned char* p,size_t at){Mat m{};memcpy(m.data(),p+at,64);return m;}
void put(unsigned char* p,size_t at,const Mat& m){memcpy(p+at,m.data(),64);}
float scalar(const unsigned char* p,size_t at){float v;memcpy(&v,p+at,4);return v;}
void scalar_put(unsigned char* p,size_t at,float v){memcpy(p+at,&v,4);}
bool finite(const Mat&m){for(float v:m)if(!std::isfinite(v)||std::abs(v)>1e8f)return false;return true;}
Mat mul(const Mat&a,const Mat&b){
 Mat c{};for(int i=0;i<4;++i)for(int j=0;j<4;++j){double v=0;for(int k=0;k<4;++k)v+=double(a[i*4+k])*b[k*4+j];c[i*4+j]=float(v);}return c;
}
Mat identity(){Mat m{};for(int i=0;i<4;++i)m[i*5]=1;return m;}
bool equal(const Mat&a,const Mat&b,float e=.003f){for(int i=0;i<16;++i)if(!std::isfinite(a[i])||!std::isfinite(b[i])||std::abs(a[i]-b[i])>e*(1+std::max(std::abs(a[i]),std::abs(b[i]))))return false;return true;}
bool inverse(const Mat&m,Mat&out){
 double a[4][8]{};for(int i=0;i<4;++i){for(int j=0;j<4;++j)a[i][j]=m[i*4+j];a[i][i+4]=1;}
 for(int c=0;c<4;++c){
  int pivot=c;for(int i=c+1;i<4;++i)if(std::abs(a[i][c])>std::abs(a[pivot][c]))pivot=i;
  if(!std::isfinite(a[pivot][c])||std::abs(a[pivot][c])<1e-12)return false;
  for(int j=0;j<8;++j)std::swap(a[c][j],a[pivot][j]);
  double d=a[c][c];for(auto&v:a[c])v/=d;
  for(int i=0;i<4;++i)if(i!=c){double k=a[i][c];for(int j=0;j<8;++j)a[i][j]-=k*a[c][j];}
 }
 for(int i=0;i<4;++i)for(int j=0;j<4;++j)out[i*4+j]=float(a[i][j+4]);return finite(out);
}
bool chase(const Mat&p,const Mat&nj){
 if(!finite(p)||!finite(nj))return false;
 const float x=nj[0],y=nj[5];
 if(x<.45f||x>1.8f||y<=0||std::abs(y/x-16.f/9.f)>.01f)return false;
 if(std::abs(nj[10])>.001f||std::abs(nj[11]+1)>.001f||std::abs(nj[14]-.2f)>.001f||std::abs(nj[15])>.0001f)return false;
 if(std::abs(nj[8])>.0001f||std::abs(nj[9])>.0001f)return false;
 for(int j:{1,2,3,4,6,7,12,13})if(std::abs(p[j])>.0001f||std::abs(nj[j])>.0001f)return false;
 for(int j:{0,5,10,11,14,15})if(std::abs(p[j]-nj[j])>.0001f)return false;
 return std::abs(p[8])<.05f&&std::abs(p[9])<.05f;
}
bool verify_half(const unsigned char* p,const Mat&old,bool&transpose){
 using namespace DirectX::PackedVector;
 for(bool t:{false,true}){
  bool ok=true;for(int i=0;i<16;++i){uint16_t h;memcpy(&h,p+i*2,2);float a=XMConvertHalfToFloat(h),b=old[t?(i%4)*4+i/4:i];if(!std::isfinite(a)||std::abs(a-b)>.004f*(1+std::abs(b))){ok=false;break;}}
  if(ok){transpose=t;return true;}
 }return false;
}
void write_half(unsigned char*p,const Mat&m,bool t){
 using namespace DirectX::PackedVector;
 for(int i=0;i<16;++i){uint16_t h=XMConvertFloatToHalf(m[t?(i%4)*4+i/4:i]);memcpy(p+i*2,&h,2);}
}
bool transform_view(unsigned char*p,int offset){
 Mat vp=get(p,0),vn=get(p,64),v01=get(p,128),vs=get(p,192),vsn=get(p,256),ps=get(p,320),ivp=get(p,384),v=get(p,448),iv=get(p,512),pr=get(p,576),nj=get(p,640),ip=get(p,704),in=get(p,768);
 if(!chase(pr,nj))return false;
 for(auto*m:{&vp,&vn,&v01,&vs,&vsn,&ps,&ivp,&v,&iv,&ip,&in})if(!finite(*m))return false;
 // Captured reflection gives row-major float4x4. Validate native relationships
 // before changing anything. Do not guess an unknown matrix convention.
 if(!equal(mul(v,pr),vp)||!equal(mul(v,nj),vn)||!equal(mul(v,iv),identity())||
    !equal(mul(pr,ip),identity())||!equal(mul(nj,in),identity())||!equal(mul(vp,ivp),identity(),.012f))return false;
 Mat ivn{};if(!inverse(vn,ivn))return false;
 bool half_transpose=false;if(!verify_half(p+912,ip,half_transpose))return false;
 for(size_t at=1040;at<1168;at+=4){
  if(at==1052||at==1068||at==1084||at==1100||at==1116||at==1132)continue;
  float z=scalar(p,at);if(!std::isfinite(z)||std::abs(z)>1e6f)return false;
 }
 const float old=2*std::atan(1/nj[0])*180/pi;
 const float target=std::clamp(old+offset,60.f,125.f);
 const float scale=(1/std::tan(target*pi/360))/nj[0];if(!std::isfinite(scale)||scale<.5f||scale>1.6f)return false;
 Mat newp=pr,newn=nj;newp[0]*=scale;newp[5]*=scale;newn[0]*=scale;newn[5]*=scale;
 Mat nip{},nin{},nivp{},nvp=mul(v,newp),nvn=mul(v,newn);
 if(!inverse(newp,nip)||!inverse(newn,nin)||!inverse(nvp,nivp))return false;
 // Preserve native screen-space/depth remap matrices by carrying their
 // existing clip-space transforms over to the new projection.
 Mat n01=mul(nvp,mul(ivp,v01)),nvs=mul(nvp,mul(ivp,vs)),nvsn=mul(nvn,mul(ivn,vsn)),nps=mul(newp,mul(ip,ps));
 for(auto*m:{&n01,&nvs,&nvsn,&nps,&nvp,&nvn,&nivp,&nip,&nin})if(!finite(*m))return false;
 put(p,0,nvp);put(p,64,nvn);put(p,128,n01);put(p,192,nvs);put(p,256,nvsn);put(p,320,nps);put(p,384,nivp);
 put(p,576,newp);put(p,640,newn);put(p,704,nip);put(p,768,nin);write_half(p+912,nip,half_transpose);
 // Frustum-ray fields in reflected SceneView. For centred unjittered
 // projection, widen about the centre ray; keep near/far/depth unchanged.
 for(size_t i=0;i<3;++i){
  float c=scalar(p,1088+i*4),tl=scalar(p,1040+i*4);
  scalar_put(p,1040+i*4,c+(tl-c)/scale);
  for(size_t at:{1056u,1072u,1104u,1120u})scalar_put(p,at+i*4,scalar(p,at+i*4)/scale);
 }
 for(size_t at=1136;at<1168;at+=4)scalar_put(p,at,scalar(p,at)/scale);
 return true;
}
bool ensure_pool(ID3D12Resource* source){
 ID3D12Device* d=nullptr;if(FAILED(source->GetDevice(IID_PPV_ARGS(&d))))return false;
 if(pool){bool same=d==pool_device;d->Release();return same;}
 D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_UPLOAD;hp.CreationNodeMask=1;hp.VisibleNodeMask=1;
 D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=pool_bytes;desc.Height=1;desc.DepthOrArraySize=1;desc.MipLevels=1;desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
 ID3D12Resource* candidate=nullptr;
 HRESULT hr=d->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&candidate));
 if(FAILED(hr)){d->Release();return false;}
 D3D12_RANGE empty{0,0};void* ptr=nullptr;
 if(FAILED(candidate->Map(0,&empty,&ptr))||!ptr){candidate->Release();d->Release();return false;}
 pool=candidate;pool_device=d;mapped=static_cast<unsigned char*>(ptr);d->Release();
 return true;
}
bool on_copy(command_list*cl,resource src,uint64_t so,resource dst,uint64_t dest_off,uint64_t size){
 if(inside||!armed_hotkeys.load()||GetTickCount64()>=until.load()||!cl||cl->get_device()->get_api()!=device_api::d3d12||!src.handle||!dst.handle)return false;
 if(size!=scene_bytes&&size!=padded_bytes)return false;
 ++copies;
 auto* s=reinterpret_cast<ID3D12Resource*>(src.handle);auto* d=reinterpret_cast<ID3D12Resource*>(dst.handle);
 auto sd=s->GetDesc(),dd=d->GetDesc();D3D12_HEAP_PROPERTIES hp{};D3D12_HEAP_FLAGS flags{};
 if(sd.Dimension!=D3D12_RESOURCE_DIMENSION_BUFFER||dd.Dimension!=D3D12_RESOURCE_DIMENSION_BUFFER||so>sd.Width||size>sd.Width-so||dest_off>dd.Width||size>dd.Width-dest_off||
    FAILED(s->GetHeapProperties(&hp,&flags))||hp.Type!=D3D12_HEAP_TYPE_UPLOAD)return false;
 std::array<unsigned char,padded_bytes> data{};
 D3D12_RANGE rr{SIZE_T(so),SIZE_T(so+size)};void* ptr=nullptr;
 if(FAILED(s->Map(0,&rr,&ptr))||!ptr)return false;
 SIZE_T copied=0;BOOL ok=ReadProcessMemory(GetCurrentProcess(),static_cast<unsigned char*>(ptr)+so,data.data(),SIZE_T(size),&copied);
 D3D12_RANGE none{0,0};s->Unmap(0,&none);
 if(!ok||copied!=size)return false;++readable_copies;
 if(!chase(get(data.data(),576),get(data.data(),640)))return false;++matches;
 int offset=offset_deg.load();
 if(!transform_view(data.data(),offset)||!transform_view(data.data()+view_bytes,offset)){++rejected;return false;}
 std::lock_guard<std::mutex>g(lock);
 if(GetTickCount64()>=until.load())return false;
 uint64_t slot=(used+255)&~255ull;
 if(slot>pool_bytes||size>pool_bytes-slot){until.store(0);return false;}
 if(!ensure_pool(s)){++allocation_failed;until.store(0);return false;}
 memcpy(mapped+slot,data.data(),size);used=slot+size;
 // Use an independent upload slot, not the game's source. Never recycle
 // while a recorded command list might still reference it. Original
 // barriers and destination are unchanged. No executable/memory patch.
 inside=true;cl->copy_buffer_region(resource{reinterpret_cast<uint64_t>(pool)},slot,dst,dest_off,size);inside=false;
 ++replaced;return true;
}
void print_stats(const char*event){
 if(log_file){fprintf(log_file,"%s offset=%d copies=%llu readable=%llu chase=%llu rejected=%llu replaced=%llu allocation_failed=%llu\n",event,offset_deg.load(),
 (unsigned long long)copies.load(),(unsigned long long)readable_copies.load(),(unsigned long long)matches.load(),(unsigned long long)rejected.load(),(unsigned long long)replaced.load(),(unsigned long long)allocation_failed.load());fflush(log_file);}
}
void present(command_queue*,swapchain*,const rect*,const rect*,uint32_t,const rect*){
 bool key=(GetAsyncKeyState(VK_F6)&0x8000)!=0;
 if(armed_hotkeys.load()&&key&&!f6_was){until.store(GetTickCount64()+5000);std::lock_guard<std::mutex>g(lock);print_stats("armed");}
 f6_was=key;
 if(GetAsyncKeyState(VK_F7)&0x8000){if(until.exchange(0)){std::lock_guard<std::mutex>g(lock);print_stats("stopped");}}
 auto t=until.load();if(t&&GetTickCount64()>=t&&until.compare_exchange_strong(t,0)){std::lock_guard<std::mutex>g(lock);print_stats("expired");}
}
void overlay(effect_runtime*){
 bool enable=armed_hotkeys.load();if(ImGui::Checkbox("Enable offline FOV preview hotkeys",&enable)){armed_hotkeys.store(enable);if(!enable)until.store(0);}
 int offset=offset_deg.load();if(ImGui::SliderInt("Chase FOV offset",&offset,0,20,"%+d deg"))offset_deg.store(offset);
 ImGui::TextUnformatted("F6: five-second preview; F7: stop. Use stationary chase camera.");
 ImGui::Text("Status: %s",until.load()>GetTickCount64()?"preview armed":"stock / inactive");
 ImGui::Text("Exact copies: %llu | readable: %llu",(unsigned long long)copies.load(),(unsigned long long)readable_copies.load());
 ImGui::Text("Chase candidates: %llu | rejected: %llu | replacements: %llu",(unsigned long long)matches.load(),(unsigned long long)rejected.load(),(unsigned long long)replaced.load());
 ImGui::TextUnformatted("Renderer experiment only; native camera and culling are unchanged.");
}
}
extern "C" __declspec(dllexport) const char* NAME="GRID Chase FOV Preview v0.1";
extern "C" __declspec(dllexport) const char* DESCRIPTION="Opt-in bounded D3D12 scene upload preview";
extern "C" __declspec(dllexport) bool AddonInit(HMODULE a,HMODULE r){
 if(!reshade::register_addon(a,r))return false;
 fopen_s(&log_file,"GRIDFovPreview.log","w");
 reshade::register_overlay("GRID Chase FOV Preview",overlay);
 reshade::register_event<reshade::addon_event::copy_buffer_region>(on_copy);
 reshade::register_event<reshade::addon_event::present>(present);
 return true;
}
extern "C" __declspec(dllexport) void AddonUninit(HMODULE a,HMODULE r){
 armed_hotkeys.store(false);until.store(0);
 reshade::unregister_event<reshade::addon_event::present>(present);
 reshade::unregister_event<reshade::addon_event::copy_buffer_region>(on_copy);
 reshade::unregister_overlay("GRID Chase FOV Preview",overlay);
 {std::lock_guard<std::mutex>g(lock);print_stats("shutdown");if(log_file){fclose(log_file);log_file=nullptr;}}
 // Pool deliberately retained to process exit, including if addon is
 // unloaded while a recorded list still references it. No slot reuse.
 reshade::unregister_addon(a,r);
}
