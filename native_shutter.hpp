#pragma once
#include <windows.h>
#include <dxcapi.h>
#include <wrl/client.h>
#include <string>
#include <filesystem>
#include <cstdint>
using Microsoft::WRL::ComPtr;
namespace native_shutter {
inline HMODULE compiler=nullptr;
inline bool replace_once(std::string &s,const std::string &from,const std::string &to) {
    auto at=s.find(from);
    if(at==std::string::npos || s.find(from,at+from.size())!=std::string::npos) return false;
    s.replace(at,from.size(),to); return true;
}
inline bool patch(std::string &ir,uint64_t hash,int preset,int quality=0) {
    const char *factor=nullptr;
    switch(preset) {
    case 0: factor="0.000000e+00"; break;
    case 25: factor="5.000000e-01"; break;
    case 50: factor="1.000000e+00"; break;
    case 75: factor="1.500000e+00"; break;
    case 100: factor="2.000000e+00"; break;
    case 150: factor="3.000000e+00"; break;
    case 200: factor="4.000000e+00"; break;
    default: return false;
    }
    const bool generation=hash==0x764433b9fd3fb161ull;
    const bool legacy=hash==0x729704b01104a696ull || hash==0xcbff463571d9a97aull;
    if(!generation && !legacy) return false;
    if(ir.find(generation?"define void @generate_velocity_buffer()":"define void @apply()")==std::string::npos) return false;
    if(quality && legacy) {
        const std::string cap=hash==0x729704b01104a696ull?"9.000000e+00":"1.500000e+01";
        const char *target=quality==16?"1.700000e+01":quality==32?"3.300000e+01":quality==64?"6.500000e+01":nullptr;
        if(!target) return false;
        if(!replace_once(ir,"%269 = call float @dx.op.binary.f32(i32 36, float %268, float "+cap+")",
            std::string("%269 = call float @dx.op.binary.f32(i32 36, float %268, float ")+target+")")) return false;
        // Increase sampling density while leaving the UV span and weighted accumulation untouched.
        // The stock pixel-length bound is retained at zero and short motion.
        if(!replace_once(ir,"%268 = call float @dx.op.binary.f32(i32 35, float %267, float 1.000000e+00)",
            "%f125_density = fmul fast float %267, 2.000000e+00\n  %268 = call float @dx.op.binary.f32(i32 35, float %f125_density, float 1.000000e+00)")) return false;
    }
    if(preset==50) return legacy && quality!=0;
    const std::string anchor=generation?"  %226 = extractvalue %dx.types.CBufRet.f32 %209, 3":"  %257 = extractvalue %dx.types.CBufRet.f32 %245, 3";
    const std::string value=generation?"%226":"%257";
    auto pos=ir.find(anchor);
    if(pos==std::string::npos || ir.find(anchor,pos+anchor.size())!=std::string::npos) return false;
    auto end=ir.find('\n',pos);
    if(end==std::string::npos) return false;
    ir.insert(end+1,"  %f125_shutter_scale = fmul fast float "+value+", "+factor+"\n");
    if(generation) return replace_once(ir,"%229 = fmul fast float %228, %226","%229 = fmul fast float %228, %f125_shutter_scale") &&
        replace_once(ir,"%232 = fmul fast float %231, %226","%232 = fmul fast float %231, %f125_shutter_scale");
    return replace_once(ir,"%258 = fmul fast float %257, %255","%258 = fmul fast float %f125_shutter_scale, %255") &&
        replace_once(ir,"%259 = fmul fast float %257, %256","%259 = fmul fast float %f125_shutter_scale, %256");
}
inline bool init(HMODULE addon) {
    wchar_t path[32768]{};
    auto len=GetModuleFileNameW(addon,path,32768);
    if(!len || len>=32768) return false;
    auto dll=std::filesystem::path(path).parent_path()/L"F125DXC"/L"dxcompiler.dll";
    compiler=LoadLibraryExW(dll.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    return compiler!=nullptr;
}
inline void shutdown() { if(compiler) FreeLibrary(compiler); compiler=nullptr; }
template<class Patch> inline ComPtr<IDxcBlob> build_ir(const void *code,size_t size,Patch patcher) {
    if(!compiler || !code || size>UINT32_MAX) return {};
    auto create=reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(compiler,"DxcCreateInstance"));
    if(!create) return {};
    ComPtr<IDxcLibrary> lib;
    ComPtr<IDxcCompiler> comp;
    ComPtr<IDxcAssembler> assembler;
    ComPtr<IDxcValidator> validator;
    if(FAILED(create(CLSID_DxcLibrary,IID_PPV_ARGS(&lib))) ||
       FAILED(create(CLSID_DxcCompiler,IID_PPV_ARGS(&comp))) ||
       FAILED(create(CLSID_DxcAssembler,IID_PPV_ARGS(&assembler))) ||
       FAILED(create(CLSID_DxcValidator,IID_PPV_ARGS(&validator)))) return {};
    ComPtr<IDxcBlobEncoding> source,disasm,patched;
    if(FAILED(lib->CreateBlobWithEncodingFromPinned(reinterpret_cast<const BYTE*>(code),static_cast<UINT32>(size),0,&source)) ||
       FAILED(comp->Disassemble(source.Get(),&disasm)) || !disasm) return {};
    std::string ir(static_cast<const char*>(disasm->GetBufferPointer()),disasm->GetBufferSize());
    while(!ir.empty() && ir.back()=='\0') ir.pop_back();
    auto start=ir.find("target datalayout");
    if(start==std::string::npos) return {};
    ir.erase(0,start);
    if(!patcher(ir) || ir.size()>UINT32_MAX) return {};
    if(FAILED(lib->CreateBlobWithEncodingFromPinned(reinterpret_cast<const BYTE*>(ir.data()),static_cast<UINT32>(ir.size()),CP_UTF8,&patched))) return {};
    ComPtr<IDxcOperationResult> assembled;
    HRESULT status=E_FAIL;
    if(FAILED(assembler->AssembleToContainer(patched.Get(),&assembled)) || !assembled ||
       FAILED(assembled->GetStatus(&status)) || FAILED(status)) return {};
    ComPtr<IDxcBlob> result;
    if(FAILED(assembled->GetResult(&result)) || !result) return {};
    ComPtr<IDxcOperationResult> checked;
    if(FAILED(validator->Validate(result.Get(),DxcValidatorFlags_InPlaceEdit,&checked)) || !checked ||
       FAILED(checked->GetStatus(&status)) || FAILED(status)) return {};
    return result;
}

inline bool soften(std::string &ir,int strength=1) {
    // Experimental: allow moderate coverage across a far-depth boundary only
    // for a non-sky, distant center and with the original packed velocity
    // flags clear at both pixels. Keep near geometry and native normalization.
    for(int k=0;k<2;++k) {
        const std::string v=k?"456":"386", st=k?"441":"371";
        const std::string a="  %"+v+" = call float @dx.op.unary.f32(i32 7, float %"+(k?"455":"385")+")";
        auto pos=ir.find(a);if(pos==std::string::npos || ir.find(a,pos+a.size())!=std::string::npos)return false;
        if(strength==4){
            // Native fallback: only the already-identified reverse-depth
            // center value is available at this anchor. Keep its stock
            // weight near the camera; bypass depth rejection elsewhere.
            const std::string raw="%f125_car_raw"+v, near_test="%f125_car_near"+v;
            std::string code="  "+raw+a.substr(a.find(" ="))+"\n";
            code+="  "+near_test+" = fcmp fast ogt float %92, 0x3FA99999A0000000\n";
            code+="  %"+v+" = select i1 "+near_test+", float "+raw+", float 1.000000e+00";
            ir.replace(pos,a.size(),code);
            continue;
        }
        if(strength==3){
            // Only the identified depth weight is bypassed; preserve later native logic.
            ir.replace(pos,a.size(),"  %"+v+" = fadd float 0.000000e+00, 1.000000e+00");
            continue;
        }
        std::string raw="%f125_raw"+v, same="%f125_same"+v, allow="%f125_allow"+v, floor="%f125_floor"+v;
        std::string code="  "+raw+a.substr(a.find(" ="))+"\n";
        code+="  "+same+" = icmp eq i32 %"+st+", 0\n";
        const std::string distant="%f125_distant"+v, geometry="%f125_geom"+v, eligible="%f125_eligible"+v, flags="%f125_flags"+v;
        code+="  "+distant+" = fcmp fast olt float %92, "+std::string(strength>=2?"0x3FA99999A0000000":"0x3F947AE140000000")+"\n";
        code+="  "+geometry+" = and i1 %104, "+distant+"\n";
        code+="  "+flags+" = and i1 "+same+", %103\n";
        code+="  "+allow+" = and i1 "+flags+", "+geometry+"\n";
        code+="  "+floor+" = call float @dx.op.binary.f32(i32 35, float "+raw+", float "+std::string(strength>=2?"0x3FE6666660000000":"0x3FD6666660000000")+")\n";
        code+="  %"+v+" = select i1 "+allow+", float "+floor+", float "+raw;
        ir.replace(pos,a.size(),code);
    }
    return true;
}
inline ComPtr<IDxcBlob> build(const void *code,size_t size,uint64_t hash,int preset,int quality=0,int soft=0) {
    return build_ir(code,size,[=](std::string &ir){
        if((preset!=50 || quality!=0) && !patch(ir,hash,preset,quality))return false;
        if(soft) return (hash==0x729704b01104a696ull || hash==0xcbff463571d9a97aull) && soften(ir,soft);
        return preset!=50 || quality!=0;
    });
}
}
