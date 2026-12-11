#include "test_harness.h"

#include "installer_safety.h"

#include <windows.h>
#include <winioctl.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

struct ScopedTempDir {
  fs::path path;
  explicit ScopedTempDir(const std::wstring& prefix) {
    const fs::path base = fs::temp_directory_path();
    const DWORD pid = GetCurrentProcessId();
    const ULONGLONG tick = GetTickCount64();
    path = base / (prefix + L"_" + std::to_wstring(pid) + L"_" +
                   std::to_wstring(tick));
    std::error_code ec;
    fs::create_directories(path, ec);
  }
  ~ScopedTempDir() {
    if (!path.empty()) {
      nirq::installer::DeleteDirectoryRecursiveNoReparse(path.wstring());
    }
  }
};

void write_dummy_file(const fs::path& p, const std::string& content = "x") {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  std::ofstream out(p, std::ios::binary);
  out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

// Create an NTFS directory junction without invoking cmd.exe or requiring admin.
bool create_ntfs_junction(const std::wstring& linkPath,
                          const std::wstring& targetDir) {
  if (!CreateDirectoryW(linkPath.c_str(), nullptr)) return false;

  HANDLE hDir = CreateFileW(
      linkPath.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
      FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (hDir == INVALID_HANDLE_VALUE) {
    RemoveDirectoryW(linkPath.c_str());
    return false;
  }

  const std::wstring canonTarget = nirq::installer::CanonicalizePath(targetDir);
  const std::wstring substName = L"\\??\\" + canonTarget;
  const std::wstring printName = canonTarget;

  const USHORT substBytes = static_cast<USHORT>(substName.size() * sizeof(wchar_t));
  const USHORT printBytes = static_cast<USHORT>(printName.size() * sizeof(wchar_t));
  const DWORD pathBufBytes = substBytes + sizeof(wchar_t) + printBytes + sizeof(wchar_t);
  const DWORD totalBytes = 8 + 8 + pathBufBytes;

  std::vector<BYTE> buf(totalBytes, 0);
  // REPARSE_DATA_BUFFER header for IO_REPARSE_TAG_MOUNT_POINT
  const DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
  const USHORT dataLen = static_cast<USHORT>(8 + pathBufBytes);
  const USHORT reserved = 0;
  const USHORT substOffset = 0;
  const USHORT printOffset = static_cast<USHORT>(substBytes + sizeof(wchar_t));

  std::memcpy(buf.data() + 0, &tag, sizeof(tag));
  std::memcpy(buf.data() + 4, &dataLen, sizeof(dataLen));
  std::memcpy(buf.data() + 6, &reserved, sizeof(reserved));
  std::memcpy(buf.data() + 8, &substOffset, sizeof(substOffset));
  std::memcpy(buf.data() + 10, &substBytes, sizeof(substBytes));
  std::memcpy(buf.data() + 12, &printOffset, sizeof(printOffset));
  std::memcpy(buf.data() + 14, &printBytes, sizeof(printBytes));
  std::memcpy(buf.data() + 16, substName.c_str(), substBytes);
  std::memcpy(buf.data() + 16 + printOffset, printName.c_str(), printBytes);

  DWORD returned = 0;
  const BOOL ok = DeviceIoControl(hDir, FSCTL_SET_REPARSE_POINT, buf.data(),
                                  totalBytes, nullptr, 0, &returned, nullptr);
  CloseHandle(hDir);
  if (!ok) {
    RemoveDirectoryW(linkPath.c_str());
    return false;
  }
  return true;
}

TEST(InstallerSafetyTest, ValidateUninstallDirectoryRejectsArbitraryAndSystemPaths) {
  ScopedTempDir tmp(L"nrq_uninst_val");
  std::wstring canonical;
  std::wstring err;

  // Reject empty, drive root, UNC, and system root.
  ASSERT_FALSE(nirq::installer::ValidateUninstallDirectory(L"", {}, canonical, err));
  ASSERT_FALSE(nirq::installer::ValidateUninstallDirectory(L"C:\\", {}, canonical, err));
  ASSERT_FALSE(nirq::installer::ValidateUninstallDirectory(L"\\\\server\\share\\nirqoba", {}, canonical, err));
  const std::wstring sysRoot = nirq::installer::GetEnvVarW(L"SystemRoot");
  if (!sysRoot.empty()) {
    ASSERT_FALSE(nirq::installer::ValidateUninstallDirectory(sysRoot, {}, canonical, err));
  }

  // Reject empty temp directory lacking bin\nirqoba.exe.
  const fs::path emptyDir = tmp.path / L"not_nirqoba";
  fs::create_directories(emptyDir);
  ASSERT_FALSE(nirq::installer::ValidateUninstallDirectory(emptyDir.wstring(), {}, canonical, err));

  // Reject directory with bin\nirqoba.exe when registered InstallLocation disagrees.
  const fs::path fakeInstall = tmp.path / L"spoofed";
  write_dummy_file(fakeInstall / L"bin" / L"nirqoba.exe");
  write_dummy_file(fakeInstall / L"README.md");
  fs::create_directories(fakeInstall / L"lib" / L"std");

  const fs::path otherRegistered = tmp.path / L"real_install";
  ASSERT_FALSE(nirq::installer::ValidateUninstallDirectory(
      fakeInstall.wstring(), {otherRegistered.wstring()}, canonical, err));

  // Accept when registered InstallLocation matches AND bin\nirqoba.exe exists.
  ASSERT_TRUE(nirq::installer::ValidateUninstallDirectory(
      fakeInstall.wstring(), {fakeInstall.wstring()}, canonical, err));
  ASSERT_TRUE(nirq::installer::CanonicalizePath(fakeInstall.wstring()) == canonical);

  // Accept fallback layout proof when no registry keys remain.
  ASSERT_TRUE(nirq::installer::ValidateUninstallDirectory(
      fakeInstall.wstring(), {}, canonical, err));
}

TEST(InstallerSafetyTest, DeleteDirectoryRecursiveNoReparseDoesNotTraverseJunction) {
  ScopedTempDir tmp(L"nrq_junction");
  const fs::path victimDir = tmp.path / L"victim_target";
  const fs::path victimFile = victimDir / L"keep_me.txt";
  write_dummy_file(victimFile, "precious");

  const fs::path installSubdir = tmp.path / L"install_docs";
  write_dummy_file(installSubdir / L"doc.txt", "removable");

  const fs::path junctionPath = installSubdir / L"evil_link";
  ASSERT_TRUE(create_ntfs_junction(junctionPath.wstring(), victimDir.wstring()));
  ASSERT_TRUE(nirq::installer::IsReparsePointPath(junctionPath.wstring()));

  ASSERT_TRUE(nirq::installer::DeleteDirectoryRecursiveNoReparse(installSubdir.wstring()));
  ASSERT_FALSE(fs::exists(installSubdir));
  // Junction target and its contents MUST remain completely intact.
  ASSERT_TRUE(fs::exists(victimDir));
  ASSERT_TRUE(fs::exists(victimFile));
}

TEST(InstallerSafetyTest, RemoveDirectoryIfEmptyAndSafeSelfDelete) {
  ScopedTempDir tmp(L"nrq_selfdel");
  const fs::path dirWithUserFile = tmp.path / L"non_empty";
  write_dummy_file(dirWithUserFile / L"user_notes.txt", "keep");
  ASSERT_FALSE(nirq::installer::RemoveDirectoryIfEmptyNoReparse(dirWithUserFile.wstring()));
  ASSERT_TRUE(fs::exists(dirWithUserFile / L"user_notes.txt"));

  const fs::path dummyExe = tmp.path / L"uninstall.exe";
  write_dummy_file(dummyExe, "binary");
  ASSERT_TRUE(nirq::installer::SafeSelfDeleteFile(dummyExe.wstring(), false));
  ASSERT_FALSE(fs::exists(dummyExe));
}

}  // namespace
