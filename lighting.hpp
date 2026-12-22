#pragma once
#include <atomic>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include "native_shutter.hpp"
namespace lighting {
enum Control { Bloom, Radius, Threshold, Streaks, Flare, AO, Fog, CA, Count };
inline constexpr const char *names[]={"Bloom intensity","Bloom radius (sigma)","Bloom threshold","Light streaks","Lens flare intensity","Ambient occlusion intensity","Volumetric fog scale","Chromatic aberration (custom)"};
inline constexpr const char *keys[]={"Bloom","Radius","Threshold","Streaks","Flare","AO","Fog","ChromaticAberration"};
inline constexpr int steps[]={0,50,75,100,125,150,200,250,300,400,600,800};
inline constexpr int step_count=12;
inline constexpr int max_step[Count]={11,9,9,9,9,8,8,7};
inline constexpr int neutral=3;
inline bool is_native(int k,int v){return v==(k==CA?7:neutral);}
inline int display_value(int k,int v){return k==CA&&v==7?-1:steps[v];}
inline std::array<std::atomic<int>,Count> values{};
inline std::atomic<int> grade{0};
inline std::atomic<int> rockport{4}; // 25% increments, 0..200%
inline std::atomic<int> defocus{0},vignette{0};
inline constexpr int grade_variant_count=25;
inline int clamp_rockport(int v){return v<0?0:v>8?8:v;}
inline int grade_variant(){int g=grade.load();if(g!=5)return g;int r=clamp_rockport(rockport.load());return r?4+r:0;}
inline std::atomic<bool> bloom_test{false};
// Grade presets are intentionally mild display-space RGB balance, not a new HDR transfer function.
inline constexpr const char *grade_names="Native Default\0Natural Broadcast\0Cinematic Golden Hour\0Cinematic Night\0Realistic Rain\0Rockport Atmosphere\0";
inline constexpr int presets[6][Count]={{3,3,3,3,3,3,3,3},{3,3,3,2,2,4,3,3},{8,5,2,6,4,5,5,3},{9,6,3,7,5,5,4,3},{5,5,3,4,2,5,6,3},{4,5,2,4,3,4,4,3}};
inline int kind(uint64_t h){
 switch(h){
 case 0x319c7cc35bf3f9f7ull:return Bloom;
 case 0x03172a7d332436eaull:case 0x12a7a21e18468ba8ull:case 0x16f12a847331c024ull:case 0x3c27eb30ff8ad5b4ull:case 0x63a51b4f28600d82ull:case 0xffd0f2373719eb1full:return Radius;
 case 0xc13bc2c4d722ee9dull:return Threshold;
 case 0x8968dddd930848afull:return Streaks;
 case 0xc31ed5fc89e5edf3ull:return Flare;
 case 0x8dd08bb24fc0f31aull:case 0x6445d3d1bd40f993ull:return AO;
 case 0x2122ada3df3bee35ull:case 0xef39ce0f1c8ec073ull:return Fog;
 case 0x527b8eb277113050ull:case 0xb770d200d46535ddull:case 0xc10b4b9375cdb486ull:return CA;
 default:return -1;
 }
}
inline int nearest(int v,int k){int i=0;for(int j=1;j<=max_step[k];++j)if(std::abs(v-steps[j])<std::abs(v-steps[i]))i=j;return i;}
inline int clamp_grade(int v){return v>=0 && v<=5?v:0;}
inline void load(){
 for(int i=0;i<Count;++i){int raw=static_cast<int>(GetPrivateProfileIntA("Lighting",keys[i],i==CA?0:100,".\\F125Enhanced.ini"));int x=i==CA&&raw<0?7:nearest(raw,i);if(i==CA&&raw>=0&&x==7)x=6;values[i].store((i==Radius||i==Threshold)&&x==0?1:x);}
 grade.store(clamp_grade(GetPrivateProfileIntA("Lighting","Grade",0,".\\F125Enhanced.ini")));
 int rp=GetPrivateProfileIntA("Lighting","RockportStrength",100,".\\F125Enhanced.ini");rockport.store(clamp_rockport(((rp<0?0:rp>200?200:rp)+12)/25));
}
inline void save(){
 char buf[16];for(int i=0;i<Count;++i){snprintf(buf,sizeof(buf),"%d",display_value(i,values[i].load()));WritePrivateProfileStringA("Lighting",keys[i],buf,".\\F125Enhanced.ini");}
 snprintf(buf,sizeof(buf),"%d",grade.load());WritePrivateProfileStringA("Lighting","Grade",buf,".\\F125Enhanced.ini");
 snprintf(buf,sizeof(buf),"%d",rockport.load()*25);WritePrivateProfileStringA("Lighting","RockportStrength",buf,".\\F125Enhanced.ini");
}
inline void apply_preset(int g){g=clamp_grade(g);for(int i=0;i<Count;++i)if(i!=CA)values[i].store(presets[g][i]);grade.store(g);save();}
inline std::string fp(float x){ // exact LLVM float hex syntax, avoiding rounded decimal constants
 double d=static_cast<double>(x);unsigned long long u=0;static_assert(sizeof(u)==sizeof(d));memcpy(&u,&d,sizeof(u));char b[32];snprintf(b,sizeof(b),"0x%016llX",u);return b;
}
inline bool scale_def(std::string &ir,const std::string &id,const std::string &expr,float f,bool add=false){
 const std::string anchor="  %"+id+" = "+expr;
 const std::string raw="%f125_light_"+id;
 return native_shutter::replace_once(ir,anchor,"  "+raw+" = "+expr+"\n  %"+id+" = "+(add?"fadd":"fmul")+" fast float "+raw+", "+fp(f));
}
inline bool patch(std::string &ir,uint64_t h,int v,int g,bool test=false){
 int k=kind(h);if(k<0||v<0||v>max_step[k]||g<0||g>=grade_variant_count)return false;
 float f=test?8.0f:steps[v]/100.0f;
 if((k==Radius||k==Threshold)&&v==0)return false;
 if(!is_native(k,v)){
 switch(k){
 case Bloom:if(!scale_def(ir,"108","extractvalue %dx.types.CBufRet.f32 %107, 1",f))return false;break;
 case Radius:
 if(h==0x03172a7d332436eaull||h==0x12a7a21e18468ba8ull){if(!scale_def(ir,"89","extractvalue %dx.types.CBufRet.f32 %88, 0",f))return false;}
 else if(!scale_def(ir,"127","extractvalue %dx.types.CBufRet.f32 %126, 0",f))return false;break;
 case Threshold:
 // The native threshold is log2-domain gain: raising the physical threshold reduces prepass gain.
 if(!scale_def(ir,"164","extractvalue %dx.types.CBufRet.f32 %163, 0",-std::log2(f),true))return false;break;
 case Streaks:
 for(int i=0;i<3;++i)if(!scale_def(ir,std::to_string(38+i),"fmul fast float %"+std::to_string(35+i)+", 2.500000e-01",f))return false;break;
 case Flare:if(!scale_def(ir,"30","fmul fast float %11, %3",f))return false;break;
 case AO:
 if(h==0x8dd08bb24fc0f31aull){if(!scale_def(ir,"1272","extractvalue %dx.types.CBufRet.f32 %1271, 1",f))return false;}
 else if(!scale_def(ir,"410","extractvalue %dx.types.CBufRet.f32 %409, 1",f))return false;break;
 case CA: {
 // Register 32 (byte 512), component x, confirmed by captured disassembly.
 // Guard exact coefficient, zero test and both displacement multiplies.
 const bool a=h==0x527b8eb277113050ull;
 const std::string id=a?"63":"61", cb=a?"62":"60";
 const std::string handle=a?"9":"7";
 const std::string load="  %"+cb+" = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %"+handle+", i32 32)";
 if(ir.find(load)==std::string::npos)return false;
 if(ir.find("fcmp fast une float %"+id+", 0.000000e+00")==std::string::npos)return false;
 if(ir.find("fmul fast float %"+id+", %"+(a?"66":"64"))==std::string::npos ||
    ir.find("fmul fast float %"+id+", %"+(a?"67":"65"))==std::string::npos)return false;
 // Absolute coefficient, not a multiplier of the engine's value.
 // Native displacement is distortedUV-originalUV, which vanishes with identity lens distortion.
 // Custom uses centered screen UV, keeping the native three-channel sampling and lens transform.
 const std::string expr="extractvalue %dx.types.CBufRet.f32 %"+cb+", 0";
 if(!native_shutter::replace_once(ir,"  %"+id+" = "+expr,"  %"+id+" = fadd float 0.000000e+00, "+fp(.00058f*f)))return false;
 if(g%5 && !native_shutter::replace_once(ir,"fcmp fast une float %"+id+", 0.000000e+00","fcmp fast une float 1.000000e+00, 0.000000e+00"))return false;
 if(v!=0 || g%5){
 // casActive (register 34.x) selects the single textureLoad path.
 // Preserve numeric SSA numbering and CFG predecessors; force its comparison true.
 const std::string casid=a?"47":"45", casval=a?"46":"44";
 if(!native_shutter::replace_once(ir,"  %"+casid+" = icmp eq i32 %"+casval+", 0","  %"+casid+" = icmp eq i32 0, 0"))return false;
 const std::string dx=a?"66":"64",dy=a?"67":"65",ux=a?"11":"9",uy=a?"12":"10",wx=a?"43":"41",wy=a?"44":"42";
 // Centered radial displacement, attenuated by normalized radius squared.
 // Named temporaries preserve original numerical SSA IDs.
 const std::string radial=
 "  %f125_ca_x = fadd fast float %"+ux+", -5.000000e-01\n"
 "  %f125_ca_y = fadd fast float %"+uy+", -5.000000e-01\n"
 "  %f125_ca_x2 = fmul fast float %f125_ca_x, %f125_ca_x\n"
 "  %f125_ca_y2 = fmul fast float %f125_ca_y, %f125_ca_y\n"
 "  %f125_ca_r2 = fadd fast float %f125_ca_x2, %f125_ca_y2\n"
 "  %f125_ca_falloff = fmul fast float %f125_ca_r2, 2.000000e+00\n";
 if(!native_shutter::replace_once(ir,"  %"+dx+" = fsub fast float %"+wx+", %"+ux,radial+"  %"+dx+" = fmul fast float %f125_ca_x, %f125_ca_falloff"))return false;
 if(!native_shutter::replace_once(ir,"  %"+dy+" = fsub fast float %"+wy+", %"+uy,"  %"+dy+" = fmul fast float %f125_ca_y, %f125_ca_falloff"))return false;
 }
 break;
 }
 case Fog:if(!scale_def(ir,"50","extractvalue %dx.types.CBufRet.f32 %49, 0",f))return false;break;
 }
 }
 if(k==Bloom && g){
 // Final tonemap RGB only; preserve alpha, native curve, exposure and HDR encoding.
 // Saturation is a small luma mix, followed by mild per-channel balance.
 constexpr float rgb[5][3]={{1,1,1},{1,1,1},{1.055f,1.015f,.94f},{.985f,1,1.035f},{.95f,1,1.045f}};
 constexpr float sat[5]={1,.97f,1.04f,.96f,.88f};
 float balance[3]={1,1,1}, saturation=1.f;
 if(g<5){for(int i=0;i<3;++i)balance[i]=rgb[g][i];saturation=sat[g];}
 else {const float a=float(g-4)*.25f;balance[0]=1.f+.10f*a;balance[1]=1.f+.035f*a;balance[2]=1.f-.20f*a;saturation=1.f-.18f*a;}
 const std::string first="  call void @dx.op.storeOutput.f32(i32 5, i32 0, i32 0, i8 0, float %287)";
 auto at=ir.find(first);if(at==std::string::npos)return false;
 std::string code;
 for(int i=0;i<3;++i)code+="  %f125_l"+std::to_string(i)+" = fmul fast float %"+std::to_string(287+i)+", "+fp(i==0?.2126f:i==1?.7152f:.0722f)+"\n";
 code+="  %f125_l01 = fadd fast float %f125_l0, %f125_l1\n  %f125_luma = fadd fast float %f125_l01, %f125_l2\n";
 for(int i=0;i<3;++i){std::string n=std::to_string(i);code+="  %f125_delta"+n+" = fsub fast float %"+std::to_string(287+i)+", %f125_luma\n  %f125_sat"+n+" = fmul fast float %f125_delta"+n+", "+fp(saturation)+"\n  %f125_mix"+n+" = fadd fast float %f125_sat"+n+", %f125_luma\n  %f125_rgb"+n+" = fmul fast float %f125_mix"+n+", "+fp(balance[i])+"\n";}
 ir.insert(at,code);
 for(int i=0;i<3;++i)if(!native_shutter::replace_once(ir,"i8 "+std::to_string(i)+", float %"+std::to_string(287+i)+")","i8 "+std::to_string(i)+", float %f125_rgb"+std::to_string(i)+")"))return false;
 }
 if(k==CA && g){
 const int soft=g%5, shade=g/5;
 const bool wide=h==0x527b8eb277113050ull;
 const std::string x=wide?"11":"9", y=wide?"12":"10";
 auto anchor=ir.find("  %"+y+" = ");if(anchor==std::string::npos)return false;
 auto enduv=ir.find('\n',anchor);if(enduv==std::string::npos)return false;
 ir.insert(enduv+1,
 "  %lx = fsub float %"+x+", 5.000000e-01\n  %ly = fsub float %"+y+", 5.000000e-01\n"
 "  %lxx = fmul float %lx, %lx\n  %lyy = fmul float %ly, %ly\n"
 "  %lr = fadd float %lxx, %lyy\n  %ledge = fsub float %lr, 1.250000e-01\n"
 "  %ls = fmul float %ledge, 4.000000e+00\n  %lpos = fcmp ogt float %ls, 0.000000e+00\n  %lzero = select i1 %lpos, float %ls, float 0.000000e+00\n  %lhigh = fcmp ogt float %lzero, 1.000000e+00\n  %lm = select i1 %lhigh, float 1.000000e+00, float %lzero\n"
 "  %lw = fmul float %lm, "+fp(soft*.20f+(soft>2?.10f*(soft-2):0.f))+"\n  %lv = fmul float %lr, "+fp(-.25f*shade-(shade>2?.15f*(shade-2):0.f))+"\n  %lvig = fadd float %lv, 1.000000e+00\n");
 unsigned stores=0;
 // Use a normalized 3x3 binomial kernel at fixed UV. Leave alpha intact.
 std::string out; unsigned taps=0,channels=0;
 std::vector<std::string> ids;
 for(size_t p=0;p<ir.size();){
  auto end=ir.find('\n',p);auto line=ir.substr(p,end-p);p=end==std::string::npos?ir.size():end+1;
  auto eq=line.find(" = ");
  if(soft && eq!=std::string::npos && (line.find("@dx.op.sampleLevel.f32(")!=std::string::npos || line.find("@dx.op.sample.f32(")!=std::string::npos) && line.find("call ")!=std::string::npos){
   auto off=line.find(", i32 0, i32 0, i32 ");
   if(off!=std::string::npos){
    // Blur residual is computed exclusively at fixed UV, never at shifted CA coordinates.
    auto fixed=line;
    auto uv=fixed.find(", float %",fixed.find("@dx.op.sample"));
    if(uv==std::string::npos)return false;
    auto mid=fixed.find(',',uv+1),stop=fixed.find(',',mid+1);
    if(mid==std::string::npos||stop==std::string::npos||stop>=off)return false;
    fixed.replace(uv,stop-uv,", float %"+x+", float %"+y);
    off=fixed.find(", i32 0, i32 0, i32 ");
    if(off==std::string::npos)return false;
    out+="  %lensbase"+std::to_string(taps)+fixed.substr(eq)+"\n";
    ids.push_back(line.substr(2,eq-2));
    for(int j=0;j<9;j++){
     auto rhs=fixed.substr(eq);rhs.replace(off-eq,14,", i32 "+std::to_string(j%3-1)+", i32 "+std::to_string(j/3-1));
     out+="  %lens"+std::to_string(taps)+"t"+std::to_string(j)+rhs+"\n";
    }++taps;
   }
  }
  if(eq!=std::string::npos && line.find("extractvalue %dx.types.ResRet.f32 ")!=std::string::npos){
   for(size_t n=0;n<ids.size();++n){
    auto pos=line.find(" "+ids[n]+", ");if(pos==std::string::npos)continue;
    auto c=line.substr(pos+ids[n].size()+3,1);if(c!="0"&&c!="1"&&c!="2")continue;
    auto b="%soft"+std::to_string(channels++);out+="  "+b+"src"+line.substr(eq)+"\n";
    out+="  "+b+"center = extractvalue %dx.types.ResRet.f32 %lensbase"+std::to_string(n)+", "+c+"\n";
    std::string sum;
    for(int j=0;j<9;j++){
     auto t=b+"t"+std::to_string(j);
     out+="  "+t+" = extractvalue %dx.types.ResRet.f32 %lens"+std::to_string(n)+"t"+std::to_string(j)+", "+c+"\n";
     if(j%2 || j==4){
      auto w=t+"weighted";
      out+="  "+w+" = fmul fast float "+t+(j==4?", 4.000000e+00\n":", 2.000000e+00\n");
      t=w;
     }
     if(!j)sum=t;else{auto tmp=b+"s"+std::to_string(j);out+="  "+tmp+" = fadd fast float "+sum+", "+t+"\n";sum=tmp;}
    }
    out+="  "+b+"avg = fmul fast float "+sum+", 6.250000e-02\n  "+b+"diff = fsub fast float "+b+"avg, "+b+"center\n  "+b+"mix = fmul fast float "+b+"diff, %lw\n";
    line=line.substr(0,eq)+" = fadd fast float "+b+"src, "+b+"mix";break;
   }
  }
  if(shade && line.find("call void @dx.op.storeOutput.f32(i32 5, i32 0, i32 0, i8 ")!=std::string::npos){
   auto i=line.find(", float ");auto z=line.find(')',i);
   if(i!=std::string::npos && z!=std::string::npos && line[i-1]>='0' && line[i-1]<='2'){
    auto name="%vigout"+std::to_string(stores++);out+="  "+name+" = fmul float "+line.substr(i+8,z-i-8)+", %lvig\n";line.replace(i+8,z-i-8,name);
   }
  }
  out+=line+"\n";
 }
 if((soft&&!channels)||(shade&&!stores))return false;
 ir.swap(out);
 }
 return !is_native(k,v) || ((k==Bloom||k==CA) && g);
}
inline ComPtr<IDxcBlob> build(const void *code,size_t size,uint64_t h,int v,int g,bool test=false){
 return native_shutter::build_ir(code,size,[=](std::string &ir){return patch(ir,h,v,g,test);});
}
}
