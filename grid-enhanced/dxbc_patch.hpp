#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
#include <array>
#include <cmath>
#include <algorithm>
namespace grid {
using W=uint32_t;
using Bytes=std::vector<uint8_t>;
inline uint64_t fnv(const void *p,size_t n){uint64_t h=14695981039346656037ull;auto b=(const uint8_t*)p;while(n--){h^=*b++;h*=1099511628211ull;}return h;}
inline W get(const uint8_t*p){W x;memcpy(&x,p,4);return x;}
inline void put(uint8_t*p,W x){memcpy(p,&x,4);}
inline W fp(float x){W v;memcpy(&v,&x,4);return v;}
inline W rol(W x,unsigned s){return (x<<s)|(x>>(32-s));}
// MD5 compression with the DXBC retail final-block layout. Layout reference:
// Microsoft DirectXShaderCompiler lib/DxilHash/DxilHash.cpp, ComputeHashRetail.
// Independently expressed compression; not a cryptographic security check.
inline std::array<W,4> digest(const uint8_t* b,size_t n){
 std::array<W,4> st={0x67452301,0xefcdab89,0x98badcfe,0x10325476};
 static const auto k=[](){std::array<W,64>a{};for(int i=0;i<64;i++)a[i]=W(std::abs(std::sin(double(i+1)))*4294967296.0);return a;}();
 const unsigned shifts[16]={7,12,17,22,5,9,14,20,4,11,16,23,6,10,15,21};
 auto block=[&](const uint8_t*p){W w[16];memcpy(w,p,64);W a=st[0],bb=st[1],c=st[2],d=st[3];for(unsigned i=0;i<64;i++){W f,g;if(i<16){f=(bb&c)|(~bb&d);g=i;}else if(i<32){f=(d&bb)|(~d&c);g=(5*i+1)%16;}else if(i<48){f=bb^c^d;g=(3*i+5)%16;}else{f=c^(bb|~d);g=7*i%16;}W v=bb+rol(a+f+k[i]+w[g],shifts[(i/16)*4+i%4]);a=d;d=c;c=bb;bb=v;}st[0]+=a;st[1]+=bb;st[2]+=c;st[3]+=d;};
 size_t rem=n%64,full=n-rem;for(size_t i=0;i<full;i+=64)block(b+i);
 uint8_t tail[64]{};if(rem>=56){memcpy(tail,b+full,rem);tail[rem]=0x80;block(tail);memset(tail,0,64);}else{memcpy(tail+4,b+full,rem);tail[4+rem]=0x80;}
 put(tail,W(n*8));put(tail+60,W(1|n*2));block(tail);return st;
}
struct Edit {size_t instr,operand;W token,reg,temp;};
inline bool expand_vector(std::vector<W>& a){
 // Native unrolled sample pattern: preserve original vector decode, center
 // color, clamping and packed motion classification. Reuse the middle pair's
 // scratch registers and accumulator; it does not modify the span r2.
 if(a.size()!=1919||a[603]!=0x0c000032||a[945]!=0x0c000032||
    a[1128]!=0x08000036||a[1258]!=0x0c000032||a[1879]!=0x0700000e||
    a[609]!=0xbf471c72||a[951]!=0xbeaaaaaa)return false;
 std::vector<W> out(a.begin(),a.begin()+945);
 auto factors=[](std::vector<W>& v,size_t i,float x,float y){
   v[i]=v[i+1]=fp(x);v[i+2]=v[i+3]=fp(y);
 };
 factors(out,609,-31.f/32.f,-29.f/32.f);
 // Center + 2 initial taps + 14 pairs + one terminal tap = 32.
 for(int k=0;k<14;k++){
   std::vector<W> pair(a.begin()+945,a.begin()+1258);
   factors(pair,6,float(-27+4*k)/32.f,float(-25+4*k)/32.f);
   out.insert(out.end(),pair.begin(),pair.end());
 }
 std::vector<W> last(a.begin()+945,a.begin()+1128);
 factors(last,6,31.f/32.f,31.f/32.f);
 out.insert(out.end(),last.begin(),last.end());
 // The original final DIV reads RGB from r0.yzw, NOT r3.xyz.
 // Our replicated pair/single blocks accumulate all accepted RGB in r3.xyz.
 // Reconstruct the original terminal packing (r3.xxyz -> r0.yzw)
 // before copying r1.z (center + accepted tap weights) into r0.x.
 // Use the exact source swizzle witnessed at native DWORD 1870.
 if(a[1865]!=0x07000000||a[1866]!=0x001000e2||a[1870]!=0x00100906||
    a[1871]!=3||a[1872]!=0x07000000||a[1882]!=0x00100796)return false;
 const W numerator[]={0x05000036,0x001000e2,0,0x00100906,3};
 const W denominator[]={0x05000036,0x00100012,0,0x0010002a,1};
 out.insert(out.end(),std::begin(numerator),std::end(numerator));
 out.insert(out.end(),std::begin(denominator),std::end(denominator));
 out.insert(out.end(),a.begin()+1879,a.end());
 a.swap(out);a[1]=W(a.size());return true;
}
inline bool edit_words(std::vector<W>&a,bool mb,float shutter,float bloom,int grade,bool vector=false){

 const size_t decl=mb?47:101,first=mb?53:107;
 const W temps=mb?8:10;
 if(a.size()!=(mb?1919:981)||a[0]!=0x50051||a[1]!=a.size()||a[decl]!=0x02000068||a[decl+1]!=temps)return false;
 std::vector<Edit> edits;
 std::vector<W> prefix;
 auto mul=[&](W temp,W mask,W reg,std::array<float,4> scale){
  const W v[]={0x0c000038,0x00100002u|(mask<<4),temp,0x00308e46,0,0,reg,0x00004002,fp(scale[0]),fp(scale[1]),fp(scale[2]),fp(scale[3])};
  prefix.insert(prefix.end(),std::begin(v),std::end(v));
 };
 W added=0;
 if(mb&&shutter!=1){mul(temps,6,2,{1,shutter,shutter,1});added=1;edits={{480,483,0x0030801a,2,temps},{515,520,0x0030802a,2,temps}};}
 if(!mb){
  if(bloom!=1){W t=temps+added++;mul(t,1,4,{bloom,1,1,1});edits.push_back({668,673,0x00308006,4,t});}
  if(grade){constexpr std::array<float,4> rgb[]={{1,1,1,1},{.94f,.99f,1.07f,1},{1.08f,1.04f,.83f,1},{1,1,1,1},{1.055f,1.015f,.94f,1},{.985f,1,1.035f,1},{.95f,1,1.045f,1},{.97f,.99f,1.035f,1},{.94f,.98f,1.07f,1},{.91f,.97f,1.105f,1},{.88f,.96f,1.14f,1}};if(grade<0||grade>10)return false;W t=temps+added++;mul(t,7,13,rgb[grade]);edits.push_back({959,964,0x00308246,13,t});}
 }
 if(!added&&!vector)return false;
 for(auto e:edits){if(e.operand+3>=a.size()||a[e.operand]!=e.token||a[e.operand+1]!=0||a[e.operand+2]!=0||a[e.operand+3]!=e.reg)return false;W len=(a[e.instr]>>24)&127;if(len<3||e.operand+4>e.instr+len)return false;}
 if(vector&&(!mb||!expand_vector(a)))return false;
 // Descending offsets keep the exact captured instruction anchors valid.
 std::sort(edits.begin(),edits.end(),[](auto x,auto y){return x.operand>y.operand;});
 for(auto e:edits){W len=(a[e.instr]>>24)&127;a[e.instr]=(a[e.instr]&~0x7f000000u)|((len-2)<<24);a[e.operand]=0x00100000u|(e.token&0xfffu);a[e.operand+1]=e.temp;a.erase(a.begin()+e.operand+2,a.begin()+e.operand+4);}
 a[decl+1]=temps+added;a.insert(a.begin()+first,prefix.begin(),prefix.end());a[1]=W(a.size());
 size_t i=2;while(i<a.size()){W op=a[i]&2047;size_t len=(a[i]>>24)&127;if(op==53){if(i+1>=a.size())return false;len=a[i+1];}if(!len||len>a.size()-i)return false;i+=len;}return i==a.size();
}
inline bool sharpen_words(std::vector<W>& a,float strength){
 // Verified copy PS: 1.5*center - .125*(N+S+E+W), then native gain.
 // Change coefficients together to preserve DC gain, keep copy/black/alpha.
 if(a.size()!=295||a[0]!=0x00000051||a[236]!=0x0a000038||
    a[246]!=0x0d000032||a[242]!=0x3e000000||a[252]!=0x3fc00000)return false;
 for(size_t i=242;i<=244;i++)if(a[i]!=0x3e000000)return false;
 for(size_t i=252;i<=254;i++)if(a[i]!=0x3fc00000)return false;
 for(size_t i=242;i<=244;i++)a[i]=fp(0.125f*strength);
 for(size_t i=252;i<=254;i++)a[i]=fp(1.f+0.5f*strength);
 return true;
}
inline int bloom_kind(uint64_t h){
 switch(h){
 case 0x899d99d66bc0e513ull:case 0x9561e10064063148ull:case 0xd18c2de424e4638eull:case 0xe57e950f8e0634d4ull:return 3;
 case 0xa2aa95d68e4b27afull:case 0xdb1867e07038c749ull:return 4;
 case 0xd48997559fb29408ull:case 0x27273403edf37ae8ull:return 5;
 default:return -1;
 }
}
inline bool bloom_words(std::vector<W>&a,int kind,float f){
 if(f==1.f||f<=0.f)return false;
 size_t decl=0,at=0;std::vector<size_t> operands;W reg=0;
 if(kind==3||kind==4){
  decl=kind==3?41:34;at=kind==3?310:216;reg=2;
  if(a.size()!=(kind==3?1070:976)||a[0]!=0x50051||a[at]!=0x0b000038)return false;
  operands={at+3,at+7};
 }else if(kind==5){
  decl=50;reg=1;at=a.size()==270?113:a.size()==467?310:0;
  if(!at||a[0]!=0x51||a[at]!=0x09000000)return false;
  operands={at+5};
 }else return false;
 if(a[decl]!=0x02000068||a[decl+1]!=(kind==5?(a.size()==270?2u:5u):9u))return false;
 const W temp=a[decl+1];
 for(auto o:operands)if(o+3>=a.size()||a[o]!=0x0030800a||a[o+1]!=0||a[o+2]!=0||a[o+3]!=reg)return false;
 // Scale native bloomSigma (b0[2].x) or native bloomThreshold (b0[1].x).
 // Scalar temp.x; preserve the original opcodes, resource bindings and other components.
 const W mul[]={0x0a000038,0x00100012,temp,0x0030800a,0,0,reg,0x00004001,fp(f)};
 // Actual instruction length: opcode + 2 dest + 4 CB + 2 scalar immediate = 9.
 auto prefix=std::vector<W>(std::begin(mul),std::end(mul));prefix[0]=0x09000038;
 std::sort(operands.rbegin(),operands.rend());
 for(size_t o:operands){a[o]=0x0010000a;a[o+1]=temp;a.erase(a.begin()+o+2,a.begin()+o+4);}
 a[at]=(a[at]&~0x7f000000u)|((((a[at]>>24)&127)-2*W(operands.size()))<<24);
 ++a[decl+1];
 // insert immediately before first use, after all declarations.
 a.insert(a.begin()+at,prefix.begin(),prefix.end());a[1]=W(a.size());
 size_t i=2;while(i<a.size()){size_t len=(a[i]>>24)&127;if((a[i]&2047)==53){if(i+1>=a.size())return false;len=a[i+1];}if(!len||len>a.size()-i)return false;i+=len;}return i==a.size();
}
// Captured LUT generator CS_9dcf875c1b898c0f: ColorGradingParams at
// b5, whiteBalanceTempColor at byte 520 = b5[32].z. Only its seven
// exact reads are replaced; luminance thresholds (x/y) are untouched.
inline bool white_balance_words(std::vector<W>& a,float kelvin){
 if(a.size()!=3249||a[0]!=0x50051||a[1]!=a.size()||a[35]!=0x02000068||a[36]!=7||kelvin<4000.f||kelvin>10000.f)return false;
 struct Site{size_t instr,operand;W token;bool neg;};
 constexpr Site sites[]={{345,348,0x0030802a,false},{265,268,0x8030802a,true},{235,242,0x0030802a,false},{235,238,0x0030802a,false},{218,221,0x00308aa6,false},{115,120,0x0030802a,false},{106,109,0x0030802a,false}};
 for(auto e:sites){
  size_t j=e.operand+(e.neg?2:1);
  if(a[e.operand]!=e.token||(e.neg&&a[e.operand+1]!=0x41)||a[j]!=2||a[j+1]!=5||a[j+2]!=32)return false;
 }
 // Reuse a new scalar register so original scalar/swizzle and negation
 // semantics are maintained. All offsets processed in descending order.
 for(auto e:sites){
  size_t j=e.operand+(e.neg?2:1);
  W len=(a[e.instr]>>24)&127;if(len<5)return false;
  a[e.instr]=(a[e.instr]&~0x7f000000u)|((len-2)<<24);
  a[e.operand]=(e.neg?0x80100000u:0x00100000u)|(e.token==0x00308aa6?0x006u:0x00au);
  a[j]=7;a.erase(a.begin()+j+1,a.begin()+j+3);
 }
 a[36]=8;
 const W mov[]={0x05000036,0x00100012,7,0x00004001,fp(kelvin)};
 a.insert(a.begin()+41,std::begin(mov),std::end(mov));a[1]=W(a.size());
 size_t i=2;while(i<a.size()){size_t len=(a[i]>>24)&127;if((a[i]&2047)==53){if(i+1>=a.size())return false;len=a[i+1];}if(!len||len>a.size()-i)return false;i+=len;}return i==a.size();
}
inline Bytes patch(const void* raw,size_t n,bool mb,float shutter,float bloom,int grade,bool vector=false,float sharp=-1.f,int bk=-1,float factor=1.f,float white_balance=0.f){
 if(!raw||n<32||n>1024*1024)return{};auto b=(const uint8_t*)raw;
 auto h=fnv(raw,n);if(memcmp(b,"DXBC",4)||get(b+24)!=n||(white_balance>0?h!=0x9dcf875c1b898c0full:bk>=0?bloom_kind(h)!=bk:h!=(sharp>=0?0xb26c5d68456ea670ull:mb?0xbbd6b5af64984179ull:0x95ba586eec699442ull)))return{};
 auto old=digest(b+20,n-20);if(memcmp(old.data(),b+4,16))return{};
 W count=get(b+28);if(!count||count>64||32+count*4>n)return{};
 Bytes out(b,b+32+count*4);bool done=false;
 for(W i=0;i<count;i++){
  W off=get(b+32+4*i);if(off>n-8)return{};W size=get(b+off+4);if(size>n-off-8)return{};
  // Retain all other chunks including original root signature and reflection.
  put(out.data()+32+4*i,W(out.size()));size_t dst=out.size();out.insert(out.end(),b+off,b+off+8);
  if(!memcmp(b+off,"SHEX",4)){if(done||size%4)return{};std::vector<W>a(size/4);memcpy(a.data(),b+off+8,size);if(white_balance>0?!white_balance_words(a,white_balance):bk>=0?!bloom_words(a,bk,factor):sharp>=0?!sharpen_words(a,sharp):!edit_words(a,mb,shutter,bloom,grade,vector))return{};put(out.data()+dst+4,W(a.size()*4));auto p=(const uint8_t*)a.data();out.insert(out.end(),p,p+a.size()*4);done=true;}
  else out.insert(out.end(),b+off+8,b+off+8+size);
  while(out.size()%4)out.push_back(0);
 }
 if(!done)return{};put(out.data()+24,W(out.size()));auto sum=digest(out.data()+20,out.size()-20);memcpy(out.data()+4,sum.data(),16);return out;
}
}
