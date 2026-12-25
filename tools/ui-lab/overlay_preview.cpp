#include "overlay_preview.h"

#include <windows.h>

#include <cstring>

#include "shaders/overlays_ps.h"
#include "shaders/overlays_vs.h"

bool OverlayPreview::Make(ID3D11Device* device, ID3D11ShaderResourceView* picture) {
  if (tried_) return laid_ != nullptr;
  tried_ = true;
  ID3D11Resource* resource = nullptr;
  picture->GetResource(&resource);
  D3D11_TEXTURE2D_DESC desc{};
  static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
  resource->Release();
  width_ = static_cast<float>(desc.Width);
  height_ = static_cast<float>(desc.Height);
  desc.Usage = D3D11_USAGE_DEFAULT;
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
  D3D11_BUFFER_DESC room{};
  room.ByteWidth = 34 * 4 * sizeof(float);
  room.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
  D3D11_SAMPLER_DESC sampler{};
  sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  sampler.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
  sampler.MaxLOD = D3D11_FLOAT32_MAX;
  D3D11_RASTERIZER_DESC raster{};
  raster.FillMode = D3D11_FILL_SOLID;
  raster.CullMode = D3D11_CULL_NONE;
  ID3D11Texture2D* texture = nullptr;
  const bool made = SUCCEEDED(device->CreateVertexShader(kOverlaysVs, sizeof(kOverlaysVs), nullptr, &vertex_)) &&
                    SUCCEEDED(device->CreatePixelShader(kOverlaysPs, sizeof(kOverlaysPs), nullptr, &pixel_)) &&
                    SUCCEEDED(device->CreateBuffer(&room, nullptr, &numbers_)) && SUCCEEDED(device->CreateSamplerState(&sampler, &sampler_)) &&
                    SUCCEEDED(device->CreateRasterizerState(&raster, &raster_)) && SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)) &&
                    SUCCEEDED(device->CreateRenderTargetView(texture, nullptr, &target_)) &&
                    SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, &laid_));
  if (texture) texture->Release();
  return made;
}

ID3D11ShaderResourceView* OverlayPreview::Draw(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11ShaderResourceView* picture,
                                               const gta6d::OverlayLayers& layers) {
  if (layers.count <= 0 || !picture || !Make(device, picture)) return picture;
  float numbers[34 * 4] = {};   // overlays.ps.hlsl O
  static_assert(sizeof(layers.layer) == 32 * 4 * sizeof(float));
  std::memcpy(numbers, layers.layer, sizeof(layers.layer));
  numbers[128] = 1 / width_;
  numbers[129] = 1 / height_;
  numbers[130] = width_ / height_;
  numbers[132] = static_cast<float>(layers.count);
  context->UpdateSubresource(numbers_, 0, nullptr, numbers, 0, 0);
  ID3D11ShaderResourceView* none = nullptr;
  context->PSSetShaderResources(0, 1, &none);   // it may be the last frame's, which is drawn on now
  const D3D11_VIEWPORT viewport{0, 0, width_, height_, 0, 1};
  context->OMSetRenderTargets(1, &target_, nullptr);
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
  context->RSSetState(raster_);
  context->RSSetViewports(1, &viewport);
  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_, nullptr, 0);
  context->GSSetShader(nullptr, nullptr, 0);
  context->PSSetShader(pixel_, nullptr, 0);
  context->PSSetConstantBuffers(0, 1, &numbers_);
  context->PSSetSamplers(0, 1, &sampler_);
  context->PSSetShaderResources(0, 1, &picture);
  context->Draw(3, 0);
  return laid_;
}
