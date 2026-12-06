#include <swofty/mixin.hpp>
#include <swofty/events.hpp>
#include <swofty/mfd.hpp>
#include <swofty/live.hpp>
#include <swofty/view.hpp>
#include <atomic>
#include <mutex>
#include <cstdio>
#include <swofty/systems/cars.hpp>
#include <algorithm>
#include <cmath>
#include <vector>
#include <cstdint>
#include <cstring>
#include <string>
#include <array>
#include <chrono>
#include <swofty/standings.hpp>
#include "policy.hpp"

namespace ev=swofty::events;
namespace state=swofty::live;
namespace mfd=swofty::hud::mfd;
namespace live=swofty::cars::live;
using toe::Mode; using toe::Profile;
static constexpr const char* addon="takagi.team-orders-enhanced";
static std::recursive_mutex controller_lock;
static bool session_open=false, race_signal=false, paused=false, activated=false;
static std::atomic<Mode> mode{Mode::Native};
static std::atomic<unsigned> nemesis_mode{2}, strength{1}, revision{0};
static unsigned seen_revision=0;
struct Controller {
 Profile applied=Profile::Native;
 int car=-1;
 void* handle=nullptr;
 bool checked=false;
 unsigned recovery_count=0;
 double recovery_at=0;
 double diagnostic_at=0;
 unsigned supported=0, verified=0, readable=0, attempted=0, level=0;
 std::vector<std::pair<const char*,float>> targets;
 double retry=0, verify_at=0;
 std::vector<live::Layer> layers;
 void clear(){layers.clear();targets.clear();supported=verified=readable=attempted=0;car=-1;handle=nullptr;checked=false;recovery_count=0;recovery_at=0;diagnostic_at=0;applied=Profile::Native;retry=0;verify_at=0;}
};
static Controller teammate,nemesis;
static double elapsed=0, heartbeat=0, clock_s=0;
struct IdentityCache {
 unsigned mate=32,maxidx=32,maxnumber=0,cars=0;int player=-1;
 double expires=0,title_expires=0;bool title=false;
 void clear(){*this=IdentityCache{};}
};
static IdentityCache ids;
static std::string last_decision;
static const char* pname(Profile);
static void rival_tone(mfd::Tone tone){
 static bool known=false;static mfd::Tone prev=mfd::Tone::white;
 if(!known||prev!=tone){mfd::set_tone("nemesis",tone);prev=tone;known=true;}
}
static void decision(const char* reason,unsigned car,Profile p,const toe::Input& in,bool close,bool title,int pos,int player){
 char b[256];std::snprintf(b,sizeof(b),"source=%s car=%u profile=%s front=%d behind=%d queue=%d low_energy=%d near_player=%d title_close=%d",reason,car,pname(p),int(in.front),int(in.behind),int(in.queue),int(in.low_energy),int(close),int(title));
 if(last_decision!=b){last_decision=b;swofty::log("[toe] nemesis decision %s Max=P%d player=P%d",b,pos,player);}
}
static const char* pname(Profile p){
 switch(p){case Profile::Attack:return "ATTAQUE";case Profile::Defend:return "DEFENSE";
 case Profile::Battle:return "DUEL";case Profile::Calm:return "CALME";default:return "NATIF";}
}
static void status(const char* s,mfd::Tone tone=mfd::Tone::white){
 static char previous[32]={};static mfd::Tone last=mfd::Tone::white;
 if(std::strcmp(previous,s)==0 && last==tone)return;
 swofty::log("[toe] status=%s tone=%d",s,int(tone));
 auto result=mfd::set_text("status",s);
 if(result==mfd::Result::ok){std::strncpy(previous,s,sizeof(previous)-1);previous[sizeof(previous)-1]=0;last=tone;mfd::set_tone("status",tone);}
}
static void release(){
 teammate.clear();nemesis.clear();
}
static void reset(const SwoftyEvent*,void*){
 std::lock_guard<std::recursive_mutex> guard(controller_lock);
 release();session_open=false;race_signal=false;activated=false;paused=false;elapsed=0;heartbeat=0;clock_s=0;ids.clear();last_decision.clear();mode.store(Mode::Native);
 mfd::set_value("order",4);status("ATTENTE COURSE");
}
static void session_start(const SwoftyEvent* e,void* u){
 reset(e,u);
 std::lock_guard<std::recursive_mutex> guard(controller_lock);
 session_open=true;status("ATTENTE DATA");
 swofty::log("[toe] session start: native race-state activation armed");
}
static void start(const SwoftyEvent*,void*){
 std::lock_guard<std::recursive_mutex> guard(controller_lock);
 // Race start is a new binding boundary, including when session.start was missed.
 swofty::log("[toe] race start rebind old teammate=%d handle=%p rival=%d handle=%p",teammate.car,teammate.handle,nemesis.car,nemesis.handle);
 release();ids.clear();last_decision.clear();activated=false;
 session_open=true;race_signal=true;
 swofty::log("[toe] race start witness received; fresh bindings armed");
}
static void pause_cb(const SwoftyEvent*,void*){std::lock_guard<std::recursive_mutex> guard(controller_lock);paused=true;release();ids.clear();last_decision.clear();status("PAUSE");}
static void resume_cb(const SwoftyEvent*,void*){std::lock_guard<std::recursive_mutex> guard(controller_lock);paused=false;}
static void row(const mfd::events::Row &e,const ev::Context &){
 if(mfd::addon(e)!=addon)return;
 if(mfd::row(e)=="order"&&e.new_index<=4){
  mode.store(static_cast<Mode>(e.new_index));revision.fetch_add(1);
  swofty::log("[toe] manual selection=%u (queued for next controller tick)",e.new_index);
 }
 if(mfd::row(e)=="aggression"&&e.new_index<=2){
  strength.store(e.new_index);revision.fetch_add(1);swofty::log("[toe] aggression=%u",e.new_index);
 }
 if(mfd::row(e)=="nemesis"&&e.new_index<=2){
  nemesis_mode.store(e.new_index);revision.fetch_add(1);swofty::log("[toe] Max nemesis=%u",e.new_index);
 }
}
// Only change documented per-car racecraft layers; never power, grip, brakes,
// controller inputs, AI ownership, collision logic, pit strategy, fuel or ERS.
struct Spec{const char* key;float gentle,hard;};
static constexpr Spec attack[]={
 {"ai.overtake.attacker_close_enough_car_lengths",3.5f,7.0f},
 {"ai.overtake.close_range_car_lengths_to_start_overtake",1.8f,4.0f},
 {"ai.overtake.close_range_car_lengths_to_continue_overtake",2.3f,5.0f},
 {"ai.space_seeking.car_in_front_needed",2.f,1.f},
 {"ai.space_seeking.total_queue_needed",3.f,1.f}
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
 // The AI fields are layer-only. A layer can be accepted while get()
 // is unavailable; the SDK owns field validation, readiness and restoration.
 ++ctl.attempted;
 auto id=live::field(s.key);
 if(!id){swofty::log("[toe] field lookup unavailable car=%u key=%s",car.index(),s.key);return;}
 // Readback is handled by the throttled verification pass.
 float target=s.gentle+(s.hard-s.gentle)*(float(std::min(level,2u))*0.5f);
 if(std::strcmp(s.key,"ai.space_seeking.car_in_front_needed")==0||std::strcmp(s.key,"ai.space_seeking.total_queue_needed")==0)target=std::round(target);
 // Explicit per-car orders override lower-priority general racecraft layers
 // only while held. Clearing this controller reveals the other layers.
 auto layer=live::Layer::set(live::Cars::car(car),s.key,target,10);
 if(!layer.ok()){
  swofty::log("[toe] layer refused car=%u key=%s field=%u code=%d",car.index(),s.key,unsigned(*id),int(layer.result()));return;
 }
 swofty::log("[toe] layer registered car=%u key=%s field=%u target=%.3f priority=10",car.index(),s.key,unsigned(*id),target);
 ctl.layers.emplace_back(std::move(layer));ctl.targets.emplace_back(s.key,target);++ctl.supported;
}
static void apply(Controller &ctl,const live::Car &car,Profile profile,unsigned level){
 swofty::log("[toe] bind profile=%s old_car=%d old_handle=%p new_car=%u new_handle=%p",pname(profile),ctl.car,ctl.handle,car.index(),car.handle());
 ctl.clear();ctl.applied=profile;ctl.car=int(car.index());ctl.handle=car.handle();ctl.level=level;
 if(profile==Profile::Attack||profile==Profile::Battle)for(auto &s:attack)add(ctl,car,s,level);
 if(profile==Profile::Defend||profile==Profile::Battle)for(auto &s:defend)add(ctl,car,s,level);
 if(profile==Profile::Calm)for(auto &s:calm)add(ctl,car,s,level);
 swofty::log("[toe] profile=%s car=%d accepted=%u",pname(profile),ctl.car,ctl.supported);
}
static void maintain(Controller &ctl,const live::Car &car,Profile profile,unsigned level){
 if(profile==Profile::Native){ctl.clear();return;}
 if(ctl.car!=int(car.index())||ctl.handle!=car.handle()||ctl.applied!=profile||ctl.level!=level)
  apply(ctl,car,profile,level);
}
static bool max_driver(const std::string &p){
 std::string name;
 for(char ch:p){if(!ch)break;name.push_back(ch>='A'&&ch<='Z'?char(ch-'A'+'a'):ch);}
 while(!name.empty()&&name.back()==' ')name.pop_back();
 constexpr char surname[]="verstappen";
 const size_t n=sizeof(surname)-1;
 if(name.size()<n||name.compare(name.size()-n,n,surname)!=0)return false;
 return name.size()==n||name[name.size()-n-1]==' '||name[name.size()-n-1]=='.';
}
static bool title_close(unsigned race_number){
 auto rows=swofty::standings::drivers();
 const swofty::standings::Row *player=nullptr,*max=nullptr;
 unsigned players=0,matches=0;
 for(const auto &r:rows){
  if(swofty::standings::is_player(r)){player=&r;++players;}
  if(!swofty::standings::is_player(r)&&r.race_number==race_number&&race_number>0){max=&r;++matches;}
 }
 auto season=swofty::standings::season();
 return players==1&&matches==1&&season&&season->scored>0&&!swofty::standings::complete(*season)&&
  std::abs(double(player->points)-double(max->points))<=25.0;
}
static bool eligible_car(const state::Car &c){
 constexpr uint64_t required=SWOFTY_LIVE_HAVE_IDENT|SWOFTY_LIVE_HAVE_SPEED|SWOFTY_LIVE_HAVE_CLASS|SWOFTY_LIVE_HAVE_PROGRESS|SWOFTY_LIVE_HAVE_PIT;
 if((c.have&required)!=required || !state::is_racer(c)||c.result_status!=2||c.position<1||c.position>32||
    c.pit_state>=2||!std::isfinite(c.speed))return false;
 if(auto p=state::pit_status(c);p&&*p!=0)return false;
 if(auto detail=state::car_detail(c.vehicle)){
   if(auto flag=state::fia_flag(*detail);flag&&*flag>=3)return false;
   if(auto ds=state::driver_status(*detail);ds&&*ds!=state::DriverStatus::on_track)return false;
 }
 return true;
}
static void idle(const char* why){
 release();rival_tone(mfd::Tone::amber);status(why,mfd::Tone::amber);last_decision.clear();
}
// Public SDK car-ops table preserves the return code that Car::get hides.
static int read_field(const live::Car& car,const char* key,float& value){
 auto id=live::field(key);
 auto ops=swofty::detail::live_car_ops();
 if(!id||!ops||!ops->get)return SWOFTY_ASSET_UNAVAILABLE;
 return ops->get(car.index(),car.handle(),static_cast<uint32_t>(*id),&value);
}
static void verify(Controller &ctl,const live::Car &car,const std::vector<live::Car>& roster){
 if(ctl.applied==Profile::Native||clock_s<ctl.verify_at)return;
 ctl.verify_at=clock_s+1.0;
 if(ctl.recovery_at==0)ctl.recovery_at=clock_s+5.0;
 unsigned matched=0,readable=0;
 std::array<int,7> codes{};
 std::array<float,7> observed{};
 const bool was_checked=ctl.checked;
 const unsigned old_readable=ctl.readable,old_verified=ctl.verified;
 size_t i=0;
 for(const auto& t:ctl.targets){
  float v=0;
  int code=read_field(car,t.first,v);
  codes[i]=code;observed[i]=v;++i;
  if(code==SWOFTY_ASSET_OK&&std::isfinite(v)){
   ++readable;
   const float target=(std::strcmp(t.first,"ai.space_seeking.car_in_front_needed")==0||std::strcmp(t.first,"ai.space_seeking.total_queue_needed")==0)?std::round(t.second):t.second;
   if(std::abs(v-target)<=0.01f*std::max(1.f,std::abs(target)))++matched;
  }
 }
 ctl.checked=true;ctl.verified=matched;ctl.readable=readable;
 const bool changed=!was_checked||matched!=old_verified||readable!=old_readable;
 const bool incomplete=matched<ctl.attempted;
 if(changed||(incomplete&&clock_s>=ctl.diagnostic_at)){
  ctl.diagnostic_at=clock_s+10.0;
  swofty::log("[toe] readback car=%u verified=%u readable=%u accepted=%u attempted=%u",car.index(),matched,readable,ctl.supported,ctl.attempted);
  if(incomplete){
   for(size_t j=0;j<ctl.targets.size();++j){
    const auto& t=ctl.targets[j];
    swofty::log("[toe] readback detail car=%u key=%s code=%d actual=%.3f target=%.3f",car.index(),t.first,codes[j],observed[j],t.second);
   }
   if(!readable&&!ctl.targets.empty()){
    float value=0;
    const int grip=read_field(car,"ai.grip_scale",value);
    swofty::log("[toe] readback control car=%u ai.grip_scale code=%d",car.index(),grip);
    for(const auto& other:roster){
     if(other.index()==car.index()||!other.handle()||!other.is_ai())continue;
     float sample=0;const int code=read_field(other,ctl.targets.front().first,sample);
     swofty::log("[toe] readback control other_car=%u key=%s code=%d actual=%.3f",other.index(),ctl.targets.front().first,code,sample);
     break;
    }
   }
  }
 }
 // Recover persistently with bounded backoff, only through documented layers.
 // Never escalate priority or write directly; keep the honest amber status.
 const bool became_readable=was_checked&&old_readable==0&&readable>0;
 if(!incomplete){ctl.recovery_count=0;ctl.recovery_at=clock_s+5.0;}
 if(incomplete&&(clock_s>=ctl.recovery_at||(became_readable&&ctl.retry>=2.0))){
  const auto profile=ctl.applied;const unsigned level=ctl.level;
  swofty::log("[toe] recovery re-register car=%u profile=%s readable=%u verified=%u reason=%s",car.index(),pname(profile),readable,matched,became_readable?"record_ready":"timeout");
  const unsigned count=std::min(ctl.recovery_count+1u,4u);
  apply(ctl,car,profile,level);
  ctl.recovery_count=count;
  ctl.recovery_at=clock_s+std::min(30.0,5.0*double(1u<<(count-1)));
  ctl.verify_at=clock_s+0.5;
 }
}
static void tick(double dt,void*){
 std::lock_guard<std::recursive_mutex> guard(controller_lock);
 if(!session_open||paused)return;
 if(std::isfinite(dt)&&dt>0)elapsed+=std::min(dt,0.25);
 if(elapsed<0.5)return;
 clock_s+=elapsed;teammate.retry+=elapsed;nemesis.retry+=elapsed;heartbeat+=elapsed;elapsed=0;
 if(swofty::view::paused()){release();return;}
 unsigned rev=revision.load();if(rev!=seen_revision){seen_revision=rev;last_decision.clear();status("ORDRE RECU");}
 const Mode requested=mode.load();const unsigned aggression=strength.load(), rivalmode=nemesis_mode.load();
 if(!state::available()||!live::available()){idle("API INDISPO");return;}
 auto ss=state::session();
 constexpr uint64_t required=SWOFTY_LIVE_SHAVE_TYPE|SWOFTY_LIVE_SHAVE_CARS|SWOFTY_LIVE_SHAVE_PLAYER|SWOFTY_LIVE_SHAVE_SAFETY_CAR|SWOFTY_LIVE_SHAVE_RED_FLAG|SWOFTY_LIVE_SHAVE_YELLOW;
 if(!ss||(ss->have&required)!=required||ss->cars<2||ss->cars>32||ss->player<0||unsigned(ss->player)>=ss->cars){idle("ATTENTE DATA");return;}
 if(ss->type<15||ss->type>17){idle("HORS COURSE");return;}
 if(ss->safety_car!=0||ss->red_flag||ss->yellow_sectors||ss->chequered){idle("COURSE NEUTRE");return;}
 if(state::hud_visible(*ss)!=true || ss->watched>=0){idle("ATTENTE PISTE");return;}
 auto pc=state::car(unsigned(ss->player));
 if(!pc||!eligible_car(*pc)||!state::is_player(*pc)||state::ai_driving(*pc)){idle("PILOTE INACTIF");return;}
 // A missed formation-lap hook is common on resumed races. Require an
 // actual running race with progress, not merely session entry.
 if(!activated){
  auto lights=state::start_lights(*ss);
  if((lights&&*lights!=0)||(!race_signal&&pc->lap<=0&&!(lights&&*lights==0&&pc->speed>8.f))){idle("ATTENTE DEPART");return;}
  activated=true;swofty::log("[toe] active via native race state type=%u lap=%d player=%d event=%d",ss->type,pc->lap,ss->player,int(race_signal));
 }
 if(clock_s>=ids.expires||ids.player!=ss->player||ids.cars!=ss->cars){
 const auto t0=std::chrono::steady_clock::now();
 unsigned mate=32,matches=0,maxidx=32,maxmatches=0,maxnumber=0;
 auto pd=state::car_detail(unsigned(ss->player));auto pb=state::team_badge(unsigned(ss->player));
 for(unsigned i=0;i<ss->cars;++i){
  if(i==unsigned(ss->player))continue;
  auto q=state::car(i);if(!q||!state::is_racer(*q)||!state::ai_driving(*q))continue;
  auto detail=state::car_detail(i);
  bool same=false;
  if(pd&&detail&&state::has(*pd,SWOFTY_LIVE_HAVE_IDENTITY)&&state::has(*detail,SWOFTY_LIVE_HAVE_IDENTITY))same=pd->team_id==detail->team_id;
  else if(pb&&!pb->empty()){auto badge=state::team_badge(i);same=badge&&*badge==*pb;}
  if(same){mate=i;++matches;}
  auto name=state::driver_name(i);
  bool ismax=name&&max_driver(*name);
  if(!ismax&&detail){auto identity=state::driver_identity(*detail);ismax=identity&&max_driver(identity->last_name);}
  if(ismax){maxidx=i;++maxmatches;maxnumber=detail?state::race_number(*detail).value_or(0):0;}
 }
 if(matches!=1)mate=32;if(maxmatches!=1)maxidx=32;
 if(ids.maxidx!=maxidx||ids.maxnumber!=maxnumber){ids.title_expires=0;ids.title=false;}
 ids.mate=mate;ids.maxidx=maxidx;ids.maxnumber=maxnumber;ids.player=ss->player;ids.cars=ss->cars;ids.expires=clock_s+((mate==32||maxidx==32)?2.0:8.0);
 const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
 swofty::log("[toe] roster refresh mate=%u Max=%u player=%d elapsed_ms=%.2f",mate,maxidx,ss->player,ms);
 }
 const unsigned mate=ids.mate,maxidx=ids.maxidx;
 if(rivalmode&&maxidx<ss->cars&&clock_s>=ids.title_expires){ids.title=title_close(ids.maxnumber);ids.title_expires=clock_s+30.0;}
 const bool title=ids.title;
 if(requested==Mode::Native&&(!rivalmode||maxidx==mate||maxidx>=ss->cars)){
  release();status("ORDRES NATIFS");rival_tone(rivalmode?mfd::Tone::amber:mfd::Tone::white);
  decision(!rivalmode?"off":maxidx==mate?"manual_native":"no_unique_max",maxidx,Profile::Native,{},false,title,0,pc->position);
  return;
 }
 auto roster=live::cars();
 auto findcar=[&](unsigned i){return std::find_if(roster.begin(),roster.end(),[&](const live::Car& c){return c.index()==i&&c.handle()!=nullptr&&c.is_ai();});};
 auto valid=[&](unsigned i)->std::optional<state::Car>{if(i>=ss->cars)return{};auto c=state::car(i);return c&&eligible_car(*c)&&state::ai_driving(*c)?c:std::nullopt;};
 auto gap=[](const state::Car& c){return state::gap_ahead_ms(c).value_or(-1);};
 std::array<std::optional<state::Car>,32> frame{};
 bool frame_ready=false;
 auto input=[&](unsigned i,const state::Car &c){
  toe::Input s{};s.eligible=true;s.front=c.position>1&&gap(c)>0&&gap(c)<=1800;
  if(!frame_ready){for(unsigned j=0;j<ss->cars;++j)frame[j]=state::car(j);frame_ready=true;}
  for(unsigned j=0;j<ss->cars;++j){
   if(j==i)continue;const auto& other=frame[j];
   if(!other||other->lap!=c.lap||std::abs(other->position-c.position)!=1||!eligible_car(*other))continue;
   if(other->position==c.position+1&&gap(*other)>0&&gap(*other)<=1200)s.behind=true;
   if(s.front&&other->position==c.position-1&&other->position>1&&gap(*other)>0&&gap(*other)<=1200)s.queue=true;
  }
  auto energy=state::ers_fraction(c);s.low_energy=energy&&*energy<0.1f;return s;
 };
 auto near_player=[&](const state::Car &c){
  if(c.lap!=pc->lap)return false;
  if(c.position==pc->position+1)return toe::nemesis_gap_close(rivalmode,gap(c));
  if(pc->position==c.position+1)return toe::nemesis_gap_close(rivalmode,gap(*pc));
  return false;
 };
 if(teammate.car>=0&&teammate.car!=int(mate))teammate.clear();
 if(nemesis.car>=0&&(nemesis.car!=int(maxidx)||maxidx==mate))nemesis.clear();
 auto mc=valid(mate);auto mi=findcar(mate);
 if(mc&&mi!=roster.end()){
  toe::Input s{};
  if(requested==Mode::Auto)s=input(mate,*mc);
  else {s.eligible=true;auto energy=state::ers_fraction(*mc);s.low_energy=energy&&*energy<0.1f;}
  auto profile=toe::decide(requested,s);unsigned level=aggression;
  if(mate==maxidx){
   const bool close=near_player(*mc);
   if(requested==Mode::Auto&&rivalmode){profile=toe::nemesis_decide(rivalmode,s,close,title);level=toe::nemesis_strength(rivalmode,close,title);decision("auto_teammate",mate,profile,s,close,title,mc->position,pc->position);}
   else decision(rivalmode?"manual_override":"off",mate,profile,s,close,title,mc->position,pc->position);
  }
  maintain(teammate,*mi,profile,level);verify(teammate,*mi,roster);
  if(profile==Profile::Native)status(requested==Mode::Native?"ORDRES NATIFS":"AUTO - LIBRE");
  else if(!teammate.supported)status("CHAMPS INDISPO",mfd::Tone::amber);
  else if(!teammate.verified){char label[17];std::snprintf(label,sizeof(label),"ATTENTE %u/%u",teammate.verified,teammate.attempted);status(label,mfd::Tone::amber);}
  else {char label[17];std::snprintf(label,sizeof(label),"%s %u/%u",pname(profile),teammate.verified,teammate.attempted);status(label,teammate.verified==teammate.attempted?mfd::Tone::green:mfd::Tone::amber);}
 }else{teammate.clear();status("EQUIPIER ABSENT",mfd::Tone::amber);}
 auto rc=valid(maxidx);auto ri=findcar(maxidx);
 if(rivalmode&&maxidx!=mate&&rc&&ri!=roster.end()){
  auto s=input(maxidx,*rc);bool close=near_player(*rc);
  auto profile=toe::nemesis_decide(rivalmode,s,close,title);
  decision("auto_rival",maxidx,profile,s,close,title,rc->position,pc->position);
  maintain(nemesis,*ri,profile,toe::nemesis_strength(rivalmode,close,title));verify(nemesis,*ri,roster);
  rival_tone(nemesis.verified?mfd::Tone::red:mfd::Tone::amber);
 }else{nemesis.clear();rival_tone(!rivalmode?mfd::Tone::white:(maxidx==mate&&requested==Mode::Auto&&teammate.verified?mfd::Tone::red:mfd::Tone::amber));
 if(!rivalmode&&maxidx!=mate)decision("off",maxidx,Profile::Native,{},false,title,0,pc->position);
 else if(rivalmode&&maxidx!=mate)decision("rival_unavailable",maxidx,Profile::Native,{},false,title,0,pc->position);
 else if(rivalmode&&maxidx==mate&&!mc)decision("teammate_unavailable",maxidx,Profile::Native,{},false,title,0,pc->position);
 }
 if(heartbeat>=10){
  heartbeat=0;const bool shared=maxidx==mate&&maxidx<ss->cars;const auto& actual=shared?teammate:nemesis;
  swofty::log("[toe] teammate=%u mode=%d profile=%s accepted=%u verified=%u Max=%u mode=%u source=%s profile=%s accepted=%u verified=%u player=P%d",mate,int(requested),pname(teammate.applied),teammate.supported,teammate.verified,maxidx,rivalmode,shared?(requested==Mode::Auto&&rivalmode?"auto_teammate":"manual_override"):"auto_rival",pname(actual.applied),actual.supported,actual.verified,pc->position);
 }
}
SWOFTY_ON_LOAD {
 auto a=ev::subscribe("session.start",session_start);auto b=ev::subscribe("race.start",start);
 auto c=ev::subscribe("session.end",reset);auto d=ev::subscribe("session.unload",reset);
 ev::subscribe("pause",pause_cb);ev::subscribe("resume",resume_cb);
 ev::on<mfd::events::Row>().after(row);
 auto t=ev::on_frame(tick);
 swofty::log("[toe] v0.3.4 race rebind and overtaking experiment loaded | combat duel=5000ms rival duel=2500ms | session=%s race=%s end=%s unload=%s tick=%s | experimental racecraft only",
 ev::name(a),ev::name(b),ev::name(c),ev::name(d),ev::name(t));
}
SWOFTY_ADDON()
