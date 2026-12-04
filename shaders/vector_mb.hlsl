// Native apply_new ABI, based on the two captured DXIL variants.
#ifndef SHUTTER
#define SHUTTER 50
#endif
cbuffer motionBlurParams : register(b0) { float4 velocityParams : packoffset(c11); };
cbuffer g_scene : register(b4) { uint4 viewportPixels : packoffset(c343); };
Texture2D<float4> inputRT0 : register(t0);
Texture2D<float4> inputVelocityBuffer : register(t4);
float2 Decode(float4 v) { return (v.rg * 2.0 - 1.0) * (v.b * 64.0); }
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    uint w,h,vw,vh; inputRT0.GetDimensions(w,h); inputVelocityBuffer.GetDimensions(vw,vh);
    int2 lo = max(int2(viewportPixels.xy),0);
    int2 hi = min(int2(viewportPixels.xy + viewportPixels.zw)-1, int2(min(w,vw),min(h,vh))-1);
    int2 p = clamp(int2(uv * velocityParams.xy),0,int2(w,h)-1);
    float3 center = inputRT0.Load(int3(p,0)).rgb;
    if (any(hi < lo) || any(p < lo) || any(p > hi) || SHUTTER == 0) return float4(center,1);
    float4 cv = inputVelocityBuffer.Load(int3(p,0));
    float2 v = Decode(cv);
    float radius = length(v);
    if (radius < 0.5) return float4(center,1);
    float2 span = v * (SHUTTER / 50.0);
    float3 sum = center; float weight = 1.0;
    [loop] for (int i=0;i<31;++i) {
        float t = (float(i)+0.5)/31.0*2.0-1.0;
        int2 q = int2(round(float2(p)+span*t));
        if (any(q<lo) || any(q>hi)) continue;
        float4 sv = inputVelocityBuffer.Load(int3(q,0));
        float2 other = Decode(sv);
        float otherLength = length(other);
        float depthWeight = 1.0-smoothstep(0.002,0.025,abs(sv.a-cv.a));
        float directionWeight = saturate(dot(v,other)/max(radius*otherLength,0.001));
        float speedWeight = 1.0-smoothstep(1.0,max(2.0,radius*0.75),abs(otherLength-radius));
        float wt = depthWeight * directionWeight * speedWeight;
        sum += inputRT0.Load(int3(q,0)).rgb * wt; weight += wt;
    }
    return float4(sum/weight,1);
}
