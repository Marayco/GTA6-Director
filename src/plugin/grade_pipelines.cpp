#include "plugin/grade_pipelines.h"

#include <atomic>
#include <chrono>
#include <exception>
#include <thread>

#include "plugin/flare_lights.h"
#include "plugin/log.h"
#include "shaders/flare_find_ps.h"
#include "shaders/flare_find_vs.h"
#include "shaders/grade_ps.h"
#include "shaders/grade_vs.h"
#include "shaders/overlays_ps.h"
#include "shaders/overlays_vs.h"
#include "shaders/smoke_ps.h"
#include "shaders/smoke_vs.h"

namespace gta6d {

namespace {

ID3D12PipelineState* PipelineOf(ID3D12Device* device, ID3D12RootSignature* root, DXGI_FORMAT format, D3D12_SHADER_BYTECODE vertex,
                                D3D12_SHADER_BYTECODE pixel, bool over) {
  D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
  desc.pRootSignature = root;
  desc.VS = vertex;
  desc.PS = pixel;
  auto& blend = desc.BlendState.RenderTarget[0];
  blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
  if (over) {
    blend.BlendEnable = TRUE;
    blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
    blend.DestBlendAlpha = D3D12_BLEND_ONE;
  }
  desc.SampleMask = UINT_MAX;
  desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
  desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
  desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  desc.NumRenderTargets = 1;
  desc.RTVFormats[0] = format;
  desc.SampleDesc.Count = 1;
  ID3D12PipelineState* made = nullptr;
  return SUCCEEDED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&made))) ? made : nullptr;
}

}  // namespace

struct GradePipelines::Work {
  std::thread thread;
  std::atomic<bool> done{false};
  ID3D12PipelineState* grade = nullptr;
  ID3D12PipelineState* smoke = nullptr;
  ID3D12PipelineState* flare = nullptr;
  DepthBlur::Passes blur;
  MotionReach::Passes reach;
  ID3D12PipelineState* overlays = nullptr;
};

void GradePipelines::Begin(ID3D12Device* device, ID3D12RootSignature* root, DXGI_FORMAT format,
                           void (*make)(Work* work, ID3D12Device* device, ID3D12RootSignature* root, DXGI_FORMAT format)) {
  if (format_ == format) return;
  Release();
  format_ = format;
  work_ = new Work;
  device->AddRef();
  root->AddRef();
  const auto all = [work = work_, device, root, format, make] {
    make(work, device, root, format);
    root->Release();
    device->Release();
    work->done.store(true, std::memory_order_release);
  };
  try {
    work_->thread = std::thread(all);
  } catch (const std::exception&) {
    all();   // no thread to be had: here
  }
}

void GradePipelines::Ask(ID3D12Device* device, ID3D12RootSignature* root, DXGI_FORMAT format) {
  Begin(device, root, format, [](Work* work, ID3D12Device* device, ID3D12RootSignature* root, DXGI_FORMAT format) {
    const auto began = std::chrono::steady_clock::now();
    work->grade = PipelineOf(device, root, format, {kGradeVs, sizeof(kGradeVs)}, {kGradePs, sizeof(kGradePs)}, false);
    work->smoke = PipelineOf(device, root, format, {kSmokeVs, sizeof(kSmokeVs)}, {kSmokePs, sizeof(kSmokePs)}, true);
    work->flare = PipelineOf(device, root, FlareLights::kFormat, {kFlareFindVs, sizeof(kFlareFindVs)}, {kFlareFindPs, sizeof(kFlareFindPs)}, false);
    const bool blurs = DepthBlur::MakePasses(device, root, &work->blur);
    const bool reaches = MotionReach::MakePasses(device, root, &work->reach);
    log::Line("grade: its pipelines took %.2f s%s%s%s%s%s", std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count(),
              work->grade ? "" : ", none for the grade", work->smoke ? "" : ", none for tire smoke",
              work->flare ? "" : ", none for the lens flare",
              blurs ? "" : ", none for the small passes of the depth of field", reaches ? "" : ", none for what the motion blur reaches");
  });
}

void GradePipelines::AskOverlays(ID3D12Device* device, ID3D12RootSignature* root, DXGI_FORMAT format) {
  Begin(device, root, format, [](Work* work, ID3D12Device* device, ID3D12RootSignature* root, DXGI_FORMAT format) {
    const auto began = std::chrono::steady_clock::now();
    work->overlays = PipelineOf(device, root, format, {kOverlaysVs, sizeof(kOverlaysVs)}, {kOverlaysPs, sizeof(kOverlaysPs)}, false);
    log::Line("overlays: the pipeline took %.2f s%s", std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count(),
              work->overlays ? "" : ", and there is none");
  });
}

void GradePipelines::Take() {
  if (work_->thread.joinable()) work_->thread.join();
  grade = work_->grade;
  smoke = work_->smoke;
  flare = work_->flare;
  blur = work_->blur;
  reach = work_->reach;
  overlays = work_->overlays;
  delete work_;
  work_ = nullptr;
}

bool GradePipelines::Made(DXGI_FORMAT format) {
  if (format_ != format) return false;
  if (!work_) return true;
  if (!work_->done.load(std::memory_order_acquire)) return false;
  Take();
  return true;
}

void GradePipelines::Release() {
  if (work_) Take();
  for (ID3D12PipelineState** one : {&grade, &smoke, &flare, &blur.of[0], &blur.of[1], &blur.of[2], &reach.most, &reach.spread, &overlays}) {
    if (*one) (*one)->Release();
    *one = nullptr;
  }
  format_ = DXGI_FORMAT_UNKNOWN;
}

}  // namespace gta6d
