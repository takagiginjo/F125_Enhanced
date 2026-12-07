// F125 Enhanced - optional display-space grading. Neutral defaults, no dependencies beyond ReShade.
#include "ReShade.fxh"

uniform float Contrast < ui_type="slider"; ui_label="Contrast"; ui_min=0.5; ui_max=1.5; ui_step=0.01; > = 1.0;
uniform float Saturation < ui_type="slider"; ui_label="Saturation"; ui_min=0.0; ui_max=2.0; ui_step=0.01; > = 1.0;
uniform float Vibrancy < ui_type="slider"; ui_label="Vibrancy"; ui_min=-1.0; ui_max=1.0; ui_step=0.01; > = 0.0;
uniform float RedGain < ui_type="slider"; ui_label="Red balance"; ui_min=0.5; ui_max=1.5; ui_step=0.005; > = 1.0;
uniform float GreenGain < ui_type="slider"; ui_label="Green balance"; ui_min=0.5; ui_max=1.5; ui_step=0.005; > = 1.0;
uniform float BlueGain < ui_type="slider"; ui_label="Blue balance"; ui_min=0.5; ui_max=1.5; ui_step=0.005; > = 1.0;
uniform float Warmth < ui_type="slider"; ui_label="Warmth"; ui_min=-1.0; ui_max=1.0; ui_step=0.01; > = 0.0;
uniform float Tint < ui_type="slider"; ui_label="Tint (green / magenta)"; ui_min=-1.0; ui_max=1.0; ui_step=0.01; > = 0.0;
uniform float Strength < ui_type="slider"; ui_label="Grade strength"; ui_min=0.0; ui_max=1.0; ui_step=0.01; > = 1.0;

float4 ColourPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target {
    float4 src=tex2D(ReShade::BackBuffer,uv);
    float3 c=src.rgb;
    float l=dot(c,float3(0.2126,0.7152,0.0722));
    float chroma=saturate(max(c.r,max(c.g,c.b))-min(c.r,min(c.g,c.b)));
    float vib=1.0+Vibrancy*(1.0-chroma);
    c=l+(c-l)*(Saturation*vib);
    c=(c-0.5)*Contrast+0.5;
    c*=float3(RedGain,GreenGain,BlueGain)*float3(1.0+0.12*Warmth+0.06*Tint,1.0-0.10*Tint,1.0-0.16*Warmth+0.06*Tint);
    return float4(lerp(src.rgb,c,Strength),src.a);
}
technique F125_Colour_Lab < ui_label="F125 Colour Lab (SDR)"; ui_tooltip="Independent live grading. Affects the full frame including HUD. Use native grade 0 to avoid stacking."; > {
    pass { VertexShader=PostProcessVS; PixelShader=ColourPS; }
}
