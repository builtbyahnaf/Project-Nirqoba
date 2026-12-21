#include "nirqoba/runtime/readonly.h"

#include <atomic>
#include <cstdlib>
#include <cstring>

namespace {

struct NrqReadonlyWorking {
  void* source;
  uint64_t* source_version;
  uint64_t baseline_version;
  void* owned;
  size_t size;
  int dirty;
};

std::atomic<int64_t> live_handles{0};
std::atomic<int64_t> live_owned_bytes{0};

void* allocate_bytes(size_t size) {
  return std::malloc(size == 0 ? 1 : size);
}

}  // namespace

extern "C" {

void* nrq_ro_create(void* source, uint64_t* source_version, size_t size) {
  if (source == nullptr) return nullptr;
  auto* handle = static_cast<NrqReadonlyWorking*>(
      std::malloc(sizeof(NrqReadonlyWorking)));
  if (handle == nullptr) return nullptr;
  handle->source = source;
  handle->source_version = source_version;
  handle->baseline_version = source_version != nullptr ? *source_version : 0;
  handle->owned = nullptr;
  handle->size = size;
  handle->dirty = 0;
  live_handles.fetch_add(1, std::memory_order_relaxed);
  return handle;
}

void* nrq_ro_read_ptr(void* handle_ptr) {
  auto* handle = static_cast<NrqReadonlyWorking*>(handle_ptr);
  if (handle == nullptr) return nullptr;
  return handle->owned != nullptr ? handle->owned : handle->source;
}

void* nrq_ro_write_ptr(void* handle_ptr) {
  auto* handle = static_cast<NrqReadonlyWorking*>(handle_ptr);
  if (handle == nullptr) return nullptr;
  if (handle->owned == nullptr) {
    handle->owned = allocate_bytes(handle->size);
    if (handle->owned == nullptr) std::abort();
    live_owned_bytes.fetch_add(static_cast<int64_t>(handle->size),
                               std::memory_order_relaxed);
    if (handle->source != nullptr && handle->size != 0)
      std::memcpy(handle->owned, handle->source, handle->size);
    // A clean working value shared the source's live bytes, so any source
    // changes made before its first local write are already part of this copy.
    // The baseline becomes the source's current version; a later conflict is
    // reported only when the source advances while local changes exist.
    if (handle->source_version != nullptr)
      handle->baseline_version = *handle->source_version;
  }
  handle->dirty = 1;
  return handle->owned;
}

int32_t nrq_ro_has_changes(void* handle_ptr) {
  auto* handle = static_cast<NrqReadonlyWorking*>(handle_ptr);
  return handle != nullptr && handle->dirty != 0 ? 1 : 0;
}

int32_t nrq_ro_updated(void* handle_ptr) {
  auto* handle = static_cast<NrqReadonlyWorking*>(handle_ptr);
  if (handle == nullptr) return 0;
  if (handle->dirty != 0) return 0;
  if (handle->source_version == nullptr) return 1;
  return *handle->source_version == handle->baseline_version ? 1 : 0;
}

int32_t nrq_ro_refresh(void* handle_ptr) {
  auto* handle = static_cast<NrqReadonlyWorking*>(handle_ptr);
  if (handle == nullptr) return 0;
  const uint64_t current =
      handle->source_version != nullptr ? *handle->source_version : 0;
  if (handle->dirty != 0 && current != handle->baseline_version) return 0;
  if (handle->owned != nullptr) {
    std::free(handle->owned);
    handle->owned = nullptr;
    live_owned_bytes.fetch_sub(static_cast<int64_t>(handle->size),
                               std::memory_order_relaxed);
  }
  handle->baseline_version = current;
  handle->dirty = 0;
  return 1;
}

int32_t nrq_ro_commit(void* handle_ptr) {
  auto* handle = static_cast<NrqReadonlyWorking*>(handle_ptr);
  if (handle == nullptr) return 0;
  const uint64_t current =
      handle->source_version != nullptr ? *handle->source_version : 0;
  if (handle->dirty != 0 && current != handle->baseline_version) return 0;
  if (handle->dirty == 0) {
    handle->baseline_version = current;
    return 1;
  }
  if (handle->owned != nullptr && handle->source != nullptr && handle->size != 0)
    std::memcpy(handle->source, handle->owned, handle->size);
  if (handle->source_version != nullptr) ++*handle->source_version;
  if (handle->owned != nullptr) {
    std::free(handle->owned);
    handle->owned = nullptr;
    live_owned_bytes.fetch_sub(static_cast<int64_t>(handle->size),
                               std::memory_order_relaxed);
  }
  handle->baseline_version =
      handle->source_version != nullptr ? *handle->source_version : 0;
  handle->dirty = 0;
  return 1;
}

void nrq_ro_detach(void* handle_ptr, void* out, size_t size) {
  auto* handle = static_cast<NrqReadonlyWorking*>(handle_ptr);
  if (handle == nullptr) {
    if (out != nullptr && size != 0) std::memset(out, 0, size);
    return;
  }
  void* current = handle->owned != nullptr ? handle->owned : handle->source;
  const size_t copy_size = handle->size < size ? handle->size : size;
  if (out != nullptr && size != 0) std::memset(out, 0, size);
  if (out != nullptr && current != nullptr && copy_size != 0)
    std::memcpy(out, current, copy_size);
  if (handle->owned != nullptr) {
    std::free(handle->owned);
    live_owned_bytes.fetch_sub(static_cast<int64_t>(handle->size),
                               std::memory_order_relaxed);
  }
  std::free(handle);
  live_handles.fetch_sub(1, std::memory_order_relaxed);
}

void nrq_ro_destroy(void* handle_ptr) {
  auto* handle = static_cast<NrqReadonlyWorking*>(handle_ptr);
  if (handle == nullptr) return;
  if (handle->owned != nullptr) {
    std::free(handle->owned);
    live_owned_bytes.fetch_sub(static_cast<int64_t>(handle->size),
                               std::memory_order_relaxed);
  }
  std::free(handle);
  live_handles.fetch_sub(1, std::memory_order_relaxed);
}

int64_t nrq_ro_live_handles(void) {
  return live_handles.load(std::memory_order_relaxed);
}

int64_t nrq_ro_live_owned_bytes(void) {
  return live_owned_bytes.load(std::memory_order_relaxed);
}

}  // extern "C"
