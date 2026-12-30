// runtime/src/audit_storage.h
// Low-level append-only file storage for the S5 audit sink. Platform modules
// provide atomic write, exclusive append, flush and file replacement.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace nirq::audit::storage {

// Opens an append-only writer. The returned handle is opaque. On Windows the
// writer takes an exclusive write share so a second process cannot interleave
// records; readers may still open the file for reading. Returns 0 or
// NRQ_AUDIT_ERR_* (STORAGE / LOCKED / INVALID).
int32_t open_append(const std::string& utf8_path, void** out_handle);
int32_t write_all(void* handle, const uint8_t* data, std::size_t length);
int32_t sync_file(void* handle);
int32_t close_file(void* handle);

// Reads the complete file into `out`. Returns 0, or STORAGE when absent or
// unreadable.
int32_t read_file(const std::string& utf8_path, std::string& out);

// Writes `data` to a temporary file next to `utf8_path`, flushes it when
// `durable` is nonzero, then atomically replaces `utf8_path`. Returns 0 or
// STORAGE.
int32_t atomic_write_file(const std::string& utf8_path, const std::string& data,
                          bool durable);

int32_t file_exists(const std::string& utf8_path, bool& exists);
int32_t truncate_file(const std::string& utf8_path, uint64_t size);
int32_t remove_file(const std::string& utf8_path);
int32_t rename_replace(const std::string& from_path, const std::string& to_path);

}  // namespace nirq::audit::storage
