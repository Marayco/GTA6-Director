// The overlays of a film over its finished picture (plugin/overlay_pass.h), and over them the phone's viewfinder.
cbuffer O : register(b0) {
  float4 overlayLayer[32];   // core/overlays.h OverlayLayersAt
  float4 k3;                 // one pixel as shares of the picture, its width over its height, the viewfinder's seconds + 1
  float overlayCount;
  float portrait;            // above 0 only the upright phone's part of the picture is shown
  float magnification;
  float badgePosition;
};
Texture2D t0 : register(t0);
SamplerState s0 : register(s0);

static float2 cropScale = float2(1, 1);   // the picture over the part that is shown
static float2 halfPixel = float2(0, 0);
// Nothing outside of what is shown is brought in.
float3 beneath(float2 uv) {
  uv = clamp(uv, halfPixel, 1 - halfPixel);
  return t0.SampleLevel(s0, (uv - 0.5) / cropScale + 0.5, 0).rgb;
}
#include "overlays.hlsli"
#include "phone_ui.hlsli"

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
  float aspect = k3.z;
  if (portrait > 0) {   // the crop of grade.ps.hlsl
    float ratio = k3.z * (16.0 / 9.0);
    cropScale = max(float2(ratio, 1 / ratio), 1.0);
    uv = (uv - 0.5) * cropScale + 0.5;
    aspect = 9.0 / 16.0;
  }
  float2 pixel = k3.xy * cropScale;
  halfPixel = pixel * 0.5;
  if (any(abs(uv - 0.5) > 0.5 + pixel)) return float4(0, 0, 0, 1);
  float3 c = overlaid(uv, aspect, pixel);
  if (k3.w > 0) c = phoneUI(c, uv);
  return float4(saturate(c), 1);
}
