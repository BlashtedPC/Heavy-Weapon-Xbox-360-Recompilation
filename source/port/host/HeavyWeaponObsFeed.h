#pragma once

// Private-only source candidate. This API has no gamertag, account, token,
// lobby ID, title save, chat, player list, or arbitrary metadata field.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace heavy_weapon::obs {
struct PublicSnapshot {
  bool title_running = false;
  bool exclusive_ui = false;
  std::uint64_t frames = 0;
  double fps = 0;
};

inline std::string PublicText(const PublicSnapshot& s) {
  if (!s.title_running || s.exclusive_ui) return {};
  std::string out = "Heavy Weapon";
  if (s.frames >= 2 && std::isfinite(s.fps) && s.fps > 0) {
    const auto rounded = std::lround(std::min(s.fps, 9999.0));
    if (rounded > 0) out += " | " + std::to_string(rounded) + " FPS";
  }
  return out;
}

inline bool ExactOwnedText(std::string_view s) {
  constexpr std::string_view base = "Heavy Weapon";
  if (s.empty() || s == base) return true;
  constexpr std::string_view prefix = "Heavy Weapon | ";
  if (!s.starts_with(prefix) || !s.ends_with(" FPS")) return false;
  s.remove_prefix(prefix.size()); s.remove_suffix(4);
  return s.size() >= 1 && s.size() <= 4 && s.front() >= '1' &&
      s.front() <= '9' && std::ranges::all_of(s, [](char c){return c >= '0' && c <= '9';});
}

inline bool RegularLocalPath(const std::filesystem::path& p, bool may_be_missing) {
  if (!p.is_absolute() || p.root_name().native().size()!=2 ||
      GetDriveTypeW(p.root_path().c_str())!=DRIVE_FIXED) return false;
  for (auto cursor = p; !cursor.empty(); cursor = cursor.parent_path()) {
    const auto attr = GetFileAttributesW(cursor.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
      const auto error = GetLastError();
      if (!may_be_missing || (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND)) return false;
    } else if (attr & FILE_ATTRIBUTE_REPARSE_POINT) return false;
    const auto parent = cursor.parent_path();
    if (parent == cursor) break;
  }
  return true;
}

// Worker only. Refuse symlinks/reparse paths and nonfeature files; no partial
// final file appears, and old valid output is preserved on replacement failure.
inline bool ReplacePublicFile(const std::filesystem::path& root, std::string_view content) {
  if (!ExactOwnedText(content) || !RegularLocalPath(root, false)) return false;
  const auto folder = root / L"obs";
  const auto dest = folder / L"heavy_weapon_public.txt";
  if (!RegularLocalPath(dest, true)) return false;
  std::error_code ec;
  if (std::filesystem::exists(dest, ec)) {
    if (ec || !std::filesystem::is_regular_file(dest, ec) || ec ||
        std::filesystem::file_size(dest, ec) > 32 || ec) return false;
    std::ifstream in(dest, std::ios::binary);
    if (!in) return false;
    std::string old((std::istreambuf_iterator<char>(in)), {});
    if (!ExactOwnedText(old)) return false;
  } else if (content.empty()) {
    // Default Off, or no prior output: do not create even an empty file.
    return !ec;
  }
  std::filesystem::create_directory(folder, ec);
  if (ec || !RegularLocalPath(dest, true)) return false;
  static std::atomic<unsigned long long> sequence{0};
  const auto tmp = folder / (L".heavy_weapon_public." +
          std::to_wstring(GetCurrentProcessId()) + L"." +
          std::to_wstring(sequence.fetch_add(1)) + L".tmp");
  HANDLE file=CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
  if(file==INVALID_HANDLE_VALUE) return false;
  DWORD written=0;
  const BOOL wrote=WriteFile(file,content.data(),static_cast<DWORD>(content.size()),&written,nullptr);
  const bool valid=wrote && written==content.size() && FlushFileBuffers(file);
  CloseHandle(file);
  if (!valid || !RegularLocalPath(dest,true) ||
      !MoveFileExW(tmp.c_str(),dest.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    DeleteFileW(tmp.c_str()); // exact temp file owned by this worker only.
    return false;
  }
  return true;
}

class PublicWriter {
 public:
  explicit PublicWriter(std::filesystem::path root) : root_(std::move(root)), worker_([this]{ Run(); }) {}
  ~PublicWriter() {
    {
      std::lock_guard lock(mutex_);
      stop_ = true;
      desired_.clear();
      ++version_;
    }
    wake_.notify_one();
    worker_.join();
  }
  PublicWriter(const PublicWriter&)=delete;
  PublicWriter& operator=(const PublicWriter&)=delete;

  // UI thread only submits a tiny coalesced public payload. It never touches
  // the disk, opens a socket, or blocks on the writer.
  void Publish(bool enabled, const PublicSnapshot& state) {
    auto text=enabled ? PublicText(state) : std::string{};
    {
      std::lock_guard lock(mutex_);
      if (desired_ == text) return;
      desired_=std::move(text);
      ++version_;
    }
    wake_.notify_one();
  }

 private:
  void Run() {
    using clock=std::chrono::steady_clock;
    auto next=clock::now();
    std::uint64_t applied=std::numeric_limits<std::uint64_t>::max();
    bool failed=false;
    for (;;) {
      std::unique_lock lock(mutex_);
      wake_.wait(lock,[&]{return stop_||version_!=applied;});
      // Coalesce positive updates to at most two writes per second. A new
      // privacy/Guide clear bypasses that delay unless a previous write failed.
      if(!stop_ && (failed || !desired_.empty()) && clock::now()<next) {
        wake_.wait_until(lock,next,[&]{return stop_||(!failed&&desired_.empty());});
      }
      const auto payload=desired_;
      const auto generation=version_;
      const bool ending=stop_;
      lock.unlock();
      failed=!ReplacePublicFile(root_,payload);
      next=clock::now()+std::chrono::milliseconds(500);
      if(!failed)applied=generation;
      if(ending)break;
    }
  }
  const std::filesystem::path root_;
  std::mutex mutex_;
  std::condition_variable wake_;
  std::string desired_;
  std::uint64_t version_=0;
  bool stop_=false;
  std::thread worker_;
};
} // namespace heavy_weapon::obs
