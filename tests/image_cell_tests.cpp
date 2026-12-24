// core/image_cell.h: the address a library's file has in a table of its own, whatever stands there in memory.

#include <windows.h>

#include <dxgi1_4.h>

#include <cstdint>

#include "check.h"
#include "core/image_cell.h"

#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")

namespace {

void Stranger() {}

void* const g_not_code[2] = {const_cast<void**>(&g_not_code[1]), nullptr};
void (*const volatile g_code[1])() = {&Stranger};

bool Swap(void** cell, void* with, void** was) {
  DWORD old = 0;
  if (!VirtualProtect(cell, sizeof(*cell), PAGE_READWRITE, &old)) return false;
  if (was) *was = *cell;
  *cell = with;
  DWORD ignored = 0;
  return VirtualProtect(cell, sizeof(*cell), old, &ignored) != 0;
}

}  // namespace

int main() {
  IDXGIFactory1* factory = nullptr;
  test::Record(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))), "a factory of DXGI's", __FILE__, __LINE__);
  if (!factory) return test::Finish("image_cell_tests");
  void** table = *reinterpret_cast<void***>(factory);
  constexpr int kSlot = 7;   // IDXGIFactory::EnumAdapters
  void* const own = table[kSlot];

  uintptr_t value = 0;
  test::Record(gta6d::CellAsInFile(&table[kSlot], &value) && value == reinterpret_cast<uintptr_t>(own),
               "an untouched table: the file has the same", __FILE__, __LINE__);
  void* was = nullptr;
  test::Record(Swap(&table[kSlot], reinterpret_cast<void*>(&Stranger), &was) && was == own && table[kSlot] != own,
               "another function is put into the table", __FILE__, __LINE__);
  value = 0;
  test::Record(gta6d::CellAsInFile(&table[kSlot], &value) && value == reinterpret_cast<uintptr_t>(own),
               "the file still has the library's own", __FILE__, __LINE__);
  Swap(&table[kSlot], own, nullptr);
  factory->Release();

  value = 1;
  test::Record(gta6d::CellAsInFile(const_cast<const void*>(reinterpret_cast<const volatile void*>(&g_code[0])), &value) &&
                   value == reinterpret_cast<uintptr_t>(&Stranger),
               "a table of this program's", __FILE__, __LINE__);
  value = 1;
  test::Record(!gta6d::CellAsInFile(&g_not_code[0], &value) && value == 1, "an address of data is not taken for code", __FILE__, __LINE__);
  int here = 0;
  test::Record(!gta6d::CellAsInFile(&here, &value) && value == 1, "memory of no library's", __FILE__, __LINE__);
  return test::Finish("image_cell_tests");
}
