#pragma once
namespace toe {
enum class Mode { Auto, Attack, Defend, Calm, Native };
enum class Profile { Native, Attack, Defend, Battle, Calm };
struct Input {
    bool eligible=false, front=false, behind=false, queue=false, low_energy=false;
};
inline Profile decide(Mode mode, Input s) {
    if(!s.eligible || mode==Mode::Native) return Profile::Native;
    if(mode==Mode::Calm) return Profile::Calm;
    if(mode==Mode::Attack) return s.low_energy?Profile::Calm:Profile::Attack;
    if(mode==Mode::Defend) return Profile::Defend;
    if(s.low_energy) return Profile::Calm;
    if((s.front||s.queue)&&s.behind) return Profile::Battle;
    if(s.front||s.queue) return Profile::Attack;
    if(s.behind) return Profile::Defend;
    return Profile::Native;
}
// Rival racecraft is per-car, not a forced target or a performance boost.
inline Profile nemesis_decide(unsigned mode,Input s,bool near_player,bool title_close){
 if(!mode||!s.eligible)return Profile::Native;
 if(s.low_energy)return Profile::Calm;
 if(near_player&&(mode==2||title_close))return Profile::Battle;
 if(s.front||s.queue)return s.behind?Profile::Battle:Profile::Attack;
 if(s.behind)return Profile::Defend;
 return mode==2?Profile::Attack:Profile::Native;
}
inline unsigned nemesis_strength(unsigned mode,bool near_player,bool title_close){
 return mode==2||(near_player&&title_close)?2u:1u;
}
}
