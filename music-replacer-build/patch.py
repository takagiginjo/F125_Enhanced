from pathlib import Path
import json
root=Path('upstream/music-replacer')
bank=root/'helper/src/banks.hpp'
main=root/'helper/src/main.cpp'
manifest=root/'swofty.json'
a=bank.read_text(encoding='utf-8-sig')
b=main.read_text(encoding='utf-8-sig')
j=json.loads(manifest.read_text(encoding='utf-8-sig'))
assert j['id']=='sedz.music-replacer' and j['version']=='1.0.4'
def once(s,old,new):
    assert s.count(old)==1, old
    return s.replace(old,new,1)
func=r'''
// Retiming of terminal fade-out automation for Wwise v150 single-clip Opus tracks.
inline std::string retime_terminal_fade(Bytes &m, const Obj &t, uint32_t source,
                                       double old_ms, double new_ms)
{
    const size_t b=t.at, end=b+t.size;
    if (end>m.size() || t.size<79 || get<uint32_t>(m,b+5)!=1 ||
        get<uint32_t>(m,b+9)!=kOpus || get<uint32_t>(m,b+14)!=source ||
        get<uint32_t>(m,b+23)!=1 || get<uint32_t>(m,b+31)!=source)
        return "unsupported clip layout; fade unchanged";
    double play=get<double>(m,b+39), begin=get<double>(m,b+47),
           trim=get<double>(m,b+55), dur=get<double>(m,b+63);
    if (!std::isfinite(play)||!std::isfinite(begin)||!std::isfinite(trim)||
        !std::isfinite(dur)||std::fabs(dur-old_ms)>=2.0||
        std::fabs(begin)>1.0||std::fabs(play)>1.0||trim>1.0||trim<-5000.0)
        return "nonstandard clip timing; fade unchanged";
    double old_clip=dur+trim;
    if(old_clip<=0||!std::isfinite(new_ms)||new_ms<=0)
        return "invalid clip duration; fade unchanged";
    uint32_t n=get<uint32_t>(m,b+75);
    if(n>256) return "unsupported automation count; fade unchanged";
    size_t p=b+79;
    std::vector<std::pair<size_t,float>> edits;
    unsigned matched=0,skipped=0,other=0;
    for(uint32_t j=0;j<n;++j){
        if(end-p<12) return "truncated automation header; fade unchanged";
        uint32_t index=get<uint32_t>(m,p),type=get<uint32_t>(m,p+4),count=get<uint32_t>(m,p+8);
        p+=12;
        if(count>(end-p)/12) return "truncated automation graph; fade unchanged";
        if(index!=0||type!=4){if(type==0)++other;p+=12ull*count;continue;}
        if(count<2||count>256){++skipped;p+=12ull*count;continue;}
        std::vector<double>x;
        bool valid=true;
        for(uint32_t k=0;k<count;++k){
            double v=get<float>(m,p+12ull*k);
            if(!std::isfinite(v)||v<0||(!x.empty()&&v<x.back()))valid=false;
            x.push_back(v);
        }
        double last=x.back();
        auto near_end=[&](double z){return std::min(std::fabs(z-old_clip),std::fabs(z-old_ms))<=1000.0;};
        bool millis=near_end(last),seconds=near_end(last*1000.0);
        if(!valid||millis==seconds||last<=0){++skipped;p+=12ull*count;continue;}
        double scale=seconds?1000.0:1.0,target=new_ms/scale;
        double width=last-x[count-2],factor=width>target&&width>0?target/width:1.0;
        for(uint32_t k=0;k<count;++k){
            double y=(k==0&&x[k]==0.0&&count>2)?0.0:std::clamp(target-(last-x[k])*factor,0.0,target);
            edits.emplace_back(p+12ull*k,static_cast<float>(y));
        }
        ++matched;p+=12ull*count;
    }
    for(const auto&e:edits)put<float>(m,e.first,e.second);
    return "terminal fades moved="+std::to_string(matched)+", unmatched="+std::to_string(skipped)+
        ", volume graphs untouched="+std::to_string(other)+", old_ms="+std::to_string(old_ms)+", new_ms="+std::to_string(new_ms);
}
'''
a=once(a,'struct Replacement {',func+'\nstruct Replacement {')
a=once(a,'        auto len = retime(meta, t.at, t.size, old_ms, ms);','''        auto bc = chunks(meta);
        if (bc.count("BKHD") && bc["BKHD"].size >= 4 &&
            get<uint32_t>(meta,bc["BKHD"].at)==150) {
            r.warnings.push_back(std::string(kname)+" "+std::to_string(rp.slot)+
                ": Enhanced: "+retime_terminal_fade(meta,t,media,old_ms,ms));
        } else {
            r.warnings.push_back(std::string(kname)+" "+std::to_string(rp.slot)+
                ": Enhanced: bank is not v150; fade unchanged");
        }
        auto len = retime(meta, t.at, t.size, old_ms, ms);''')
b=once(b,'std::string sig = stamp(meta_src) + "|" + stamp(music_src);',
       'std::string sig = "enhanced-fade-v1|" + stamp(meta_src) + "|" + stamp(music_src);')
j['version']='1.0.5'
j['name']='Music Replacer Enhanced (Fade Test)'
j['description']='Experimental terminal fade retiming for long replacement tracks. Preserves existing song conversion and addon ID.'
bank.write_text(a,encoding='utf-8')
main.write_text(b,encoding='utf-8')
manifest.write_text(json.dumps(j,indent=2)+'\n',encoding='utf-8')
