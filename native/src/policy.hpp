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
}
