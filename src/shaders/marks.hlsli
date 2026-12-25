// A mark on the ground (core/ground_marks.h MarkPass and MarkConstants, which say what each value is).
cbuffer Mark : register(b0) {
  float4 right, up, ahead, picture, depth;
  float4 middle, turn, halves, lineAt, glow, shade, colour, bounds, bend;
};
