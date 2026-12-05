#include <swofty/mixin.hpp>
#include <swofty/events.hpp>
#include <swofty/mfd.hpp>
#include <swofty/telemetry.hpp>
#include <swofty/systems/cars.hpp>
#include <algorithm>
#include <cmath>
#include <vector>
#include <cstdint>
#include <cstring>
#include "policy.hpp"

namespace ev=swofty::events;
namespace tel=swofty::telemetry;
namespace mfd=swofty::hud::mfd;
namespace live=swofty::cars::live;
using toe::Mode; using toe::Profile;
static constexpr const char* addon="takagi.team-orders-enhanced";
static bool racing=false, paused=false;
static Mode mode=Mode::Auto;
static unsigned strength=1;
static Profile applied=Profile::Native;
static int active_car=-1;
static unsigned supported=0;
static double elapsed=0, retry=0, heartbeat=0;
static std::vector<live::Layer> layers;
static const char* pname(Profile p){
 switch(p){case Profile::Attack:return "ATTAQUE";case Profile::Defend:return "DEFENSE";
 case Profile::Battle:return "DUEL";case Profile::Calm:return "CALME";default:return "NATIF";}
}
static void status(const char* s,mfd::Tone tone=mfd::Tone::white){
 static char previous[32]={};static mfd::Tone last=mfd::Tone::white;
 if(std::strcmp(previous,s)==0 && last==tone)return;
 auto result=mfd::set_text("status",s);
 if(result==mfd::Result::ok){std::strncpy(previous,s,sizeof(previous)-1);previous[sizeof(previous)-1]=0;last=tone;mfd::set_tone("status",tone);}
}
static void release(){
 layers.clear();supported=0;active_car=-1;applied=Profile::Native;retry=0;
}
static void reset(const SwoftyEvent*,void*){
 release();racing=false;paused=false;elapsed=0;heartbeat=0;mode=Mode::Auto;
 mfd::set_value("order",0);status("ATTENTE COURSE");
}
static void start(const SwoftyEvent*,void*){
 release();racing=true;paused=false;elapsed=0;heartbeat=0;mode=Mode::Auto;
 mfd::set_value("order",0);status("ATTENTE DATA");
 swofty::log("[toe] race start: automatic strategy; no writes until teammate validated");
}
static void pause_cb(const SwoftyEvent*,void*){paused=true;release();status("PAUSE");}
static void resume_cb(const SwoftyEvent*,void*){paused=false;}
static void row(const mfd::events::Row &e,const ev::Context &){
 if(mfd::addon(e)!=addon)return;
 if(mfd::row(e)=="order"&&e.new_index<=4){
  mode=static_cast<Mode>(e.new_index);release();
  swofty::log("[toe] manual selection=%u (latched until changed or session reset)",e.new_index);
 }
 if(mfd::row(e)=="aggression"&&e.new_index<=2){
  strength=e.new_index;release();swofty::log("[toe] aggression=%u",strength);
 }
}
// Only change documented per-car racecraft layers; never power, grip, brakes,
// controller inputs, AI ownership, collision logic, pit strategy, fuel or ERS.
struct Spec{const char* key;float gentle,hard;};
static constexpr Spec attack[]={
 {"ai.overtake.attacker_close_enough_car_lengths",3.5f,5.0f},
 {"ai.overtake.close_range_car_lengths_to_start_overtake",1.8f,2.8f},
 {"ai.overtake.close_range_car_lengths_to_continue_overtake",2.3f,3.2f},
 {"ai.space_seeking.car_in_front_needed",2.f,1.f},
 {"ai.space_seeking.total_queue_needed",3.f,2.f}
};
static constexpr Spec defend[]={
 {"ai.blocking.max_blocking_distance",22.f,32.f},
 {"ai.blocking.fraction_of_follow_speed",0.98f,1.0f}
};
static constexpr Spec calm[]={
 {"ai.blocking.max_blocking_distance",14.f,10.f},
 {"ai.overtake.attacker_close_enough_car_lengths",2.5f,2.f},
 {"ai.overtake.close_range_car_lengths_to_start_overtake",1.3f,1.0f}
};
static void add(const live::Car &car,const Spec &s){
 auto before=car.get(s.key);
 if(!before||!std::isfinite(*before)){
  swofty::log("[toe] unavailable %s (no verified read)",s.key);return;
 }
 const float target=s.gentle+(s.hard-s.gentle)*(float(strength)*0.5f);
 auto layer=live::Layer::set(live::Cars::car(car),s.key,target);
 if(!layer.ok()){swofty::log("[toe] unavailable layer %s code=%d",s.key,int(layer.result()));return;}
 auto actual=car.get(s.key);
 swofty::log("[toe] layer car=%u %s base=%.3f target=%.3f readback=%.3f",car.index(),s.key,*before,target,actual?*actual:-1.f);
 layers.emplace_back(std::move(layer));++supported;
}
static void apply(const live::Car &car,Profile profile){
 release();applied=profile;active_car=int(car.index());
 if(profile==Profile::Attack||profile==Profile::Battle)for(auto &s:attack)add(car,s);
 if(profile==Profile::Defend||profile==Profile::Battle)for(auto &s:defend)add(car,s);
 if(profile==Profile::Calm)for(auto &s:calm)add(car,s);
 swofty::log("[toe] profile=%s car=%d accepted=%u",pname(profile),active_car,supported);
}
static bool eligible_car(const tel::CarState &c){
 constexpr unsigned bad=SWOFTY_CAR_FLAG_IN_PIT_LANE|SWOFTY_CAR_FLAG_RETIRED|SWOFTY_CAR_FLAG_DISQUALIFIED|SWOFTY_CAR_FLAG_FINISHED|SWOFTY_CAR_FLAG_IN_GARAGE;
 return c.version>=2 && (c.flags&SWOFTY_CAR_FLAG_LAP_DATA) && (c.flags&SWOFTY_CAR_FLAG_STATUS) &&
 !(c.flags&bad) && c.result_status==2 && c.driver_status==4 && c.pit_status==0 &&
 c.position>0 && c.position<=24 && c.fia_flag<3 && std::isfinite(c.speed);
}
static void idle(const char* why){
 if(active_car>=0||!layers.empty())release();
 status(why,mfd::Tone::amber);
}
static void tick(double dt,void*){
 if(!racing||paused)return;
 if(std::isfinite(dt)&&dt>0)elapsed+=std::min(dt,0.25);
 if(elapsed<0.25)return;
 retry+=elapsed;heartbeat+=elapsed;elapsed=0;
 if(!mfd::available() || !tel::available() || !live::available()){idle("API INDISPO");return;}
 tel::SessionState ss{};
 if(tel::session(&ss)!=tel::Result::ok || ss.version<2 || ss.udp_format==0 || ss.participant_count<2 ||
 ss.participant_count>24 || ss.player_index>=ss.participant_count ||
 (ss.packets_seen & ((1u<<2)|(1u<<4)|(1u<<7)))!=((1u<<2)|(1u<<4)|(1u<<7))){
  idle("ATTENTE UDP");return;
 }
 if(ss.safety_car_status!=0||ss.red_flag||ss.flag==SWOFTY_FLAG_YELLOW||ss.flag==SWOFTY_FLAG_RED){idle("COURSE NEUTRE");return;}
 tel::Participant player{};tel::CarState pc{};
 if(tel::participant(ss.player_index,&player)!=tel::Result::ok || player.version<2 || !player.name[0] ||
 player.ai_controlled || tel::car(ss.player_index,&pc)!=tel::Result::ok || !eligible_car(pc)){
  idle("PILOTE INACTIF");return;
 }
 unsigned mate=24, matches=0;
 for(unsigned i=0;i<ss.participant_count;++i){
  if(i==ss.player_index)continue;
  tel::Participant p{};
  if(tel::participant(i,&p)==tel::Result::ok&&p.version>=2&&p.name[0]&&p.team==player.team&&p.ai_controlled){
   mate=i;++matches;
  }
 }
 if(matches!=1){idle("EQUIPIER ABSENT");return;}
 tel::CarState mc{};
 if(tel::car(mate,&mc)!=tel::Result::ok||!eligible_car(mc)||!mc.ai_controlled){idle("EQUIPIER INACTIF");return;}
 auto roster=live::cars();
 auto it=std::find_if(roster.begin(),roster.end(),[&](const live::Car& c){return c.index()==mate&&c.handle()!=nullptr;});
 if(it==roster.end()||!it->is_ai()){idle("CARTE NON VALIDE");return;}
 bool front=mc.position>1&&mc.gap_front_ms>0&&mc.gap_front_ms<=1800;
 bool rear=false, queue=false;
 for(unsigned i=0;i<ss.participant_count;++i){
  if(i==mate)continue;
  tel::CarState other{};
  if(tel::car(i,&other)!=tel::Result::ok||!eligible_car(other)||other.lap!=mc.lap)continue;
  if(other.position==mc.position+1&&other.gap_front_ms>0&&other.gap_front_ms<=1200)rear=true;
  if(front&&other.position==mc.position-1&&other.position>1&&other.gap_front_ms>0&&other.gap_front_ms<=1200)queue=true;
 }
 bool low=std::isfinite(mc.ers_store)&&mc.ers_store>=0&&mc.ers_store<400000.f;
 if(std::isfinite(mc.fuel_laps)&&mc.fuel_laps < -0.4f)low=true;
 auto profile=toe::decide(mode,{true,front,rear,queue,low});
 // Maintain manual order even when neutralised; only the active layer is suspended.
 if(profile==Profile::Native){
  if(!layers.empty()||active_car>=0)release();
  status(mode==Mode::Native?"NATIF":"AUTO - LIBRE");return;
 }
 if(active_car!=int(mate)||applied!=profile||(supported==0&&retry>=5.0))apply(*it,profile);
 if(!supported)status("CHAMPS INDISPO",mfd::Tone::amber);
 else status(pname(profile),profile==Profile::Calm?mfd::Tone::amber:mfd::Tone::green);
 if(heartbeat>=10){
  heartbeat=0;swofty::log("[toe] state mode=%d profile=%s P%d player=P%d gap=%u front=%d rear=%d queue=%d battery=%.0f accepted=%u",
    int(mode),pname(profile),mc.position,pc.position,mc.gap_front_ms,front,rear,queue,mc.ers_store,supported);
 }
}
SWOFTY_ON_LOAD {
 auto a=ev::subscribe("session.start",reset);auto b=ev::subscribe("race.start",start);
 auto c=ev::subscribe("session.end",reset);auto d=ev::subscribe("session.unload",reset);
 ev::subscribe("pause",pause_cb);ev::subscribe("resume",resume_cb);
 ev::on<mfd::events::Row>().after(row);
 auto t=ev::on_frame(tick);
 swofty::log("[toe] v0.1.0 loaded | session=%s race=%s end=%s unload=%s tick=%s | experimental racecraft only",
 ev::name(a),ev::name(b),ev::name(c),ev::name(d),ev::name(t));
}
SWOFTY_ADDON()
