#ifndef CUSTOM_SHARPEN
#define CUSTOM_SHARPEN 0
#endif
cbuffer cb : register(b0) { uint4 const0; uint4 const1; uint4 const2; };
Texture2D<float4> srvInputTexture : register(t0);
RWTexture2D<float4> uavOutputTexture : register(u0);
float3 loadColor(int2 p) {
    uint w,h; srvInputTexture.GetDimensions(w,h);
    return srvInputTexture.Load(int3(clamp(p,int2(0,0),int2(w,h)-1),0)).rgb;
}
float3 resample(float2 pos) {
#ifdef SHARPEN_ONLY
    return loadColor(int2(pos));
#else
    int2 b=int2(floor(pos));float2 f=frac(pos);
    return lerp(lerp(loadColor(b),loadColor(b+int2(1,0)),f.x),
                lerp(loadColor(b+int2(0,1)),loadColor(b+int2(1,1)),f.x),f.y);
#endif
}
float lum(float3 c){return dot(c,float3(0.2126,0.7152,0.0722));}
float3 sharpen(float2 pos,float3 center){
#if CUSTOM_SHARPEN > 0
    float l=lum(center);
    float a=lum(resample(pos+float2(0,-1))),b=lum(resample(pos+float2(0,1)));
    float c=lum(resample(pos+float2(-1,0))),d=lum(resample(pos+float2(1,0)));
    float lo=min(l,min(min(a,b),min(c,d))),hi=max(l,max(max(a,b),max(c,d)));
    float range=max(hi-lo,0.0);
    float gain=(CUSTOM_SHARPEN/100.0)*1.20*(1.0-0.5*saturate(range/max(abs(hi),0.05)));
    float outL=clamp(l+(l-(a+b+c+d)*0.25)*gain,lo-range*0.08,hi+range*0.08);
    return max(center+(outL-l),0.0);
#else
    return center;
#endif
}
void writePixel(uint2 p) {
    uint w,h; uavOutputTexture.GetDimensions(w,h);
    if (p.x>=w || p.y>=h) return;
#ifdef SHARPEN_ONLY
    float2 pos=float2(p);
#else
    float4 scale=asfloat(const0);
    float2 pos=float2(p)*scale.xy+scale.zw;
#endif
    uavOutputTexture[p]=float4(sharpen(pos,resample(pos)),1.0);
}
[numthreads(64,1,1)]
void main(uint3 group:SV_GroupID,uint3 thread:SV_GroupThreadID) {
    uint t=thread.x;
    uint2 p=group.xy*16+uint2((t>>1)&7,((t>>3)&6)|(t&1));
    writePixel(p); writePixel(p+uint2(8,0)); writePixel(p+uint2(8,8)); writePixel(p+uint2(0,8));
}
