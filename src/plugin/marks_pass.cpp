#include "plugin/marks_pass.h"

#include <atomic>
#include <exception>
#include <thread>

#include "plugin/log.h"
#include "shaders/marks_ps.h"
#include "shaders/marks_vs.h"

namespace gta6d {
namespace {

constexpr UINT kPassNumbers = sizeof(MarkPass) / 4, kMarkNumbers = sizeof(MarkConstants) / 4;

ID3D12RootSignature* RootOf(ID3D12Device* device) {
  D3D12_DESCRIPTOR_RANGE range{};
  range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
  range.NumDescriptors = 1;
  D3D12_ROOT_PARAMETER parameters[2] = {};
  parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
  parameters[0].Constants.Num32BitValues = kPassNumbers + kMarkNumbers;
  parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  parameters[1].DescriptorTable = {1, &range};
  parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  const D3D12_ROOT_SIGNATURE_DESC desc{2, parameters, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
  ID3DBlob* blob = nullptr;
  ID3D12RootSignature* root = nullptr;
  if (SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr)) &&
      FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)))) {
    root = nullptr;
  }
  if (blob) blob->Release();
  return root;
}

ID3D12PipelineState* PipelineOf(ID3D12Device* device, ID3D12RootSignature* root, DXGI_FORMAT format) {
  D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
  desc.pRootSignature = root;
  desc.VS = {kMarksVs, sizeof(kMarksVs)};
  desc.PS = {kMarksPs, sizeof(kMarksPs)};
  auto& blend = desc.BlendState.RenderTarget[0];
  blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
  blend.BlendEnable = TRUE;
  blend.SrcBlend = D3D12_BLEND_ONE;
  blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
  blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
  blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
  blend.DestBlendAlpha = D3D12_BLEND_ONE;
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

struct MarksPass::Work {
  std::thread thread;
  std::atomic<bool> done{false};
  ID3D12RootSignature* root = nullptr;
  ID3D12PipelineState* pipeline = nullptr;
};

bool MarksPass::Ready(ID3D12Device* device, DXGI_FORMAT format) {
  if (format_ != format) {
    Release();
    format_ = format;
    work_ = new Work;
    device->AddRef();
    const auto make = [work = work_, device, format] {
      work->root = RootOf(device);
      if (work->root) work->pipeline = PipelineOf(device, work->root, format);
      device->Release();
      if (!work->pipeline) log::Line("marks: the card gives no pipeline; the editor draws them without the game's depth");
      work->done.store(true, std::memory_order_release);
    };
    try {
      work_->thread = std::thread(make);
    } catch (const std::exception&) {
      make();   // no thread to be had: here
    }
  }
  if (work_ && work_->done.load(std::memory_order_acquire)) {
    if (work_->thread.joinable()) work_->thread.join();
    root_ = work_->root;
    pipeline_ = work_->pipeline;
    delete work_;
    work_ = nullptr;
  }
  return !work_ && pipeline_;
}

int MarksPass::Draw(ID3D12GraphicsCommandList* list, const MarksFrame& frame, const float picture[4], const Depth& depth,
                    float width, float height, const D3D12_RECT& clip) const {
  if (!pipeline_ || picture[2] < 1 || picture[3] < 1) return 0;
  const MarkCamera camera(frame.view, picture[2], picture[3]);
  MarkPass pass = PassOf(camera, picture[0], picture[1]);
  if (depth.width) {
    pass.depth[0] = static_cast<float>(depth.width);
    pass.depth[1] = static_cast<float>(depth.height);
    pass.depth[2] = depth.near_less_far;
    pass.depth[3] = depth.far_share;
  }
  const D3D12_VIEWPORT viewport{0, 0, width, height, 0, 1};
  list->SetGraphicsRootSignature(root_);
  list->SetPipelineState(pipeline_);
  list->RSSetViewports(1, &viewport);
  list->RSSetScissorRects(1, &clip);
  list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  list->SetGraphicsRootDescriptorTable(1, depth.view);
  list->SetGraphicsRoot32BitConstants(0, kPassNumbers, &pass, 0);
  int drawn = 0;
  for (const GroundMark& mark : frame.marks) {
    MarkConstants constants;
    if (!ConstantsOf(camera, mark, LookOfMark(mark, frame.accent, frame.point), picture[0], picture[1], width, height, &constants)) continue;
    list->SetGraphicsRoot32BitConstants(0, kMarkNumbers, &constants, kPassNumbers);
    list->DrawInstanced(4, 1, 0, 0);
    ++drawn;
  }
  return drawn;
}

void MarksPass::Release() {
  if (work_) {
    if (work_->thread.joinable()) work_->thread.join();
    root_ = work_->root;
    pipeline_ = work_->pipeline;
    delete work_;
    work_ = nullptr;
  }
  if (pipeline_) pipeline_->Release();
  if (root_) root_->Release();
  pipeline_ = nullptr;
  root_ = nullptr;
  format_ = DXGI_FORMAT_UNKNOWN;
}

}  // namespace gta6d
