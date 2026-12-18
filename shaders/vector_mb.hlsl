// Native apply_new ABI, based on the two captured DXIL variants.
#ifndef BLUR_TAPS
#define BLUR_TAPS 8
#endif
#ifndef SHUTTER
#define SHUTTER 50
#endif
#ifndef THIN_DETAIL
#define THIN_DETAIL 0
#endif
cbuffer motionBlurParams : register(b0) { float4 velocityParams : packoffset(c11); };
cbuffer g_scene : register(b4) { uint4 viewportPixels : packoffset(c343); };
Texture2D<float4> inputRT0 : register(t0);
Texture2D<float4> inputVelocityBuffer : register(t4);
float2 Decode(float4 v) { return (v.rg * 2.0 - 1.0) * (v.b * 64.0); }
#if THIN_DETAIL == 4
// Heuristic only: reverse-depth near field + relatively stationary motion.
// No screen rectangle and no global scene-depth continuity test.
float carProtection(float4 packedVelocity){
    float close=smoothstep(0.025,0.085,packedVelocity.a);
    float stationary=1.0-smoothstep(0.75,5.5,length(Decode(packedVelocity)));
    return saturate(close*stationary);
}
#endif
#if THIN_DETAIL == 2
float thinPair(int2 p,int2 off,int2 lo,int2 hi,float4 cv,float2 vel,float radius,out float bg) {
    float4 a=inputVelocityBuffer.Load(int3(clamp(p+off,lo,hi),0));
    float4 b=inputVelocityBuffer.Load(int3(clamp(p-off,lo,hi),0));
    float2 va=Decode(a),vb=Decode(b);
    float la=length(va),lb=length(vb);
    bg=(a.a+b.a)*0.5;
    float coherence=smoothstep(0.35,0.85,dot(va,vb)/max(la*lb,0.001));
    float alignment=smoothstep(0.25,0.8,min(dot(vel,va)/max(radius*la,0.001),dot(vel,vb)/max(radius*lb,0.001)));
    float match=1.0-smoothstep(0.008,0.065,abs(a.a-b.a));
    float edge=smoothstep(0.001,0.012,min(abs(a.a-cv.a),abs(b.a-cv.a)));
    return coherence*alignment*match*edge*smoothstep(0.5,2.0,min(radius,min(la,lb)));
}
#endif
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
#if THIN_DETAIL == 4
    float protectedCenter=carProtection(cv);
    if(protectedCenter>=0.995)return float4(center,1);
#endif
#if THIN_DETAIL == 1 || THIN_DETAIL == 2
    // A thin foreground feature may be surrounded by a consistent moving
    // background. Require agreement on both sides of the center; do not
    // invent motion for stationary pixels or relax opposing motion.
    float2 normal=float2(-v.y,v.x)/max(radius,0.001);
    int2 off=int2(round(normal*2.0));
    float4 na=inputVelocityBuffer.Load(int3(clamp(p+off,lo,hi),0));
    float4 nb=inputVelocityBuffer.Load(int3(clamp(p-off,lo,hi),0));
    float2 va=Decode(na),vb=Decode(nb);
    float la=length(va),lb=length(vb);
    float agreement=saturate(dot(va,vb)/max(la*lb,0.001));
    float alignment=min(saturate(dot(v,va)/max(radius*la,0.001)),saturate(dot(v,vb)/max(radius*lb,0.001)));
    float similar=1.0-smoothstep(0.004,0.035,abs(na.a-nb.a));
    float centerEdge=smoothstep(0.002,0.02,min(abs(na.a-cv.a),abs(nb.a-cv.a)));
    float thin=agreement*alignment*similar*centerEdge*smoothstep(1.0,4.0,min(radius,min(la,lb)));
    float bgDepth=(na.a+nb.a)*0.5;
#if THIN_DETAIL == 2
    // Multiple axes allow mesh aligned with motion or screen axes.
    float bgCandidate;
    float score=thinPair(p,int2(2,0),lo,hi,cv,v,radius,bgCandidate);
    if(score>thin){thin=score;bgDepth=bgCandidate;}
    score=thinPair(p,int2(0,2),lo,hi,cv,v,radius,bgCandidate);
    if(score>thin){thin=score;bgDepth=bgCandidate;}
    score=thinPair(p,int2(2,2),lo,hi,cv,v,radius,bgCandidate);
    if(score>thin){thin=score;bgDepth=bgCandidate;}
    score=thinPair(p,int2(2,-2),lo,hi,cv,v,radius,bgCandidate);
    if(score>thin){thin=score;bgDepth=bgCandidate;}
#endif
#endif
    float3 sum = center; float weight = 1.0;
    [loop] for (int i=0;i<BLUR_TAPS-1;++i) {
        float t = (float(i)+0.5)/float(BLUR_TAPS-1)*2.0-1.0;
        int2 q = int2(round(float2(p)+span*t));
        if (any(q<lo) || any(q>hi)) continue;
        #if THIN_DETAIL == 3
        float wt = 1.0; // experimental: accept every in-viewport tap
        #elif THIN_DETAIL == 4
        // Keep the unrestricted background; exclude likely stationary
        // near-car samples from the moving background's accumulation.
        float4 sv=inputVelocityBuffer.Load(int3(q,0));
        float protectedTap=carProtection(sv);
        float wt=1.0-protectedTap*(1.0-protectedCenter);
        // Moving close wheels must not pull colour across the silhouette.
        // Leave far/far taps unrestricted to preserve the fence experiment.
        float nearSurface=smoothstep(0.025,0.085,max(cv.a,sv.a));
        float depthBreak=smoothstep(0.003,0.025,abs(cv.a-sv.a));
        float2 ov=Decode(sv);
        float motionBreak=smoothstep(2.0,max(5.0,radius*0.8),length(ov-v));
        float reject=max(depthBreak,motionBreak*0.65);
        wt*=1.0-nearSurface*reject;
        #else
        float4 sv = inputVelocityBuffer.Load(int3(q,0));
        float2 other = Decode(sv);
        float otherLength = length(other);
        float depthWeight = 1.0-smoothstep(0.002,0.025,abs(sv.a-cv.a));
        float directionWeight = saturate(dot(v,other)/max(radius*otherLength,0.001));
        float speedWeight = 1.0-smoothstep(1.0,max(2.0,radius*0.75),abs(otherLength-radius));
        float wt = depthWeight * directionWeight * speedWeight;
#if THIN_DETAIL == 1 || THIN_DETAIL == 2
        float backgroundMatch=1.0-smoothstep(0.004,THIN_DETAIL>=2?0.065:0.035,abs(sv.a-bgDepth));
        float coherent=smoothstep(0.65,0.95,directionWeight);
        float moving=smoothstep(0.75,3.0,otherLength);
        float coverage=(THIN_DETAIL>=2?0.85:0.45)*thin*backgroundMatch*coherent*moving;
        wt=max(wt,coverage);
#endif
        #endif
        float2 adaptiveV=Decode(inputVelocityBuffer.Load(int3(q,0)));
        if(all(isfinite(adaptiveV))){float tol=1.5+.20*max(radius,length(adaptiveV));wt*=1.0-smoothstep(tol,3.0*tol,length(adaptiveV-v));}
        wt*=1.0-.45*abs(t);
        sum += inputRT0.Load(int3(q,0)).rgb * wt; weight += wt;
    }
#if THIN_DETAIL == 4
    return float4(lerp(sum/weight,center,protectedCenter),1);
#else
    return float4(sum/weight,1);
#endif
}
