#include "policy.hpp"
#include <cassert>
using namespace toe;
int main(){
 Input s{};assert(decide(Mode::Attack,s)==Profile::Native);
 s.eligible=true;assert(decide(Mode::Auto,s)==Profile::Native);
 s.front=true;assert(decide(Mode::Auto,s)==Profile::Attack);
 s.behind=true;assert(decide(Mode::Auto,s)==Profile::Battle);
 s.front=false;assert(decide(Mode::Auto,s)==Profile::Defend);
 s.behind=false;s.queue=true;assert(decide(Mode::Auto,s)==Profile::Attack);
 s.low_energy=true;assert(decide(Mode::Attack,s)==Profile::Calm);
 s.low_energy=false;assert(decide(Mode::Attack,s)==Profile::Attack);
 s.queue=false;assert(decide(Mode::Attack,s)==Profile::Attack);
 assert(decide(Mode::Defend,s)==Profile::Defend);
 assert(decide(Mode::Calm,s)==Profile::Calm);
 assert(decide(Mode::Native,s)==Profile::Native);
 s.eligible=false;assert(decide(Mode::Defend,s)==Profile::Native);
 s={};s.eligible=true;
 assert(nemesis_decide(0,s,true,true)==Profile::Native);
 assert(nemesis_decide(1,s,false,false)==Profile::Native);
 assert(nemesis_decide(2,s,false,false)==Profile::Attack);
 assert(nemesis_decide(2,s,true,false)==Profile::Battle);
 assert(nemesis_decide(1,s,true,true)==Profile::Battle);
 s.low_energy=true;assert(nemesis_decide(2,s,true,true)==Profile::Calm);
 s.eligible=false;assert(nemesis_decide(2,s,true,true)==Profile::Native);
 assert(nemesis_strength(1,false,true)==1);
 assert(nemesis_strength(1,true,true)==2);
 assert(nemesis_strength(2,false,false)==2);
 assert(!nemesis_gap_close(0,1000));
 assert(!nemesis_gap_close(2,-1));
 assert(!nemesis_gap_close(2,0));
 assert(nemesis_gap_close(2,2501));
 assert(nemesis_gap_close(2,5000));
 assert(!nemesis_gap_close(2,5001));
 assert(nemesis_gap_close(1,2500));
 assert(!nemesis_gap_close(1,2501));
 s={};s.eligible=true;
 assert(nemesis_decide(2,s,nemesis_gap_close(2,4999),false)==Profile::Battle);
 assert(nemesis_decide(2,s,nemesis_gap_close(2,5001),false)==Profile::Attack);
 s.low_energy=true;
 assert(nemesis_decide(2,s,nemesis_gap_close(2,5000),false)==Profile::Calm);
 s={};s.eligible=true;s.front=true;s.queue=true;
 assert(nemesis_decide(2,s,false,false)==Profile::Attack);
 s.behind=true;assert(nemesis_decide(2,s,false,false)==Profile::Battle);
 s.front=false;s.queue=false;assert(nemesis_decide(2,s,false,false)==Profile::Defend);
 assert(decide(Mode::Native,s)==Profile::Native);
}
