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
#include <string>
#include <swofty/standings.hpp>
#include "policy.hpp"

namespace ev=swofty::events;
namespace tel=swofty::telemetry;
namespace mfd=swofty::hud::mfd;
namespace live=swofty::cars::live;
using toe::Mode; using toe::Profile;
static constexpr const char* addon="takagi.team-orders-enhanced";
static bool racing=false, paused=false;
static Mode mode=Mode::Native;
static unsigned nemesis_mode=2; // 0 off, 1 rival, 2 combat
static unsigned strength=1;
struct Controller {
 Profile applied=Profile::Native;
 int car=-1;
 unsigned supported=0, level=0;
 double retry=0;
 std::vector<live::Layer> layers;
 void clear(){layers.clear();supported=0;car=-1;applied=Profile::Native;retry=0;}
};
static Controller teammate,nemesis;
static double elapsed=0, heartbeat=0;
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
 teammate.clear();nemesis.clear();
}
static void reset(const SwoftyEvent*,void*){
 release();racing=false;paused=false;elapsed=0;heartbeat=0;mode=Mode::Native;
 mfd::set_value("order",4);status("ATTENTE COURSE");
}
static void start(const SwoftyEvent*,void*){
 release();racing=true;paused=false;elapsed=0;heartbeat=0;mode=Mode::Native;
 mfd::set_value("order",4);status("ATTENTE DATA");
 swofty::log("[toe] race start: native teammate orders; independent Max controller");
}
static void pause_cb(const SwoftyEvent*,void*){paused=true;release();status("PAUSE");}
static void resume_cb(const SwoftyEvent*,void*){paused=false;}
static void row(const mfd::events::Row &e,const ev::Context &){
 if(mfd::addon(e)!=addon)return;
 if(mfd::row(e)=="order"&&e.new_index<=4){
  mode=static_cast<Mode>(e.new_index);teammate.clear();nemesis.clear();
  swofty::log("[toe] manual selection=%u (latched until changed or session reset)",e.new_index);
 }
 if(mfd::row(e)=="aggression"&&e.new_index<=2){
  strength=e.new_index;teammate.clear();swofty::log("[toe] aggression=%u",strength);
 }
 if(mfd::row(e)=="nemesis"&&e.new_index<=2){
  nemesis_mode=e.new_index;nemesis.clear();teammate.clear();
  swofty::log("[toe] Max nemesis=%u",nemesis_mode);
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
static void add(Controller &ctl,const live::Car &car,const Spec &s,unsigned level){
 auto before=car.get(s.key);
 if(!before||!std::isfinite(*before)){
  swofty::log("[toe] unavailable %s (no verified read)",s.key);return;
 }
 const float target=s.gentle+(s.hard-s.gentle)*(float(level)*0.5f);
 auto layer=live::Layer::set(live::Cars::car(car),s.key,target);
 if(!layer.ok()){swofty::log("[toe] unavailable layer %s code=%d",s.key,int(layer.result()));return;}
 auto actual=car.get(s.key);
 swofty::log("[toe] layer car=%u %s base=%.3f target=%.3f readback=%.3f",car.index(),s.key,*before,target,actual?*actual:-1.f);
 ctl.layers.emplace_back(std::move(layer));++ctl.supported;
}
static void apply(Controller &ctl,const live::Car &car,Profile profile,unsigned level){
 ctl.clear();ctl.applied=profile;ctl.car=int(car.index());ctl.level=level;
 if(profile==Profile::Attack||profile==Profile::Battle)for(auto &s:attack)add(ctl,car,s,level);
 if(profile==Profile::Defend||profile==Profile::Battle)for(auto &s:defend)add(ctl,car,s,level);
 if(profile==Profile::Calm)for(auto &s:calm)add(ctl,car,s,level);
 swofty::log("[toe] profile=%s car=%d accepted=%u",pname(profile),ctl.car,ctl.supported);
}
static void maintain(Controller &ctl,const live::Car &car,Profile profile,unsigned level){
 if(profile==Profile::Native){ctl.clear();return;}
 if(ctl.car!=int(car.index())||ctl.applied!=profile||ctl.level!=level||(ctl.supported==0&&ctl.retry>=5.0))
  apply(ctl,car,profile,level);
}
static bool max_driver(const tel::Participant &p){
 std::string name;
 for(char ch:p.name){if(!ch)break;name.push_back(ch>='A'&&ch<='Z'?char(ch-'A'+'a'):ch);}
 while(!name.empty()&&name.back()==' ')name.pop_back();
 constexpr char surname[]="verstappen";
 const size_t n=sizeof(surname)-1;
 if(name.size()<n||name.compare(name.size()-n,n,surname)!=0)return false;
 return name.size()==n||name[name.size()-n-1]==' '||name[name.size()-n-1]=='.';
}
static bool title_close(const tel::Participant &rival){
 auto rows=swofty::standings::drivers();
 const swofty::standings::Row *player=nullptr,*max=nullptr;
 unsigned players=0,matches=0;
 for(const auto &r:rows){
  if(swofty::standings::is_player(r)){player=&r;++players;}
  if(!swofty::standings::is_player(r)&&r.race_number==rival.race_number&&rival.race_number>0){max=&r;++matches;}
 }
 auto season=swofty::standings::season();
 return players==1&&matches==1&&season&&season->scored>0&&!swofty::standings::complete(*season)&&
  std::abs(double(player->points)-double(max->points))<=25.0;
}
static bool eligible_car(const tel::CarState &c){
 constexpr unsigned bad=SWOFTY_CAR_FLAG_IN_PIT_LANE|SWOFTY_CAR_FLAG_RETIRED|SWOFTY_CAR_FLAG_DISQUALIFIED|SWOFTY_CAR_FLAG_FINISHED|SWOFTY_CAR_FLAG_IN_GARAGE;
 return c.version>=2 && (c.flags&SWOFTY_CAR_FLAG_LAP_DATA) && (c.flags&SWOFTY_CAR_FLAG_STATUS) &&
 !(c.flags&bad) && c.result_status==2 && c.driver_status==4 && c.pit_status==0 &&
 c.position>0 && c.position<=24 && c.fia_flag<3 && std::isfinite(c.speed);
}
static void idle(const char* why){
 release();
 mfd::set_tone("nemesis",mfd::Tone::amber);
 status(why,mfd::Tone::amber);
}
static void tick(double dt,void*){
 if(!racing||paused)return;
 if(std::isfinite(dt)&&dt>0)elapsed+=std::min(dt,0.25);
 if(elapsed<0.25)return;
 teammate.retry+=elapsed;nemesis.retry+=elapsed;heartbeat+=elapsed;elapsed=0;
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
 unsigned mate=24,matches=0,maxidx=24,maxmatches=0;
 tel::Participant maxp{};
 for(unsigned i=0;i<ss.participant_count;++i){
  if(i==ss.player_index)continue;
  tel::Participant q{};
  if(tel::participant(i,&q)!=tel::Result::ok||q.version<2||!q.name[0]||!q.ai_controlled)continue;
  if(q.team==player.team){mate=i;++matches;}
  if(max_driver(q)){maxidx=i;maxp=q;++maxmatches;}
 }
 if(matches!=1)mate=24;
 if(maxmatches!=1)maxidx=24;
 auto roster=live::cars();
 auto findcar=[&](unsigned i){return std::find_if(roster.begin(),roster.end(),[&](const live::Car& c){return c.index()==i&&c.handle()!=nullptr&&c.is_ai();});};
 auto state=[&](unsigned i,tel::CarState &c){return i<ss.participant_count&&tel::car(i,&c)==tel::Result::ok&&eligible_car(c)&&c.ai_controlled;};
 auto input=[&](unsigned i,const tel::CarState &c){
  toe::Input s{};s.eligible=true;s.front=c.position>1&&c.gap_front_ms>0&&c.gap_front_ms<=1800;
  for(unsigned j=0;j<ss.participant_count;++j){
   if(j==i)continue;
   tel::CarState other{};
   if(tel::car(j,&other)!=tel::Result::ok||!eligible_car(other)||other.lap!=c.lap)continue;
   if(other.position==c.position+1&&other.gap_front_ms>0&&other.gap_front_ms<=1200)s.behind=true;
   if(s.front&&other.position==c.position-1&&other.position>1&&other.gap_front_ms>0&&other.gap_front_ms<=1200)s.queue=true;
  }
  s.low_energy=(std::isfinite(c.ers_store)&&c.ers_store>=0&&c.ers_store<400000.f)||
     (std::isfinite(c.fuel_laps)&&c.fuel_laps< -0.4f);
  return s;
 };
 auto near_player=[&](const tel::CarState &c){
  if(c.lap!=pc.lap)return false;
  if(c.position==pc.position+1)return c.gap_front_ms>0&&c.gap_front_ms<=2500;
  if(pc.position==c.position+1)return pc.gap_front_ms>0&&pc.gap_front_ms<=2500;
  return false;
 };
 // Remove stale layers before reassigning either controller to a different car.
 if(teammate.car>=0&&teammate.car!=int(mate))teammate.clear();
 if(nemesis.car>=0&&(nemesis.car!=int(maxidx)||maxidx==mate))nemesis.clear();
 tel::CarState mc{};auto mi=findcar(mate);
 if(state(mate,mc)&&mi!=roster.end()){
  auto s=input(mate,mc);
  auto profile=toe::decide(mode,s);
  unsigned level=strength;
  // One controller per car. Explicit team orders (including NATIF) win.
  if(mate==maxidx&&mode==Mode::Auto&&nemesis_mode){
   const bool close=near_player(mc);
   const bool title=title_close(maxp);
   profile=toe::nemesis_decide(nemesis_mode,s,close,title);
   level=toe::nemesis_strength(nemesis_mode,close,title);
  }
  maintain(teammate,*mi,profile,level);
  if(profile==Profile::Native)status(mode==Mode::Native?"ORDRES NATIFS":"AUTO - LIBRE");
  else if(!teammate.supported)status("CHAMPS INDISPO",mfd::Tone::amber);
  else status(pname(profile),profile==Profile::Calm?mfd::Tone::amber:mfd::Tone::green);
 }else{teammate.clear();status("EQUIPIER ABSENT",mfd::Tone::amber);}
 tel::CarState rc{};auto ri=findcar(maxidx);
 if(nemesis_mode&&maxidx!=mate&&state(maxidx,rc)&&ri!=roster.end()){
  auto s=input(maxidx,rc);bool close=near_player(rc),title=title_close(maxp);
  auto profile=toe::nemesis_decide(nemesis_mode,s,close,title);
  maintain(nemesis,*ri,profile,toe::nemesis_strength(nemesis_mode,close,title));
  mfd::set_tone("nemesis",nemesis.supported?mfd::Tone::red:mfd::Tone::amber);
 }else{
  nemesis.clear();
  mfd::set_tone("nemesis",!nemesis_mode?mfd::Tone::white:
    (maxidx==mate&&mode==Mode::Auto&&teammate.supported?mfd::Tone::red:mfd::Tone::amber));
 }
 if(heartbeat>=10){
  heartbeat=0;
  swofty::log("[toe] teammate=%u mode=%d profile=%s accepted=%u Max=%u mode=%u profile=%s accepted=%u player=P%d",
    mate,int(mode),pname(teammate.applied),teammate.supported,maxidx,nemesis_mode,pname(nemesis.applied),nemesis.supported,pc.position);
 }
}
SWOFTY_ON_LOAD {
 auto a=ev::subscribe("session.start",reset);auto b=ev::subscribe("race.start",start);
 auto c=ev::subscribe("session.end",reset);auto d=ev::subscribe("session.unload",reset);
 ev::subscribe("pause",pause_cb);ev::subscribe("resume",resume_cb);
 ev::on<mfd::events::Row>().after(row);
 auto t=ev::on_frame(tick);
 swofty::log("[toe] v0.2.0 loaded | session=%s race=%s end=%s unload=%s tick=%s | experimental racecraft only",
 ev::name(a),ev::name(b),ev::name(c),ev::name(d),ev::name(t));
}
SWOFTY_ADDON()
