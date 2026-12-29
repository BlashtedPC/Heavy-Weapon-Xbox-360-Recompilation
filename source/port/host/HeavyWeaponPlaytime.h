#pragma once

// Installation-local time. No game/account identifiers, unlocks, network
// calls, or guest mission state are accepted by this tracker.
#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace heavy_weapon::playtime {
using Millis=std::uint64_t;
inline constexpr Millis minute=60000, hour=60*minute;
inline constexpr Millis max_duration=1000ull*366*24*hour;
inline constexpr Millis max_gap=10000, sample_period=1000;
inline constexpr auto save_period=std::chrono::seconds(30);
inline constexpr std::string_view schema="heavy-weapon-playtime-v1\n";

inline Millis Add(Millis a,Millis b) {
  a=std::min(a,max_duration);
  return a+std::min(b,max_duration-a);
}
inline std::string Format(Millis value) {
  value=std::min(value,max_duration);
  if(value<hour) {
    const auto n=value/minute;
    return std::to_string(n)+(n==1?" minute":" minutes");
  }
  const auto tenths=value/(hour/10);
  auto text=std::to_string(tenths/10);
  if(tenths%10)text+="."+std::to_string(tenths%10);
  return text+(tenths==10?" hour":" hours");
}
inline std::string Encode(Millis value) {
  return std::string(schema)+std::to_string(std::min(value,max_duration))+"\n";
}
inline std::optional<Millis> Decode(std::string_view data) {
  if(data.size()>64 || !data.starts_with(schema) || !data.ends_with('\n'))return {};
  data.remove_prefix(schema.size()); data.remove_suffix(1);
  if(data.empty() || (data.size()>1 && data.front()=='0'))return {};
  Millis n{};
  auto parsed=std::from_chars(data.data(),data.data()+data.size(),n);
  if(parsed.ec!=std::errc{} || parsed.ptr!=data.data()+data.size() || n>max_duration)return {};
  return n;
}
inline Millis Now() {
  return static_cast<Millis>(std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count());
}
class Counter {
 public:
  Millis Observe(bool active,Millis now) {
    const bool prior=active_;const auto last=stamp_;
    if(sampled_ && active==prior && now>=last && now-last<sample_period)return 0;
    const bool had=sampled_;
    sampled_=true;active_=active;stamp_=now;
    if(!had || !active || !prior || now<=last || now-last>max_gap)return 0;
    return now-last;
  }
  void Reset() {sampled_=false;active_=false;stamp_=0;}
 private:
  bool sampled_=false,active_=false;
  Millis stamp_=0;
};

inline bool SafePath(const std::filesystem::path& p,bool missing=false) {
  if (!p.is_absolute() || p.root_name().native().size()!=2 ||
      p.lexically_normal()!=p || GetDriveTypeW(p.root_path().c_str())!=DRIVE_FIXED)return false;
  for(auto cursor=p;!cursor.empty();cursor=cursor.parent_path()) {
    const auto attr=GetFileAttributesW(cursor.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES) {
      const auto e=GetLastError();
      if(!missing || (e!=ERROR_FILE_NOT_FOUND && e!=ERROR_PATH_NOT_FOUND))return false;
    } else if(attr&FILE_ATTRIBUTE_REPARSE_POINT)return false;
    if(cursor.parent_path()==cursor)break;
  }
  return true;
}
inline bool EnsureRoot(const std::filesystem::path& root) {
  if(!SafePath(root,true))return false;
  std::error_code ec;
  std::filesystem::create_directories(root,ec);
  return !ec && SafePath(root) && std::filesystem::is_directory(root,ec) && !ec;
}
inline std::optional<std::wstring> MutexName(const std::filesystem::path& root) {
  if(!SafePath(root))return {};
  HANDLE dir=CreateFileW(root.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                        nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
  if(dir==INVALID_HANDLE_VALUE)return {};
  wchar_t name[32768]{};
  DWORD len=GetFinalPathNameByHandleW(dir,name,DWORD(std::size(name)),FILE_NAME_NORMALIZED);
  CloseHandle(dir);
  if(!len||len>=std::size(name))return {};
  std::uint64_t hash=14695981039346656037ull;
  for(DWORD i=0;i<len;++i){hash^=static_cast<std::uint16_t>(std::towupper(name[i]));hash*=1099511628211ull;}
  return L"Local\\HeavyWeaponPlaytime-"+std::to_wstring(hash);
}
class WriterLease {
 public:
  explicit WriterLease(const std::filesystem::path& root) {
    auto name=MutexName(root);if(!name)return;
    mutex_=CreateMutexW(nullptr,FALSE,name->c_str());if(!mutex_)return;
    auto result=WaitForSingleObject(mutex_,0);
    owned_=result==WAIT_OBJECT_0 || result==WAIT_ABANDONED;
  }
  ~WriterLease(){if(owned_)ReleaseMutex(mutex_);if(mutex_)CloseHandle(mutex_);}
  explicit operator bool() const{return owned_;}
  WriterLease(const WriterLease&)=delete;
  WriterLease& operator=(const WriterLease&)=delete;
 private: HANDLE mutex_=nullptr;bool owned_=false;
};

inline std::filesystem::path File(const std::filesystem::path& root) {
  return root/L"HeavyWeaponPlaytime"/L"total.txt";
}
inline std::optional<Millis> Read(const std::filesystem::path& root) {
  if(!SafePath(root)||!SafePath(File(root),true))return {};
  std::error_code ec;const auto file=File(root);
  if(!std::filesystem::exists(file,ec))return ec?std::nullopt:std::optional<Millis>{0};
  if(!std::filesystem::is_regular_file(file,ec)||ec||std::filesystem::file_size(file,ec)>64||ec)return {};
  std::ifstream in(file,std::ios::binary);if(!in)return {};
  char data[65]{};
  in.read(data,sizeof data);
  if(in.bad() || in.gcount()>64)return {};
  return Decode(std::string_view(data,static_cast<std::size_t>(in.gcount())));
}
inline bool Write(const std::filesystem::path& root,Millis value,std::optional<Millis> expected={}) {
  // Check the pre-existing file before replacing it; never overwrite unknown
  // or corrupt data. Caller holds canonical-root single-writer lease.
  const auto current=Read(root);
  if(!current || (expected && *current!=*expected))return false;
  std::error_code ec;
  const auto dest=File(root),folder=dest.parent_path();
  std::filesystem::create_directory(folder,ec);
  if(ec||!SafePath(dest,true))return false;
  static std::atomic<unsigned long long> sequence{0};
  const auto tmp=folder/(L".heavyweapon-playtime."+std::to_wstring(GetCurrentProcessId())+
      L"."+std::to_wstring(sequence.fetch_add(1))+L".tmp");
  auto payload=Encode(value);
  HANDLE file=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,
                          FILE_ATTRIBUTE_NORMAL|FILE_FLAG_WRITE_THROUGH,nullptr);
  if(file==INVALID_HANDLE_VALUE)return false;
  DWORD written=0;
  bool ok=WriteFile(file,payload.data(),static_cast<DWORD>(payload.size()),&written,nullptr)&&
          written==payload.size()&&FlushFileBuffers(file);
  CloseHandle(file);
  const auto still=Read(root);
  if(!ok||!still||*still!=*current||!SafePath(dest,true)||!MoveFileExW(tmp.c_str(),dest.c_str(),
       MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
    DeleteFileW(tmp.c_str());return false; // exact temporary file owned by us
  }
  return true;
}

struct Status {bool available=false;Millis elapsed=0;bool write_pending=false;};
class Tracker {
 public:
  explicit Tracker(std::filesystem::path root,std::chrono::milliseconds period=save_period)
      :root_(std::move(root)),period_(period),worker_([this]{Run();}) {}
  ~Tracker() {
    {std::lock_guard lock(mutex_);stop_=true;}
    wake_.notify_one(); worker_.join();
  }
  Tracker(const Tracker&)=delete;Tracker& operator=(const Tracker&)=delete;
  void Observe(bool active,Millis now) {
    if(!ready_.load(std::memory_order_acquire)){counter_.Reset();return;}
    const auto inc=counter_.Observe(active,now);
    if(!inc)return;
    std::lock_guard lock(mutex_);
    pending_=Add(pending_,inc);
    elapsed_.store(Add(committed_,pending_),std::memory_order_release);
  }
  void ResetInterval() {counter_.Reset();} // UI thread on focus/restart
  Status Snapshot()const {
    return {ready_.load(std::memory_order_acquire),elapsed_.load(std::memory_order_acquire),save_error_.load(std::memory_order_acquire)};
  }

 private:
  void Run() {
    if(!EnsureRoot(root_))return;
    const WriterLease lease(root_);
    if(!lease)return;
    const auto saved=Read(root_);
    if(!saved)return; // malformed/inaccessible source; preserve it exactly
    {
      std::lock_guard lock(mutex_);
      committed_=*saved;elapsed_.store(committed_,std::memory_order_release);
      ready_.store(true,std::memory_order_release);
    }
    for(;;) {
      std::unique_lock lock(mutex_);
      wake_.wait_for(lock,period_,[&]{return stop_;});
      const bool ending=stop_;
      const auto delta=pending_;
      const auto prior=committed_;
      lock.unlock();
      if(delta) {
        // Portable file could have been replaced by a newer save. Adopt a
        // monotonic maximum, plus only this distinct unsaved local interval.
        // Never sum entire imported totals or re-add a committed interval.
        const auto disk=Read(root_);
        if(!disk){ready_.store(false,std::memory_order_release);return;}
        const auto merged=Add(std::max(*disk,prior),delta);
        if(Write(root_,merged,disk)) {
          lock.lock();
          committed_=merged;pending_-=delta;
          save_error_.store(false,std::memory_order_release);
          elapsed_.store(Add(committed_,pending_),std::memory_order_release);
          lock.unlock();
        } else save_error_.store(true,std::memory_order_release);
      }
      if(ending){ready_.store(false,std::memory_order_release);return;}
    }
  }
  const std::filesystem::path root_;
  const std::chrono::milliseconds period_;
  mutable std::mutex mutex_;
  std::condition_variable wake_;
  Millis committed_=0,pending_=0;
  bool stop_=false;
  Counter counter_;
  std::atomic<bool> ready_{false},save_error_{false};
  std::atomic<Millis> elapsed_{0};
  std::thread worker_;
};
} // namespace heavy_weapon::playtime
