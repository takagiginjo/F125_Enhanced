cbuffer cb : register(b0) { uint4 const0; uint4 const1; uint4 const2; };
Texture2D<float4> srvInputTexture : register(t0);
RWTexture2D<float4> uavOutputTexture : register(u0);
float3 loadColor(int2 p) {
    uint w,h; srvInputTexture.GetDimensions(w,h);
    return srvInputTexture.Load(int3(clamp(p,int2(0,0),int2(w,h)-1),0)).rgb;
}
void writePixel(uint2 p) {
    uint w,h; uavOutputTexture.GetDimensions(w,h);
    if (p.x>=w || p.y>=h) return;
#ifdef SHARPEN_ONLY
    float3 color=loadColor(int2(p));
#else
    float4 scale=asfloat(const0);
    float2 pos=float2(p)*scale.xy+scale.zw;
    int2 b=int2(floor(pos)); float2 f=frac(pos);
    float3 color=lerp(lerp(loadColor(b),loadColor(b+int2(1,0)),f.x),
                      lerp(loadColor(b+int2(0,1)),loadColor(b+int2(1,1)),f.x),f.y);
#endif
    uavOutputTexture[p]=float4(color,1.0);
}
[numthreads(64,1,1)]
void main(uint3 group:SV_GroupID,uint3 thread:SV_GroupThreadID) {
    uint t=thread.x;
    uint2 p=group.xy*16+uint2((t>>1)&7,((t>>3)&6)|(t&1));
    writePixel(p); writePixel(p+uint2(8,0)); writePixel(p+uint2(8,8)); writePixel(p+uint2(0,8));
}
