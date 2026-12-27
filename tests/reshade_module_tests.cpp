// core/reshade_module.h: ReShade told by its export, and the real objects behind its own. This program has that export, so
// its own objects stand in for ReShade's, and a factory of DXGI's is the real one behind them.

#include <windows.h>

#include <dxgi1_4.h>

#include <cstdint>
#include <string>

#include "check.h"
#include "core/reshade_module.h"

#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")

extern "C" __declspec(dllexport) const char* ReShadeVersion = "6.7.0";
extern "C" __declspec(dllexport) const char* NoVersion = nullptr;

using namespace gta6d;

namespace {

constexpr GUID kUnwrapped = {0x7f2c9a11, 0x3b4e, 0x4d6a, {0x81, 0x2f, 0x5e, 0x9c, 0xd3, 0x7a, 0x1b, 0x42}};

struct Counted : IUnknown {
  ULONG refs = 1;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
    *out = id == __uuidof(IUnknown) ? this : nullptr;
    if (*out) AddRef();
    return *out ? S_OK : E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() override { return --refs; }
};

// As ReShade is from 6.6 on.
struct Answers : Counted {
  IUnknown* real = nullptr;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
    if (id != kUnwrapped) return Counted::QueryInterface(id, out);
    real->AddRef();
    *out = real;
    return S_OK;
  }
};

// As its swap chain was before: a count, then the real one, then others of its own.
struct OldSwapChain : Counted {
  IUnknown* real = nullptr;
  unsigned short version = 4;
  IUnknown* device = nullptr;
};

// And its device, queue and list: a second table, then the real one.
struct Second {
  virtual uint64_t Native() const { return 0; }
};
struct OldQueue : IUnknown, Second {
  IUnknown* real = nullptr;
  ULONG refs = 1;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** out) override {
    *out = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() override { return --refs; }
};

// With nothing after it: a few words past the first are looked through.
template <typename T>
struct Alone {
  T object;
  uint64_t after[8] = {};
};

ULONG References(IUnknown* object) {
  object->AddRef();
  return object->Release();
}

void TestFound() {
  const ReShadeModule found = FindReShade();
  CHECK(found.base == reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)));
  CHECK(found.file == "reshade_module_tests.exe");
  CHECK(found.version == "6.7.0");
  const ReShadeModule none = FindReShade("ReShadeVersionOfNobody");
  CHECK(none.base == 0 && none.file.empty() && none.version.empty());
  const ReShadeModule silent = FindReShade("NoVersion");
  CHECK(silent.base == found.base && silent.version.empty());
}

void TestInside() {
  const uintptr_t own = FindReShade().base;
  int here = 0;
  CHECK(InsideModule(own, reinterpret_cast<uintptr_t>(&TestFound)));
  CHECK(!InsideModule(own, reinterpret_cast<uintptr_t>(&here)));
  CHECK(!InsideModule(own, reinterpret_cast<uintptr_t>(GetModuleHandleW(L"dxgi.dll"))));
  CHECK(!InsideModule(own, 0));
  CHECK(!InsideModule(0, reinterpret_cast<uintptr_t>(&TestFound)));
}

// `proxy` leads to `real`, as the interface asked for, and the one reference taken is the caller's.
void CheckLeads(uintptr_t base, IUnknown* proxy, IDXGIFactory2* real) {
  const ULONG before = References(real);
  IUnknown* const behind = BehindReShade(base, proxy, __uuidof(IDXGIFactory2));
  CHECK(behind == real);
  if (!behind) return;
  CHECK(References(real) == before + 1);
  behind->Release();
  CHECK(References(real) == before);
}

void TestBehind(IDXGIFactory2* real) {
  const uintptr_t base = FindReShade().base;
  Counted device;
  Alone<Answers> answers_alone;
  Answers& answers = answers_alone.object;
  answers.real = real;
  CheckLeads(base, &answers, real);
  CHECK(answers.refs == 1);
  Alone<OldSwapChain> chain_alone;
  OldSwapChain& chain = chain_alone.object;
  chain.real = real;
  chain.device = &device;
  CheckLeads(base, &chain, real);
  Alone<OldQueue> queue_alone;
  OldQueue& queue = queue_alone.object;
  queue.real = real;
  CheckLeads(base, &queue, real);
  // One in front of the other.
  chain.real = &answers;
  CHECK(BehindReShade(base, &chain, __uuidof(IDXGIFactory2)) == nullptr);
}

void TestNothingBehind(IDXGIFactory2* real) {
  const uintptr_t base = FindReShade().base;
  CHECK(BehindReShade(base, nullptr, __uuidof(IDXGIFactory2)) == nullptr);
  // The real one is none of ReShade's, and without ReShade nothing is.
  CHECK(BehindReShade(base, real, __uuidof(IDXGIFactory2)) == nullptr);
  Alone<Answers> answers_alone;
  Answers& answers = answers_alone.object;
  answers.real = real;
  CHECK(BehindReShade(0, &answers, __uuidof(IDXGIFactory2)) == nullptr);
  // What is behind is of another kind.
  CHECK(BehindReShade(base, &answers, __uuidof(IDXGISwapChain1)) == nullptr);
  // Nothing in it is an object of another library's.
  Counted other;
  Alone<OldSwapChain> chain_alone;
  OldSwapChain& chain = chain_alone.object;
  chain.device = &other;
  uint64_t numbers[4] = {1, 2, 3, 4};
  chain.real = reinterpret_cast<IUnknown*>(numbers);
  CHECK(BehindReShade(base, &chain, __uuidof(IDXGIFactory2)) == nullptr);
  chain.real = reinterpret_cast<IUnknown*>(static_cast<uintptr_t>(0x123450));
  CHECK(BehindReShade(base, &chain, __uuidof(IDXGIFactory2)) == nullptr);
}

}  // namespace

int main() {
  IDXGIFactory2* real = nullptr;
  CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&real))));
  TestFound();
  TestInside();
  if (real) {
    TestBehind(real);
    TestNothingBehind(real);
    real->Release();
  }
  return test::Finish("reshade_module_tests");
}
