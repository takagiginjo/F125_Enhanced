#pragma once
#include <chrono>
#include <thread>
#include <atomic>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <cstdio>
#include <windows.h>
namespace fps_limiter {
using namespace reshade::api;
using clock=std::chrono::steady_clock;
inline std::atomic<int> mode{1},race{60},menu{30},active_cap{0};
inline std::atomic<bool> race_signal{false};
inline std::mutex mutex;
inline std::unordered_set<command_list*> recorded;
inline std::unordered_map<command_queue*,clock::time_point> last_scene;
inline swapchain *main_swapchain=nullptr;
inline clock::time_point previous{};
inline int previous_cap=0;
inline int clamp(int v,int low,int high){return v<low?low:v>high?high:v;}
inline void load(){
 mode.store(clamp(GetPrivateProfileIntA("FPSLimiter","Mode",1,".\\F125Enhanced.ini"),0,3));
 race.store(clamp(GetPrivateProfileIntA("FPSLimiter","RaceFPS",60,".\\F125Enhanced.ini"),20,240));
 menu.store(clamp(GetPrivateProfileIntA("FPSLimiter","MenuFPS",30,".\\F125Enhanced.ini"),20,120));
}
inline void save(){
 char b[16];const char *keys[]={"Mode","RaceFPS","MenuFPS"};
 const int vals[]={mode.load(),race.load(),menu.load()};
 for(int i=0;i<3;++i){snprintf(b,sizeof(b),"%d",vals[i]);WritePrivateProfileStringA("FPSLimiter",keys[i],b,".\\F125Enhanced.ini");}
}
inline void overlay(){
 ImGui::Separator();
 ImGui::TextUnformatted("Adaptive FPS limiter (experimental)");
 int m=mode.load(),r=race.load(),n=menu.load();
 bool changed=ImGui::Combo("FPS limiter mode",&m,"Off\0Adaptive\0Force racing cap\0Force menu cap\0");
 changed=ImGui::SliderInt("Racing / replay FPS",&r,20,240,"%d FPS")||changed;
 changed=ImGui::SliderInt("Menu / cutscene FPS",&n,20,120,"%d FPS")||changed;
 if(ImGui::Button("Reset FPS limits")){m=1;r=60;n=30;changed=true;}
 if(changed){mode.store(m);race.store(r);menu.store(n);save();}
 ImGui::Text("Scene signal: %s | Active cap: %d",race_signal.load()?"motion blur pass":"no recent motion blur pass",active_cap.load());
 ImGui::TextUnformatted("Auto detection is heuristic; use Force racing if needed.");
}
inline void mark(command_list *cl){std::lock_guard<std::mutex>g(mutex);recorded.insert(cl);}
inline void reset(command_list *cl){std::lock_guard<std::mutex>g(mutex);recorded.erase(cl);}
inline void secondary(command_list *cl,command_list *child){
 std::lock_guard<std::mutex>g(mutex);if(recorded.count(child))recorded.insert(cl);
}
inline void execute(command_queue *q,command_list *cl){
 std::lock_guard<std::mutex>g(mutex);if(recorded.count(cl))last_scene[q]=clock::now();
}
inline void destroy_queue(command_queue *q){std::lock_guard<std::mutex>g(mutex);last_scene.erase(q);}
inline void destroy_swapchain(swapchain *s,bool){
 std::lock_guard<std::mutex>g(mutex);if(s==main_swapchain){main_swapchain=nullptr;previous={};previous_cap=0;active_cap.store(0);}
}
inline void present(command_queue *q,swapchain *s,const rect*,const rect*,uint32_t,const rect*){
 if(q->get_device()->get_api()!=device_api::d3d12)return;
 auto now=clock::now(),target=now;
 int cap=0;
 {
  std::lock_guard<std::mutex>g(mutex);
  if(!main_swapchain)main_swapchain=s;
  if(main_swapchain!=s)return;
  auto it=last_scene.find(q);
  bool scene=it!=last_scene.end() && now-it->second<std::chrono::milliseconds(350);
  race_signal.store(scene);
  int m=mode.load();
  cap=m==0?0:m==2?race.load():m==3?menu.load():scene?race.load():menu.load();
  active_cap.store(cap);
  if(cap>0 && previous_cap==cap && previous!=clock::time_point{}){
    auto period=std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(1.0/cap));
    target=previous+period;
  }
  previous_cap=cap;
 }
 if(cap>0 && target>now)std::this_thread::sleep_until(target);
 {
  std::lock_guard<std::mutex>g(mutex);
  if(main_swapchain==s)previous=clock::now();
 }
}
}
