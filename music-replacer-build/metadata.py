from pathlib import Path
import json
root=Path('upstream/music-replacer')
main=root/'helper/src/main.cpp'
bank=root/'helper/src/banks.hpp'
manifest=root/'swofty.json'
s=main.read_text(encoding='utf-8')
b=bank.read_text(encoding='utf-8')
j=json.loads(manifest.read_text(encoding='utf-8'))
assert j['version']=='1.0.5'
def once(s, old, new):
    assert s.count(old)==1, old
    return s.replace(old,new,1)
s=once(s,'#include "tracks.hpp"','#include "tracks.hpp"\n#include <propsys.h>\n#include <propkey.h>\n#include <propvarutil.h>\n#include <shlobj.h>\n#include <cctype>\n#pragma comment(lib, "shell32.lib")\n#pragma comment(lib, "propsys.lib")')
s=once(s,'// every song is saved as 160 kbps Opus',r'''
struct SongText { std::string title, artist; };
std::string clean_text(std::string s)
{
    for (char &c : s) if (static_cast<unsigned char>(c)<32 || c==127) c=' ';
    const auto start=s.find_first_not_of(' '), end=s.find_last_not_of(' ');
    return start==std::string::npos ? std::string() : s.substr(start,end-start+1);
}
SongText from_filename(std::string name)
{
    name=clean_text(std::move(name));
    auto p=name.find(" - ");
    if(p!=std::string::npos && p>0 && p+3<name.size())
        return {clean_text(name.substr(p+3)),clean_text(name.substr(0,p))};
    return {name,{}};
}
std::string utf8_wide(const wchar_t *w)
{
    if(!w || !*w) return {};
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,w,-1,nullptr,0,nullptr,nullptr);
    if(n<=1) return {};
    std::string s(n,'\0');
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,w,-1,s.data(),n,nullptr,nullptr)) return {};
    s.pop_back(); return clean_text(std::move(s));
}
std::string property_text(IPropertyStore *store, REFPROPERTYKEY key)
{
    PROPVARIANT v; PropVariantInit(&v);
    std::string result;
    if(SUCCEEDED(store->GetValue(key,&v))){
        if(v.vt==(VT_VECTOR|VT_LPWSTR)){
            for(ULONG i=0;i<v.calpwstr.cElems;++i){
                auto a=utf8_wide(v.calpwstr.pElems[i]);
                if(!a.empty()){if(!result.empty())result+=", ";result+=a;}
            }
        }else{
            PWSTR str=nullptr;
            if(SUCCEEDED(PropVariantToStringAlloc(v,&str)))result=utf8_wide(str);
            CoTaskMemFree(str);
        }
    }
    PropVariantClear(&v);
    return result;
}
SongText import_text(const fs::path &path)
{
    auto t=from_filename(to_utf8(path.stem()));
    HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(SUCCEEDED(hr)||hr==RPC_E_CHANGED_MODE){
        IPropertyStore *store=nullptr;
        if(SUCCEEDED(SHGetPropertyStoreFromParsingName(path.c_str(),nullptr,GPS_DEFAULT,IID_PPV_ARGS(&store)))&&store){
            auto title=property_text(store,PKEY_Title);
            auto artist=property_text(store,PKEY_Music_Artist);
            if(!title.empty())t.title=title;
            if(!artist.empty())t.artist=artist;
            store->Release();
        }
        if(SUCCEEDED(hr))CoUninitialize();
    }
    return t;
}
SongText saved_text(const J::Value &v)
{
    auto t=from_filename(std::string(v["name"].as_string()));
    if(v.contains("title"))t.title=clean_text(std::string(v["title"].as_string()));
    if(v.contains("artist"))t.artist=clean_text(std::string(v["artist"].as_string()));
    return t;
}
std::string display_text(const SongText &t)
{
    return t.artist.empty()?t.title:t.artist+" - "+t.title;
}

// every song is saved as 160 kbps Opus''')
s=once(s,'            set_stage("Converting", 0);','            const auto tags=import_text(job.src);\n            set_stage("Converting", 0);')
s=once(s,'                                                    {"name", name},','                                                    {"name", name},\n                                                    {"title", tags.title},\n                                                    {"artist", tags.artist},')
s=once(s,'            playing = std::string((*s)["name"].as_string()) + " (" + clock((*s)["seconds"].as_double()) + ")";','            playing = display_text(saved_text(*s)) + " (" + clock((*s)["seconds"].as_double()) + ")";')
s=once(s,'        detail.push_back(J::Value::object({{"facts", std::move(facts)}}));',r'''
        detail.push_back(J::Value::object({{"facts", std::move(facts)}}));
        if(s && busy.empty()){
            auto tags=saved_text(*s);
            auto fields=J::Value::array({
                J::Value::object({{"text",J::Value::object({{"id","title"},{"label","In-game song title"},{"value",tags.title},{"max_len",256}})}}),
                J::Value::object({{"text",J::Value::object({{"id","artist"},{"label","In-game artist"},{"value",tags.artist},{"max_len",256}})}})
            });
            detail.push_back(J::Value::object({{"form",J::Value::object({{"id","metadata:"+k},{"fields",std::move(fields)},{"apply","Save song names"}})}}));
        }
''')
s=once(s,'    if (auto *c = ev.find("click")) {',r'''
    if(auto *sub=ev.find("submit")){
        std::string id((*sub)["form"].as_string());
        if(id.rfind("metadata:",0)==0){
            auto k=id.substr(9); int kind,slot;
            if(!parse_key(k,kind,slot)||!job_label(k).empty())return J::Value("none");
            auto title=clean_text(std::string((*sub)["values"]["title"].as_string()));
            auto artist=clean_text(std::string((*sub)["values"]["artist"].as_string()));
            if(title.empty())throw std::runtime_error("Song title cannot be empty");
            std::lock_guard<std::mutex> lock(g_mx);
            g.load();
            if(!g.songs().contains(k))return J::Value("none");
            g.songs()[k]["title"]=title;
            g.songs()[k]["artist"]=artist;
            if(!g.save())throw std::runtime_error("Cannot save song names");
            return J::Value::object({{"notice","Song names saved. Applied on next Play."}});
        }
    }
    if (auto *c = ev.find("click")) {''')
# Only label actually patched songs, including embedded themes. Keep cache independently rebuildable.
b=once(b,'    std::vector<std::string> warnings;\n};','    std::vector<std::string> warnings;\n    std::vector<std::pair<int,int>> applied;\n};')
b=once(b,'        put<double>(meta, px, std::max(0.0, ms - std::clamp(old_ms - vx, 0.0, 5000.0)));','        put<double>(meta, px, std::max(0.0, ms - std::clamp(old_ms - vx, 0.0, 5000.0)));\n        r.applied.emplace_back(static_cast<int>(rp.kind),rp.slot);')
s=once(s,'J::Value build(const J::Value &)',r'''
// Read only the original language table's validated key/value pairs. Never guess a key
// or write the stock .lng itself. The launcher merges lang.set ops at runtime.
using TextRows=std::map<std::string,std::string>;
uint32_t be32(const std::string &d,size_t p)
{
    if(p>d.size()||d.size()-p<4)throw std::runtime_error("Truncated LNG");
    uint32_t n=0;for(size_t i=0;i<4;++i)n=(n<<8)|static_cast<unsigned char>(d[p+i]);return n;
}
TextRows read_lng(const fs::path &path)
{
    auto d=read_text(path);size_t p=8;
    if(d.size()<8||d.compare(0,4,"LNGT")!=0)throw std::runtime_error("Unsupported LNG");
    auto chunk=[&](const char *tag,bool counted=false){
        if(p>d.size()||d.size()-p<8||d.compare(p,4,tag)!=0)throw std::runtime_error("Unexpected LNG chunk");
        size_t n=be32(d,p+4);p+=8;
        if(counted){size_t count=be32(d,p);p+=4;if(n%8||n/8!=count)throw std::runtime_error("Bad LNG row count");}
        if(p>d.size()||n>d.size()-p)throw std::runtime_error("Bad LNG chunk size");
        auto out=d.substr(p,n);p+=n;return out;
    };
    chunk("HSHS");chunk("HSHT");auto rows=chunk("SIDA",true),keys=chunk("SIDB"),vals=chunk("LNGB");
    if(p!=d.size())throw std::runtime_error("Unexpected LNG trailing bytes");
    auto str=[](const std::string &blob,size_t at){
        if(at>=blob.size())throw std::runtime_error("Bad LNG string offset");
        auto end=blob.find('\0',at);if(end==std::string::npos)throw std::runtime_error("Unterminated LNG string");
        return blob.substr(at,end-at);
    };
    TextRows out;
    for(size_t i=0;i<rows.size();i+=8)out.emplace(str(keys,be32(rows,i)),str(vals,be32(rows,i+4)));
    return out;
}
std::string ascii_lower(std::string s)
{
    for(char &c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;
}
bool slot_key(const std::string &k,int kind,int slot)
{
    const std::string prefix=kind?"lng_theme_music_track_":"lng_licensed_music_track_";
    if(k.rfind(prefix,0)!=0)return false;
    // Permit padded numbers and separate title/artist suffixes, but no other slot.
    size_t p=prefix.size();
    while(p<k.size()&&(k[p]<'0'||k[p]>'9'))++p;
    size_t q=p;while(q<k.size()&&k[q]>='0'&&k[q]<='9')++q;
    if(q==p||q-p>3)return false;
    if(std::atoi(k.substr(p,q-p).c_str())!=slot)return false;
    for(size_t i=q;i<k.size();++i)if(k[i]>='0'&&k[i]<='9')return false;
    return true;
}
bool lang_supported(const J::Value &params)
{
    for(auto list:{"stable","experimental"}){
        if(auto a=params["features"][list].if_array())for(const auto &v:*a)
            if(v.as_string()=="lang")return true;
    }
    return false;
}
size_t song_names(const J::Value &params,const J::Value &applied,J::Value &ops,J::Value &warnings)
{
    if(!lang_supported(params)){
        warnings.push_back("Enhanced: loader does not advertise lang support; audio only");
        return 0;
    }
    TextRows stock;
    try{
        auto p=call("game_original_lang",J::Value::object({{"code","eng"}}));
        if(!p.is_string())p=call("game_original_lang",J::Value::object({{"code","en"}}));
        if(!p.is_string())throw std::runtime_error("No original English language table");
        stock=read_lng(from_utf8(p.as_string()));
    }catch(const std::exception &e){warnings.push_back(std::string("Enhanced: song names skipped: ")+e.what());return 0;}
    size_t total=0;
    for(const auto &[k,v]:*g.songs().if_object()){
        if(!applied.contains(k))continue;
        int kind,slot;if(!parse_key(k,kind,slot))continue;
        const auto *t=find_track(kind,slot);
        auto tags=saved_text(v);
        if(tags.title.empty())continue;
        std::string artist=tags.artist.empty()?"Custom soundtrack":tags.artist;
        size_t matched=0;
        for(const auto &[lk,lv]:stock){
            if(!slot_key(lk,kind,slot))continue;
            // Replace stock title/artist only when their actual values identify the field.
            // Preserve any existing separators, formatting or line breaks.
            std::string val=lv, low=ascii_lower(lv), title=ascii_lower(t->title), art=ascii_lower(t->artist);
            auto ti=low.find(title), ar=low.find(art);
            std::vector<std::pair<size_t,std::pair<size_t,std::string>>> edits;
            if(ti!=std::string::npos)edits.push_back({ti,{title.size(),tags.title}});
            if(ar!=std::string::npos&&(ti==std::string::npos||ar>=ti+title.size()||ti>=ar+art.size()))
                edits.push_back({ar,{art.size(),artist}});
            if(edits.empty())continue;
            std::sort(edits.begin(),edits.end(),[](const auto &a,const auto &b){return a.first>b.first;});
            for(const auto &e:edits)val.replace(e.first,e.second.first,e.second.second);
            ops.push_back(J::Value::object({{"op","lang.set"},{"language","*"},{"key",lk},{"value",val}}));
            ++matched;++total;
        }
        if(!matched)warnings.push_back("Enhanced: "+k+": no matching stock song text; audio retained");
    }
    return total;
}
J::Value build(const J::Value &params)''')
s=once(s,'std::string sig = "enhanced-fade-v1|"','std::string sig = "enhanced-fade-v1-metadata-v1|"')
s=once(s,'fs::is_regular_file(out / "music.bnk", ec) && fs::is_regular_file(out / "streams.json", ec);','fs::is_regular_file(out / "music.bnk", ec) && fs::is_regular_file(out / "streams.json", ec) && fs::is_regular_file(out / "applied.json", ec);')
s=once(s,'    J::Value streams = J::Value::object();\n    if (fresh) {','    J::Value streams = J::Value::object(), applied = J::Value::object();\n    if (fresh) {')
s=once(s,'        fresh = err.ok() && streams.is_object();','        fresh = err.ok() && streams.is_object();\n        applied=J::parse(read_text(out/"applied.json"),&err);\n        fresh=fresh && err.ok() && applied.is_object();')
s=once(s,'        streams = J::Value::object();\n        for (auto &[id, wem] : r.streams)','        streams = J::Value::object();\n        applied=J::Value::object();\n        for(auto &[kind,slot]:r.applied)applied[key(kind,slot)]=true;\n        for (auto &[id, wem] : r.streams)')
s=once(s,'!write_file(out / "streams.json", J::dump(streams)) || !write_file(out / "sig.txt", sig))','!write_file(out / "streams.json", J::dump(streams)) || !write_file(out/"applied.json",J::dump(applied)) || !write_file(out / "sig.txt", sig))')
s=once(s,'    J::Value ops = J::Value::array();\n    auto put =','    if(applied.if_object()->empty())return J::Value::object({{"lines",J::Value::array({"No audio replacements applied"})},{"warnings",std::move(warnings)}});\n    J::Value ops = J::Value::array();\n    auto put =')
s=once(s,'        (r.kind == banks::soundtrack ? ns : nt)++;','        if(applied.contains(key(r.kind,r.slot)))(r.kind == banks::soundtrack ? ns : nt)++;')
s=once(s,'    return J::Value::object({{"ops", std::move(ops)}, {"lines", J::Value::array({line})}, {"warnings", std::move(warnings)}});','    const auto names=song_names(params,applied,ops,warnings);\n    return J::Value::object({{"ops", std::move(ops)}, {"lines", J::Value::array({line,"Enhanced: "+std::to_string(names)+" song text override(s)"})}, {"warnings", std::move(warnings)}});')
j['version']='1.1.0-beta.1'
j['name']='Music Replacer Enhanced (Metadata Beta)'
j['description']='Experimental fade retiming and automatic song title/artist import, with editable metadata and native runtime language overrides.'
main.write_text(s,encoding='utf-8')
bank.write_text(b,encoding='utf-8')
manifest.write_text(json.dumps(j,indent=2)+'\n',encoding='utf-8')
