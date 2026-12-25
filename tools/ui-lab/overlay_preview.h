#pragma once

// The film's overlays over the lab's stand-in picture, drawn by the plugin's own shader (src/shaders/overlays.ps.hlsl) in
// Direct3D 11. The stand-in is no frame of the game's, and the rest of the look is not on it.

#include <d3d11.h>

#include "core/overlays.h"

struct OverlayPreview {
  // The picture with the layers over it; the picture itself where there are none, or they cannot be drawn.
  ID3D11ShaderResourceView* Draw(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11ShaderResourceView* picture,
                                 const gta6d::OverlayLayers& layers);

 private:
  bool Make(ID3D11Device* device, ID3D11ShaderResourceView* picture);

  bool tried_ = false;
  float width_ = 0, height_ = 0;
  ID3D11VertexShader* vertex_ = nullptr;
  ID3D11PixelShader* pixel_ = nullptr;
  ID3D11Buffer* numbers_ = nullptr;
  ID3D11SamplerState* sampler_ = nullptr;
  ID3D11RasterizerState* raster_ = nullptr;
  ID3D11RenderTargetView* target_ = nullptr;
  ID3D11ShaderResourceView* laid_ = nullptr;
};
