// runtime/src/fs.cpp
// Binary file I/O runtime hooks for asset loading (sprites, levels, audio).

#include "nirqoba/runtime/fs_ops.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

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
  if (path == nullptr || path[0] == '\0') return 0;
#ifdef _WIN32
  return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES ? 1 : 0;
#else
  FILE* fp = nullptr;
  if (open_binary(&fp, path, "rb") != 0) return 0;
  std::fclose(fp);
  return 1;
#endif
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

int32_t nrq_fs_read_text_copy(const char* path, void** out_str) {
  if (out_str == nullptr) return EINVAL;
  *out_str = nullptr;
  void* raw = nullptr;
  int64_t len = 0;
  const int32_t rc = nrq_fs_read_bytes(path, &raw, &len);
  if (rc != 0) return rc;
  auto* text = static_cast<char*>(std::malloc(static_cast<size_t>(len) + 1));
  if (text == nullptr) {
    nrq_fs_free_bytes(raw);
    return ENOMEM;
  }
  if (len > 0 && raw != nullptr) {
    std::memcpy(text, raw, static_cast<size_t>(len));
  }
  text[len] = '\0';
  nrq_fs_free_bytes(raw);
  *out_str = text;
  return 0;
}

const char* nrq_fs_cstr_view(const void* buf) {
  return (buf != nullptr) ? static_cast<const char*>(buf) : "";
}

int32_t nrq_fs_is_file(const char* path) {
  if (path == nullptr || path[0] == '\0') return 0;
#ifdef _WIN32
  const DWORD attrs = GetFileAttributesA(path);
  if (attrs == INVALID_FILE_ATTRIBUTES) return 0;
  return (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0 ? 1 : 0;
#else
  return 0;
#endif
}

int32_t nrq_fs_is_dir(const char* path) {
  if (path == nullptr || path[0] == '\0') return 0;
#ifdef _WIN32
  const DWORD attrs = GetFileAttributesA(path);
  if (attrs == INVALID_FILE_ATTRIBUTES) return 0;
  return (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0 ? 1 : 0;
#else
  return 0;
#endif
}

int32_t nrq_fs_create_dir(const char* path) {
  if (path == nullptr || path[0] == '\0') return EINVAL;
#ifdef _WIN32
  if (CreateDirectoryA(path, nullptr)) return 0;
  const DWORD err = GetLastError();
  return static_cast<int32_t>(err != 0 ? err : 1);
#else
  return ENOSYS;
#endif
}

int32_t nrq_fs_create_dir_all(const char* path) {
  if (path == nullptr || path[0] == '\0') return EINVAL;
#ifdef _WIN32
  const size_t len = std::strlen(path);
  auto* buf = static_cast<char*>(std::malloc(len + 1));
  if (buf == nullptr) return ENOMEM;
  std::memcpy(buf, path, len + 1);
  // Strip trailing slashes (preserving drive root like "C:\").
  size_t end = len;
  while (end > 1 && (buf[end - 1] == '/' || buf[end - 1] == '\\')) {
    if (end == 3 && buf[1] == ':') break;
    buf[--end] = '\0';
  }
  for (size_t i = 0; i < end; ++i) {
    if (buf[i] == '/' || buf[i] == '\\') {
      if (i == 0 || (i == 2 && buf[1] == ':')) continue;
      const char saved = buf[i];
      buf[i] = '\0';
      if (GetFileAttributesA(buf) == INVALID_FILE_ATTRIBUTES) {
        if (!CreateDirectoryA(buf, nullptr)) {
          const DWORD err = GetLastError();
          if (err != ERROR_ALREADY_EXISTS) {
            std::free(buf);
            return static_cast<int32_t>(err != 0 ? err : 1);
          }
        }
      }
      buf[i] = saved;
    }
  }
  if (GetFileAttributesA(buf) == INVALID_FILE_ATTRIBUTES) {
    if (!CreateDirectoryA(buf, nullptr)) {
      const DWORD err = GetLastError();
      if (err != ERROR_ALREADY_EXISTS) {
        std::free(buf);
        return static_cast<int32_t>(err != 0 ? err : 1);
      }
    }
  } else if (nrq_fs_is_dir(buf) == 0) {
    std::free(buf);
    return EEXIST;
  }
  std::free(buf);
  return 0;
#else
  return ENOSYS;
#endif
}

int32_t nrq_fs_remove_file(const char* path) {
  if (path == nullptr || path[0] == '\0') return EINVAL;
#ifdef _WIN32
  if (DeleteFileA(path)) return 0;
  const DWORD err = GetLastError();
  return static_cast<int32_t>(err != 0 ? err : 1);
#else
  return ENOSYS;
#endif
}

int32_t nrq_fs_remove_dir(const char* path) {
  if (path == nullptr || path[0] == '\0') return EINVAL;
#ifdef _WIN32
  if (RemoveDirectoryA(path)) return 0;
  const DWORD err = GetLastError();
  return static_cast<int32_t>(err != 0 ? err : 1);
#else
  return ENOSYS;
#endif
}

int32_t nrq_fs_rename(const char* src, const char* dst) {
  if (src == nullptr || dst == nullptr || src[0] == '\0' || dst[0] == '\0') {
    return EINVAL;
  }
#ifdef _WIN32
  if (MoveFileExA(src, dst, MOVEFILE_REPLACE_EXISTING)) return 0;
  const DWORD err = GetLastError();
  return static_cast<int32_t>(err != 0 ? err : 1);
#else
  return ENOSYS;
#endif
}

struct NrqDirList {
  char** entries;
  int64_t count;
  int64_t cap;
};

int32_t nrq_fs_list_dir_open(const char* path, void** out_list,
                             int64_t* out_count) {
  if (out_list != nullptr) *out_list = nullptr;
  if (out_count != nullptr) *out_count = 0;
  if (path == nullptr || path[0] == '\0' || out_list == nullptr ||
      out_count == nullptr) {
    return EINVAL;
  }
#ifdef _WIN32
  if (nrq_fs_is_dir(path) == 0) {
    return ENOENT;
  }
  const size_t plen = std::strlen(path);
  auto* pattern = static_cast<char*>(std::malloc(plen + 3));
  if (pattern == nullptr) return ENOMEM;
  std::memcpy(pattern, path, plen);
  size_t pos = plen;
  if (pos > 0 && pattern[pos - 1] != '\\' && pattern[pos - 1] != '/') {
    pattern[pos++] = '\\';
  }
  pattern[pos++] = '*';
  pattern[pos] = '\0';

  auto* list = static_cast<NrqDirList*>(std::calloc(1, sizeof(NrqDirList)));
  if (list == nullptr) {
    std::free(pattern);
    return ENOMEM;
  }

  WIN32_FIND_DATAA fd{};
  HANDLE hFind = FindFirstFileA(pattern, &fd);
  std::free(pattern);
  if (hFind == INVALID_HANDLE_VALUE) {
    const DWORD err = GetLastError();
    if (err == ERROR_FILE_NOT_FOUND) {
      *out_list = list;
      *out_count = 0;
      return 0;
    }
    std::free(list);
    return static_cast<int32_t>(err != 0 ? err : 1);
  }

  do {
    if (std::strcmp(fd.cFileName, ".") == 0 ||
        std::strcmp(fd.cFileName, "..") == 0) {
      continue;
    }
    if (list->count == list->cap) {
      const int64_t next_cap = list->cap == 0 ? 16 : list->cap * 2;
      auto** next = static_cast<char**>(
          std::realloc(list->entries, static_cast<size_t>(next_cap) * sizeof(char*)));
      if (next == nullptr) {
        FindClose(hFind);
        nrq_fs_list_dir_free(list);
        return ENOMEM;
      }
      list->entries = next;
      list->cap = next_cap;
    }
    const size_t nlen = std::strlen(fd.cFileName);
    auto* copy = static_cast<char*>(std::malloc(nlen + 1));
    if (copy == nullptr) {
      FindClose(hFind);
      nrq_fs_list_dir_free(list);
      return ENOMEM;
    }
    std::memcpy(copy, fd.cFileName, nlen + 1);
    list->entries[list->count++] = copy;
  } while (FindNextFileA(hFind, &fd));

  FindClose(hFind);
  *out_list = list;
  *out_count = list->count;
  return 0;
#else
  return ENOSYS;
#endif
}

const char* nrq_fs_list_dir_entry(const void* list_ptr, int64_t index) {
  if (list_ptr == nullptr || index < 0) return "";
  const auto* list = static_cast<const NrqDirList*>(list_ptr);
  if (index >= list->count) return "";
  return list->entries[index] != nullptr ? list->entries[index] : "";
}

void nrq_fs_list_dir_free(void* list_ptr) {
  if (list_ptr == nullptr) return;
  auto* list = static_cast<NrqDirList*>(list_ptr);
  for (int64_t i = 0; i < list->count; ++i) {
    std::free(list->entries[i]);
  }
  std::free(list->entries);
  std::free(list);
}

}  // extern "C"