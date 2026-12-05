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
}
