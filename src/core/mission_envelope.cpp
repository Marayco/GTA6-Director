#include "core/mission_envelope.h"

#include <cstring>

namespace gta6d {
namespace {

constexpr size_t kOffCount64 = 0x38;
constexpr size_t kOffMid = 0x40;
constexpr size_t kOffCount32 = 0x58;
constexpr size_t kOffSlots = 0x5C;
constexpr size_t kEntryHeaderBytes = 0x24;
constexpr uint32_t kMaxEntries = 64;

template <typename T>
T ReadLe(const uint8_t* p) {
  T v{};
  std::memcpy(&v, p, sizeof(T));
  return v;
}

template <typename T>
void WriteLe(uint8_t* p, T v) {
  std::memcpy(p, &v, sizeof(T));
}

template <typename T>
void AppendLe(std::vector<uint8_t>* out, T v) {
  const auto* p = reinterpret_cast<const uint8_t*>(&v);
  out->insert(out->end(), p, p + sizeof(T));
}

struct EmitItem {
  uint64_t key_hash = 0;
  uint64_t tag = 0;
  const uint8_t* blob = nullptr;
  size_t blob_size = 0;
};

void WriteCheckpointFields(uint8_t* blob, uint32_t checkpoint_hash) {
  WriteLe<uint32_t>(blob + 0x08, 1u);               // has_checkpoint
  WriteLe<uint32_t>(blob + 0x0C, checkpoint_hash);  // checkpoint_hash
  WriteLe<uint32_t>(blob + 0x34, 1u);               // restore_flag
}

std::vector<uint8_t> BuildCheckpointBlob(uint32_t checkpoint_hash) {
  std::vector<uint8_t> blob(kEnvCheckpointBlobSize, 0);
  WriteLe<uint64_t>(blob.data(), kEnvTagCheckpoint6894);
  WriteCheckpointFields(blob.data(), checkpoint_hash);
  return blob;
}

void EmitEnvelope(const uint8_t* header, const std::vector<EmitItem>& items, std::vector<uint8_t>* out) {
  const uint32_t n = static_cast<uint32_t>(items.size());
  size_t total = kOffSlots + static_cast<size_t>(n) * 8u;
  for (const EmitItem& it : items) total += kEntryHeaderBytes + it.blob_size;
  out->clear();
  out->reserve(total);

  out->insert(out->end(), header, header + kOffCount64);
  AppendLe<uint64_t>(out, static_cast<uint64_t>(n));
  out->insert(out->end(), header + kOffMid, header + kOffCount32);
  AppendLe<uint32_t>(out, n);
  for (uint32_t i = 0; i < n; ++i) AppendLe<uint64_t>(out, static_cast<uint64_t>(2u * i + 5u));

  for (uint32_t i = 0; i < n; ++i) {
    AppendLe<uint64_t>(out, kEnvTagMapEntry);
    AppendLe<uint64_t>(out, items[i].key_hash);
    AppendLe<uint64_t>(out, static_cast<uint64_t>(2u * i + 6u));
    AppendLe<uint64_t>(out, items[i].tag);
    AppendLe<uint32_t>(out, static_cast<uint32_t>(items[i].blob_size));
    if (items[i].blob_size > 0) {
      out->insert(out->end(), items[i].blob, items[i].blob + items[i].blob_size);
    }
  }
}

}  // namespace

bool ParseLaunchEnvelope(const uint8_t* data, size_t size, LaunchEnvelopeInfo* out) {
  if (!out) return false;
  *out = LaunchEnvelopeInfo{};
  if (!data || size < kOffSlots) return false;
  if (ReadLe<uint64_t>(data + 0x00) != kEnvTagRoot) return false;
  if (ReadLe<uint64_t>(data + 0x08) != 2ull) return false;
  if (ReadLe<uint64_t>(data + 0x18) != kEnvTagFieldA) return false;
  if (ReadLe<uint64_t>(data + 0x28) != kEnvTagFieldB) return false;
  if (ReadLe<uint64_t>(data + 0x50) != kEnvTagMapEntry) return false;

  const uint64_t count64 = ReadLe<uint64_t>(data + kOffCount64);
  const uint32_t count32 = ReadLe<uint32_t>(data + kOffCount32);
  if (count64 != static_cast<uint64_t>(count32) || count32 > kMaxEntries) return false;
  if (static_cast<size_t>(count32) * 8u > size - kOffSlots) return false;

  bool canonical = true;
  for (uint32_t i = 0; i < count32; ++i) {
    if (ReadLe<uint64_t>(data + kOffSlots + static_cast<size_t>(i) * 8u) != static_cast<uint64_t>(2u * i + 5u)) {
      canonical = false;
    }
  }

  size_t pos = kOffSlots + static_cast<size_t>(count32) * 8u;
  out->entries.reserve(count32);
  for (uint32_t i = 0; i < count32; ++i) {
    if (size - pos < kEntryHeaderBytes) return false;
    if (ReadLe<uint64_t>(data + pos + 0x00) != kEnvTagMapEntry) return false;
    LaunchEnvelopeEntry e;
    e.key_hash = ReadLe<uint64_t>(data + pos + 0x08);
    e.slot_index = ReadLe<uint64_t>(data + pos + 0x10);
    e.tag = ReadLe<uint64_t>(data + pos + 0x18);
    e.blob_size = ReadLe<uint32_t>(data + pos + 0x20);
    if (static_cast<size_t>(e.blob_size) > size - pos - kEntryHeaderBytes) return false;
    e.blob_offset = pos + kEntryHeaderBytes;
    if (e.slot_index != static_cast<uint64_t>(2u * i + 6u)) canonical = false;

    if (e.key_hash == kEnvKeyParentRpc) out->has_parent_rpc = true;
    if (e.key_hash == kEnvKeyTriggerArea) out->has_trigger_area = true;
    if (e.key_hash == kEnvKeyService && e.blob_size >= 16u &&
        ReadLe<uint64_t>(data + e.blob_offset) == kEnvTagService0FAC) {
      out->service_id = ReadLe<uint32_t>(data + e.blob_offset + 8u);
      out->service_hash = ReadLe<uint32_t>(data + e.blob_offset + 12u);
      if (out->service_hash == kStoryActorServiceHash) out->has_story_service = true;
    }
    if (e.key_hash == kEnvKeyCheckpoint) {
      if (out->checkpoint_index < 0) out->checkpoint_index = static_cast<int>(i);
      ++out->checkpoint_key_count;
      if (e.blob_size == kEnvCheckpointBlobSize &&
          ReadLe<uint64_t>(data + e.blob_offset) == kEnvTagCheckpoint6894) {
        out->has_checkpoint_blob = true;
        out->existing_checkpoint = ReadLe<uint32_t>(data + e.blob_offset + 0x0C);
      }
    }

    out->entries.push_back(e);
    pos = e.blob_offset + e.blob_size;
  }
  if (pos != size) return false;

  out->valid = true;
  out->canonical_slots = canonical;
  out->entry_count = count32;
  return true;
}

bool SpliceCheckpointEnvelope(const uint8_t* src, size_t size, uint32_t checkpoint_hash,
                              std::vector<uint8_t>* out, std::string* mode) {
  if (!out || checkpoint_hash == 0) {
    if (mode) *mode = "invalid-args";
    return false;
  }
  LaunchEnvelopeInfo info;
  if (!ParseLaunchEnvelope(src, size, &info)) {
    if (mode) *mode = "invalid-envelope";
    return false;
  }
  if (!info.canonical_slots) {
    if (mode) *mode = "non-canonical-slots";
    return false;
  }
  if (info.checkpoint_key_count > 1) {
    if (mode) *mode = "duplicate-checkpoint-key";
    return false;
  }

  // Case 1: existing 72-byte 0x6894 checkpoint record -> update in place (preserves exact length).
  if (info.checkpoint_index >= 0) {
    const LaunchEnvelopeEntry& existing = info.entries[static_cast<size_t>(info.checkpoint_index)];
    if (existing.blob_size == kEnvCheckpointBlobSize &&
        ReadLe<uint64_t>(src + existing.blob_offset) == kEnvTagCheckpoint6894) {
      out->assign(src, src + size);
      WriteCheckpointFields(out->data() + existing.blob_offset, checkpoint_hash);
      if (mode) *mode = "replace-in-place";
      return true;
    }
    // Non-canonical existing checkpoint blob: rebuild entry with canonical 72-byte blob.
    const std::vector<uint8_t> blob = BuildCheckpointBlob(checkpoint_hash);
    std::vector<EmitItem> items;
    items.reserve(info.entries.size());
    for (size_t i = 0; i < info.entries.size(); ++i) {
      if (static_cast<int>(i) == info.checkpoint_index) {
        items.push_back({kEnvKeyCheckpoint, kEnvTagBlob, blob.data(), blob.size()});
      } else {
        const LaunchEnvelopeEntry& e = info.entries[i];
        items.push_back({e.key_hash, e.tag, src + e.blob_offset, e.blob_size});
      }
    }
    EmitEnvelope(src, items, out);
    if (mode) *mode = "replace-rebuilt";
    return true;
  }

  // Case 2: insert new checkpoint entry sorted by low 32 bits of key_hash.
  if (info.entry_count >= kMaxEntries) {
    if (mode) *mode = "entry-limit";
    return false;
  }
  const uint32_t cp_lo = static_cast<uint32_t>(kEnvKeyCheckpoint);
  size_t insert_at = info.entries.size();
  for (size_t i = 0; i < info.entries.size(); ++i) {
    if (cp_lo < static_cast<uint32_t>(info.entries[i].key_hash)) {
      insert_at = i;
      break;
    }
  }
  const std::vector<uint8_t> blob = BuildCheckpointBlob(checkpoint_hash);
  std::vector<EmitItem> items;
  items.reserve(info.entries.size() + 1u);
  for (size_t i = 0; i < info.entries.size(); ++i) {
    if (i == insert_at) items.push_back({kEnvKeyCheckpoint, kEnvTagBlob, blob.data(), blob.size()});
    const LaunchEnvelopeEntry& e = info.entries[i];
    items.push_back({e.key_hash, e.tag, src + e.blob_offset, e.blob_size});
  }
  if (insert_at == info.entries.size()) {
    items.push_back({kEnvKeyCheckpoint, kEnvTagBlob, blob.data(), blob.size()});
  }
  EmitEnvelope(src, items, out);
  if (mode) *mode = "insert-sorted";
  return true;
}

bool PatchEnvelopeServiceId(std::vector<uint8_t>* bytes, uint32_t service_id, uint32_t service_hash) {
  if (!bytes || bytes->size() < 16u) return false;
  for (size_t i = 0; i + 16u <= bytes->size(); ++i) {
    if (ReadLe<uint64_t>(bytes->data() + i) == kEnvTagService0FAC) {
      WriteLe<uint32_t>(bytes->data() + i + 8u, service_id);
      WriteLe<uint32_t>(bytes->data() + i + 12u, service_hash);
      return true;
    }
  }
  return false;
}

uint32_t StoryServiceIn(const uint8_t* data, size_t size, uint32_t best) {
  // A descriptor is its tag, the id and the service's hash; it lies at whole words of four bytes. An id is a small count of the
  // services since the save was loaded: a number beyond that is something else that looks alike.
  constexpr uint32_t kMostServices = 1u << 24;
  constexpr size_t kSize = 16;
  if (!data) return best;
  for (size_t at = 0; at + kSize <= size; at += 4) {
    if (ReadLe<uint32_t>(data + at + 12) != kStoryActorServiceHash) continue;
    if (ReadLe<uint64_t>(data + at) != kEnvTagService0FAC) continue;
    const uint32_t id = ReadLe<uint32_t>(data + at + 8);
    if (id != 0 && id < kMostServices && id > best) best = id;
  }
  return best;
}

bool CanCarryAMission(const LaunchEnvelopeInfo& env) {
  // The two keepers of the free world's helpers, and the one helper that names itself.
  constexpr uint32_t kKeepers[] = {0x042879F4u, 0x843A7830u, 0x8A6A62BFu};
  if (!env.valid || env.has_trigger_area || env.checkpoint_index >= 0) return false;
  for (uint32_t keeper : kKeepers) {
    if (env.service_hash == keeper) return true;
  }
  return false;
}

}  // namespace gta6d
