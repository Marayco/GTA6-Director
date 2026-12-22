// Tire smoke: a square around each puff (plugin/overlay.cpp SmokeSprite), drawn into the scene before its grade.
#ifndef SMOKE
#define SMOKE

cbuffer S : register(b0) {
  float4 puff, motion, lowA, lowB, highA, highB;
  float feather, aspect;
};
struct V { float4 pos : SV_Position; float2 q : TEXCOORD0; };

#endif
