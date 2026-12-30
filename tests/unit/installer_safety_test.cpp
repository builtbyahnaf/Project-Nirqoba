#include "test_harness.h"

#include "installer_safety.h"

#include <windows.h>
#include <winioctl.h>

#include <algorithm>
#include <cstdint>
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

std::vector<BYTE> build_payload(
    const std::vector<std::pair<std::string, std::string>>& entries) {
  std::vector<BYTE> out;
  out.insert(out.end(), {'N', 'R', 'Q', 'B'});
  const uint32_t count = static_cast<uint32_t>(entries.size());
  const BYTE* countBytes = reinterpret_cast<const BYTE*>(&count);
  out.insert(out.end(), countBytes, countBytes + sizeof(count));
  for (const auto& kv : entries) {
    const uint16_t pathLen = static_cast<uint16_t>(kv.first.size());
    const BYTE* plenBytes = reinterpret_cast<const BYTE*>(&pathLen);
    out.insert(out.end(), plenBytes, plenBytes + sizeof(pathLen));
    out.insert(out.end(), kv.first.begin(), kv.first.end());
    const uint32_t fileSize = static_cast<uint32_t>(kv.second.size());
    const BYTE* fszBytes = reinterpret_cast<const BYTE*>(&fileSize);
    out.insert(out.end(), fszBytes, fszBytes + sizeof(fileSize));
    out.insert(out.end(), kv.second.begin(), kv.second.end());
  }
  return out;
}

TEST(InstallerSafetyTest, PayloadRejectsZipSlipTraversalAndMalformedBuffers) {
  ScopedTempDir tmp(L"nrq_zipslip");
  const fs::path installDir = tmp.path / L"install_root";
  std::wstring err;

  // Zip-slip and forbidden path variants.
  const std::vector<std::string> badPaths = {
      "../escaped.txt",
      "bin\\..\\..\\escaped.txt",
      "C:\\Windows\\evil.dll",
      "\\\\server\\share\\evil.txt",
      "\\leading_backslash.txt",
      "/leading_slash.txt",
      "bin\\nirqoba.exe:evil_ads",
      "bin\\..\\bin\\nirqoba.exe",
      "bin\\\\double_sep.txt",
      "bin\\",
  };
  for (const std::string& bad : badPaths) {
    const std::vector<BYTE> payload = build_payload({{bad, "bad"}});
    ASSERT_FALSE(nirq::installer::ExtractPayloadToDirectory(
        payload.data(), payload.size(), installDir.wstring(), {}, err));
    ASSERT_FALSE(fs::exists(tmp.path / L"escaped.txt"));
  }

  // Truncated / OOB payloads.
  const std::vector<BYTE> shortHeader = {'N', 'R', 'Q'};
  ASSERT_FALSE(nirq::installer::ExtractPayloadToDirectory(
      shortHeader.data(), shortHeader.size(), installDir.wstring(), {}, err));
  ASSERT_FALSE(nirq::installer::ExtractPayloadToDirectory(
      nullptr, 16, installDir.wstring(), {}, err));

  std::vector<BYTE> valid = build_payload({{"bin\\hello.txt", "hello world"}});
  // Truncating any tail byte must fail cleanly without OOB read.
  for (size_t cut = 1; cut < valid.size() - 8; ++cut) {
    ASSERT_FALSE(nirq::installer::ExtractPayloadToDirectory(
        valid.data(), valid.size() - cut, installDir.wstring(), {}, err));
  }
  // Trailing garbage must also be rejected.
  valid.push_back(0xFF);
  ASSERT_FALSE(nirq::installer::ExtractPayloadToDirectory(
      valid.data(), valid.size(), installDir.wstring(), {}, err));
}

TEST(InstallerSafetyTest, PayloadExtractsValidAndLongPathsAndBlocksJunctions) {
  ScopedTempDir tmp(L"nrq_extract");
  const fs::path installDir = tmp.path / L"install_root";
  std::wstring err;

  // Build a nested path well past MAX_PATH (260) to verify no swprintf_s/wcscpy_s crash.
  std::string deepRel = "docs";
  for (int i = 0; i < 8; ++i) {
    deepRel += "\\segment_0123456789_abcdefghij_012345";
  }
  deepRel += "\\deep_file.txt";
  ASSERT_TRUE((installDir.wstring().size() + deepRel.size()) > 270);

  const std::vector<BYTE> payload = build_payload({
      {"bin\\nirqoba.exe", "MZ-fake-compiler"},
      {deepRel, "deep-content-ok"},
  });
  int progressCallbacks = 0;
  ASSERT_TRUE(nirq::installer::ExtractPayloadToDirectory(
      payload.data(), payload.size(), installDir.wstring(),
      [&](uint32_t, uint32_t, const std::wstring&) { ++progressCallbacks; },
      err));
  ASSERT_EQ(progressCallbacks, 2);

  // Verify extracted file contents.
  std::ifstream in(installDir / L"bin" / L"nirqoba.exe", std::ios::binary);
  std::string content((std::istreambuf_iterator<char>(in)),
                      std::istreambuf_iterator<char>());
  ASSERT_EQ(content, "MZ-fake-compiler");

  // Junction inside target root must block extraction without writing to target.
  const fs::path outsideDir = tmp.path / L"outside";
  fs::create_directories(outsideDir);
  const fs::path linkSubdir = installDir / L"linked";
  ASSERT_TRUE(create_ntfs_junction(linkSubdir.wstring(), outsideDir.wstring()));
  const std::vector<BYTE> junctionPayload =
      build_payload({{"linked\\pwn.txt", "should-not-write"}});
  ASSERT_FALSE(nirq::installer::ExtractPayloadToDirectory(
      junctionPayload.data(), junctionPayload.size(), installDir.wstring(), {},
      err));
  ASSERT_FALSE(fs::exists(outsideDir / L"pwn.txt"));
}

TEST(InstallerSafetyTest, RegistryPathManipulationAndErrorMoreDataSafety) {
  // Pure PATH add/remove invariants.
  bool changed = false;
  std::wstring added = nirq::installer::ComputeAddedPath(
      L"C:\\Windows\\System32;C:\\Tools\\", L"C:\\Nirqoba\\bin\\", changed);
  ASSERT_TRUE(changed);
  ASSERT_TRUE(added == L"C:\\Windows\\System32;C:\\Tools\\;C:\\Nirqoba\\bin");

  // Case-insensitive + trailing-slash dedup.
  std::wstring dup = nirq::installer::ComputeAddedPath(
      added, L"c:\\nirqoba\\bin\\", changed);
  ASSERT_FALSE(changed);
  ASSERT_TRUE(dup == added);

  // Removal preserves all other entries cleanly.
  std::wstring removed = nirq::installer::ComputeRemovedPath(
      added, L"c:\\nirqoba\\bin", changed);
  ASSERT_TRUE(changed);
  ASSERT_TRUE(removed == L"C:\\Windows\\System32;C:\\Tools\\");

  // Removing absent entry is a no-op (`changed == false`).
  std::wstring noop = nirq::installer::ComputeRemovedPath(
      removed, L"C:\\Other\\bin", changed);
  ASSERT_FALSE(changed);
  ASSERT_TRUE(noop == removed);

  // Mocked registry query: ERROR_MORE_DATA on 2nd call -> retries and succeeds.
  int callNum = 0;
  const std::wstring grownPath = L"C:\\Windows\\System32;D:\\VeryLongExistingEntry\\bin";
  auto growingQuery = [&](const wchar_t* name, DWORD* type, LPBYTE data,
                          DWORD* cb) -> LSTATUS {
    ++callNum;
    if (wcscmp(name, L"PATH") != 0) return ERROR_FILE_NOT_FOUND;
    if (type) *type = REG_EXPAND_SZ;
    if (data == nullptr) {
      *cb = 16;  // Initially reports small size before concurrent growth.
      return ERROR_SUCCESS;
    }
    const DWORD needed = static_cast<DWORD>((grownPath.size() + 1) * sizeof(wchar_t));
    if (*cb < needed) {
      *cb = needed;
      return ERROR_MORE_DATA;
    }
    std::memcpy(data, grownPath.c_str(), needed);
    *cb = needed;
    return ERROR_SUCCESS;
  };
  std::wstring matchedName;
  DWORD outType = 0;
  std::wstring outVal;
  bool found = false;
  ASSERT_TRUE(nirq::installer::ReadRegistryStringValueChecked(
      growingQuery, {L"Path", L"PATH"}, matchedName, outType, outVal, found));
  ASSERT_TRUE(found);
  ASSERT_TRUE(matchedName == L"PATH");
  ASSERT_EQ(outType, static_cast<DWORD>(REG_EXPAND_SZ));
  ASSERT_TRUE(outVal == grownPath);

  // Persistent ERROR_MORE_DATA must return false so PATH is NEVER wiped.
  auto alwaysMoreData = [](const wchar_t*, DWORD* type, LPBYTE data,
                           DWORD* cb) -> LSTATUS {
    if (type) *type = REG_EXPAND_SZ;
    *cb = 64;
    return data == nullptr ? ERROR_SUCCESS : ERROR_MORE_DATA;
  };
  ASSERT_FALSE(nirq::installer::ReadRegistryStringValueChecked(
      alwaysMoreData, {L"Path", L"PATH"}, matchedName, outType, outVal, found));

  // Access denied must return false so PATH is NEVER wiped.
  auto accessDenied = [](const wchar_t*, DWORD*, LPBYTE, DWORD*) -> LSTATUS {
    return ERROR_ACCESS_DENIED;
  };
  ASSERT_FALSE(nirq::installer::ReadRegistryStringValueChecked(
      accessDenied, {L"Path", L"PATH"}, matchedName, outType, outVal, found));

  // Missing value returns ok with found == false.
  auto notFound = [](const wchar_t*, DWORD*, LPBYTE, DWORD*) -> LSTATUS {
    return ERROR_FILE_NOT_FOUND;
  };
  ASSERT_TRUE(nirq::installer::ReadRegistryStringValueChecked(
      notFound, {L"Path", L"PATH"}, matchedName, outType, outVal, found));
  ASSERT_FALSE(found);
}

TEST(InstallerSafetyTest, Sha256MatchesKnownVectors) {
  using nirq::installer::ComputeSha256Hex;
  using nirq::installer::Sha256Hasher;

  ASSERT_TRUE(ComputeSha256Hex(nullptr, 0) ==
              L"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

  const std::string abc = "abc";
  ASSERT_TRUE(ComputeSha256Hex(reinterpret_cast<const BYTE*>(abc.data()),
                               abc.size()) ==
              L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

  // A 56-byte input requires the two-block padding path.
  const std::string twoBlock =
      "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  const std::wstring twoBlockDigest =
      L"248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1";
  ASSERT_TRUE(ComputeSha256Hex(
                  reinterpret_cast<const BYTE*>(twoBlock.data()),
                  twoBlock.size()) == twoBlockDigest);

  // Streaming updates in small chunks must produce the same digest.
  Sha256Hasher chunked;
  std::size_t offset = 0;
  std::size_t chunk = 1;
  while (offset < twoBlock.size()) {
    const std::size_t take = std::min(chunk, twoBlock.size() - offset);
    chunked.Update(reinterpret_cast<const uint8_t*>(twoBlock.data()) + offset,
                   take);
    offset += take;
    chunk = (chunk % 7) + 1;
  }
  uint8_t digest[32];
  chunked.Final(digest);
  static const wchar_t kHexDigits[] = L"0123456789abcdef";
  std::wstring hex(64, L'0');
  for (std::size_t i = 0; i < 32; ++i) {
    hex[2 * i] = kHexDigits[digest[i] >> 4];
    hex[2 * i + 1] = kHexDigits[digest[i] & 0x0f];
  }
  ASSERT_TRUE(hex == twoBlockDigest);
}

TEST(InstallerSafetyTest, ReleaseVersionParsingAndComparison) {
  using nirq::installer::CompareReleaseVersions;
  using nirq::installer::ParseReleaseVersion;
  using nirq::installer::ParsedReleaseVersion;

  ParsedReleaseVersion parsed;
  ASSERT_TRUE(ParseReleaseVersion(L"1.262-beta", parsed));
  ASSERT_EQ(parsed.major, 1u);
  ASSERT_EQ(parsed.minor, 262u);
  ASSERT_EQ(parsed.patch, 0u);
  ASSERT_EQ(parsed.build, 0u);
  ASSERT_TRUE(parsed.hasPrerelease);
  ASSERT_TRUE(parsed.prerelease == L"beta");

  ASSERT_TRUE(ParseReleaseVersion(L"1.014-beta", parsed));
  ASSERT_EQ(parsed.minor, 14u);
  ASSERT_TRUE(parsed.hasPrerelease);

  ASSERT_TRUE(ParseReleaseVersion(L"2.0.1.3-rc.1", parsed));
  ASSERT_EQ(parsed.major, 2u);
  ASSERT_EQ(parsed.minor, 0u);
  ASSERT_EQ(parsed.patch, 1u);
  ASSERT_EQ(parsed.build, 3u);
  ASSERT_TRUE(parsed.prerelease == L"rc.1");

  ASSERT_TRUE(ParseReleaseVersion(L"1.262", parsed));
  ASSERT_FALSE(parsed.hasPrerelease);

  const wchar_t* invalidLabels[] = {
      L"",
      L"1",
      L"1.2.3.4.5",
      L"1.2-",
      L"1.2- beta",
      L"1.2-beta.",
      L"1.2-b..eta",
      L"1.2+meta",
      L"1.2.3-x_y",
      L"99999999999.1",
      L"1.262.0.0.0",
      L"v1.262",
      L"1..262",
      L"1.262-beta-gamma",
  };
  for (const wchar_t* label : invalidLabels) {
    const bool accepted = ParseReleaseVersion(label, parsed);
    ASSERT_FALSE(accepted);
  }

  int cmp = 0;
  ASSERT_TRUE(CompareReleaseVersions(L"1.262-beta", L"1.155-beta", cmp));
  ASSERT_EQ(cmp, 1);
  ASSERT_TRUE(CompareReleaseVersions(L"1.014-beta", L"1.155-beta", cmp));
  ASSERT_EQ(cmp, -1);
  ASSERT_TRUE(CompareReleaseVersions(L"1.262", L"1.262-beta", cmp));
  ASSERT_EQ(cmp, 1);
  ASSERT_TRUE(CompareReleaseVersions(L"1.262-beta", L"1.262", cmp));
  ASSERT_EQ(cmp, -1);
  ASSERT_TRUE(CompareReleaseVersions(L"1.262", L"1.262.0.0", cmp));
  ASSERT_EQ(cmp, 0);
  ASSERT_TRUE(CompareReleaseVersions(L"1.262-alpha", L"1.262-beta", cmp));
  ASSERT_EQ(cmp, -1);
  ASSERT_TRUE(CompareReleaseVersions(L"2.0", L"1.999", cmp));
  ASSERT_EQ(cmp, 1);
  ASSERT_TRUE(CompareReleaseVersions(L"1.262-beta", L"1.262-beta", cmp));
  ASSERT_EQ(cmp, 0);
  ASSERT_FALSE(CompareReleaseVersions(L"1.262-beta", L"bad", cmp));
}

TEST(InstallerSafetyTest, InstallVersionPolicyBlocksDowngrades) {
  using Decision = nirq::installer::InstallVersionDecision;
  using nirq::installer::EvaluateInstallVersionPolicy;

  ASSERT_TRUE(EvaluateInstallVersionPolicy(L"", L"1.262-beta") ==
              Decision::kFreshInstall);
  ASSERT_TRUE(EvaluateInstallVersionPolicy(L"", L"bad") ==
              Decision::kInvalidCandidate);
  ASSERT_TRUE(EvaluateInstallVersionPolicy(L"1.262-beta", L"1.300-beta") ==
              Decision::kUpgrade);
  ASSERT_TRUE(EvaluateInstallVersionPolicy(L"1.262-beta", L"1.262-beta") ==
              Decision::kReinstall);
  ASSERT_TRUE(EvaluateInstallVersionPolicy(L"1.300-beta", L"1.262-beta") ==
              Decision::kDowngradeRejected);
  ASSERT_TRUE(EvaluateInstallVersionPolicy(L"1.262", L"1.262-beta") ==
              Decision::kDowngradeRejected);
  ASSERT_TRUE(EvaluateInstallVersionPolicy(L"corrupt", L"1.262-beta") ==
              Decision::kInvalidInstalled);
  ASSERT_TRUE(EvaluateInstallVersionPolicy(L"1.262-beta", L"") ==
              Decision::kInvalidCandidate);
}

}  // namespace
