// runtime/src/fs.cpp
// Binary file I/O runtime hooks for asset loading (sprites, levels, audio).

#include "nirqoba/runtime/fs_ops.h"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

int open_binary(FILE** out_fp, const char* path, const char* mode) {
  if (out_fp == nullptr || path == nullptr || mode == nullptr) return EINVAL;
  *out_fp = nullptr;
#ifdef _WIN32
  const errno_t err = fopen_s(out_fp, path, mode);
  if (err != 0 || *out_fp == nullptr) {
    return err != 0 ? static_cast<int>(err) : ENOENT;
  }
  return 0;
#else
  *out_fp = std::fopen(path, mode);
  if (*out_fp == nullptr) {
    return errno != 0 ? errno : ENOENT;
  }
  return 0;
#endif
}

int seek_end_64(FILE* fp) {
#ifdef _WIN32
  return _fseeki64(fp, 0, SEEK_END);
#else
  return std::fseek(fp, 0, SEEK_END);
#endif
}

int seek_set_64(FILE* fp) {
#ifdef _WIN32
  return _fseeki64(fp, 0, SEEK_SET);
#else
  return std::fseek(fp, 0, SEEK_SET);
#endif
}

int64_t tell_64(FILE* fp) {
#ifdef _WIN32
  return static_cast<int64_t>(_ftelli64(fp));
#else
  return static_cast<int64_t>(std::ftell(fp));
#endif
}

}  // namespace

extern "C" {

int32_t nrq_fs_read_bytes(const char* path, void** out_data, int64_t* out_len) {
  if (path == nullptr || out_data == nullptr || out_len == nullptr) {
    return EINVAL;
  }
  *out_data = nullptr;
  *out_len = 0;

  FILE* fp = nullptr;
  const int open_err = open_binary(&fp, path, "rb");
  if (open_err != 0) return static_cast<int32_t>(open_err);

  if (seek_end_64(fp) != 0) {
    const int err = errno != 0 ? errno : EIO;
    std::fclose(fp);
    return static_cast<int32_t>(err);
  }
  const int64_t size = tell_64(fp);
  if (size < 0) {
    const int err = errno != 0 ? errno : EIO;
    std::fclose(fp);
    return static_cast<int32_t>(err);
  }
  if (seek_set_64(fp) != 0) {
    const int err = errno != 0 ? errno : EIO;
    std::fclose(fp);
    return static_cast<int32_t>(err);
  }

  if (size == 0) {
    std::fclose(fp);
    return 0;
  }

  void* buffer = std::malloc(static_cast<size_t>(size));
  if (buffer == nullptr) {
    std::fclose(fp);
    return ENOMEM;
  }

  const size_t read_bytes =
      std::fread(buffer, 1, static_cast<size_t>(size), fp);
  const int read_err = std::ferror(fp) ? (errno != 0 ? errno : EIO) : 0;
  std::fclose(fp);

  if (read_err != 0 || read_bytes != static_cast<size_t>(size)) {
    std::free(buffer);
    return read_err != 0 ? static_cast<int32_t>(read_err) : EIO;
  }

  *out_data = buffer;
  *out_len = size;
  return 0;
}


uint8_t nrq_fs_byte_at(const void* data, int64_t index) {
  if (data == nullptr || index < 0) return 0;
  const auto* bytes = static_cast<const uint8_t*>(data);
  return bytes[static_cast<size_t>(index)];
}

void nrq_fs_free_bytes(void* data) {
  if (data != nullptr) std::free(data);
}


int32_t nrq_fs_write_bytes(const char* path, const void* data, int64_t len) {
  if (path == nullptr || len < 0 || (len > 0 && data == nullptr)) {
    return EINVAL;
  }
  FILE* fp = nullptr;
  const int open_err = open_binary(&fp, path, "wb");
  if (open_err != 0) return static_cast<int32_t>(open_err);

  if (len > 0) {
    const size_t written =
        std::fwrite(data, 1, static_cast<size_t>(len), fp);
    if (written != static_cast<size_t>(len)) {
      const int err = errno != 0 ? errno : EIO;
      std::fclose(fp);
      return static_cast<int32_t>(err);
    }
  }
  if (std::fclose(fp) != 0) {
    return errno != 0 ? static_cast<int32_t>(errno) : EIO;
  }
  return 0;
}


int32_t nrq_fs_exists(const char* path) {
  if (path == nullptr) return 0;
  FILE* fp = nullptr;
  if (open_binary(&fp, path, "rb") != 0) return 0;
  std::fclose(fp);
  return 1;
}

int32_t nrq_fs_byte_size(const char* path, int64_t* out_size) {
  if (path == nullptr || out_size == nullptr) return EINVAL;
  *out_size = 0;
  FILE* fp = nullptr;
  const int open_err = open_binary(&fp, path, "rb");
  if (open_err != 0) return static_cast<int32_t>(open_err);
  if (seek_end_64(fp) != 0) {
    const int err = errno != 0 ? errno : EIO;
    std::fclose(fp);
    return static_cast<int32_t>(err);
  }
  const int64_t size = tell_64(fp);
  std::fclose(fp);
  if (size < 0) return EIO;
  *out_size = size;
  return 0;
}

}  // extern "C"