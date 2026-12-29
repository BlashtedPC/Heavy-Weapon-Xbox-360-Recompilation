#pragma once
// Local, bounded Heavy Weapon encounter history. Only the current RexLiveless account
// can read its history; the caller supplies a peer from the current session.
#include <algorithm>
#include <charconv>
#include <chrono>
#include <utility>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace heavy_weapon::recent_players {
struct Encounter {
  uint64_t xuid = 0;
  int64_t seen = 0;
  std::string tag;
};

inline bool IsOnlineXuid(uint64_t id) { return (id >> 48) == 0x0009; }
inline bool ValidTag(std::string_view tag) {
  return !tag.empty() && tag.size() <= 15 &&
      std::none_of(tag.begin(), tag.end(), [](unsigned char c) { return c < 32 || c == 127; });
}

class History {
 public:
  static constexpr size_t kLimit = 50;

  void SetRoot(const std::filesystem::path& root) {
    std::lock_guard lock(mutex_);
    root_ = root.empty() ? std::filesystem::path{} : root / "RecentPlayers";
    account_ = 0;
    entries_.clear();
    dirty_ = false;
  }

  void Observe(uint64_t account, uint64_t peer, std::string_view tag, int64_t seen) {
    if (!IsOnlineXuid(account) || !IsOnlineXuid(peer) || account == peer || !ValidTag(tag) || seen <= 0)
      return;
    std::lock_guard lock(mutex_);
    if (root_.empty()) return;
    Load(account);
    const auto current = std::find_if(entries_.begin(), entries_.end(),
                                      [&](const Encounter& e) { return e.xuid == peer; });
    if (current != entries_.end() && current->seen > seen) return;
    if (current != entries_.end()) entries_.erase(current);
    const auto position = std::lower_bound(entries_.begin(), entries_.end(), seen,
        [](const Encounter& item, int64_t time) { return item.seen > time; });
    entries_.insert(position, {peer, seen, std::string(tag)});
    if (entries_.size() > kLimit) entries_.resize(kLimit);
    dirty_ = !Save();
  }

  std::vector<Encounter> List(uint64_t account) {
    if (!IsOnlineXuid(account)) return {};
    std::lock_guard lock(mutex_);
    if (root_.empty()) return {};
    Load(account);
    return entries_;
  }

 private:
  template <typename T>
  static bool Number(std::string_view s, T& out) {
    const auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), out);
    return error == std::errc() && end == s.data() + s.size();
  }

  std::filesystem::path File() const { return root_ / (std::to_string(account_) + ".tsv"); }

  void Load(uint64_t account) {
    if (account == account_) return;
    if (dirty_) Save();
    account_ = account;
    dirty_ = false;
    entries_.clear();
    std::ifstream in(File(), std::ios::binary);
    std::string line;
    for (size_t n = 0; n < kLimit && std::getline(in, line); ++n) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.size() > 64) continue;
      const auto a = line.find('\t');
      if (a == std::string::npos) continue;
      const auto b = line.find('\t', a + 1);
      if (b == std::string::npos) continue;
      const std::string_view s(line);
      Encounter e;
      if (!Number(s.substr(0, a), e.xuid) || !IsOnlineXuid(e.xuid) || e.xuid == account ||
          !Number(s.substr(a + 1, b - a - 1), e.seen) || e.seen <= 0 ||
          !ValidTag(s.substr(b + 1)) ||
          std::any_of(entries_.begin(), entries_.end(),
                      [&](const Encounter& old) { return old.xuid == e.xuid; })) continue;
      e.tag = s.substr(b + 1);
      entries_.push_back(std::move(e));
    }
    std::stable_sort(entries_.begin(), entries_.end(),
        [](const Encounter& a, const Encounter& b) { return a.seen > b.seen; });
  }

  bool Save() const {
    std::error_code ec;
    std::filesystem::create_directories(root_, ec);
    if (ec) return false;
    auto temp = File();
    temp += ".tmp";
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    for (const auto& e : entries_) out << e.xuid << '\t' << e.seen << '\t' << e.tag << '\n';
    out.close();
    if (!out) return false;
    std::filesystem::rename(temp, File(), ec);
    return !ec;
  }

  std::mutex mutex_;
  std::filesystem::path root_;
  uint64_t account_ = 0;
  bool dirty_ = false;
  std::vector<Encounter> entries_;
};

// Suppress continuous pings, but count a peer seen again after a disconnect.
inline bool ObservePresence(std::pair<std::string, std::chrono::steady_clock::time_point>& previous,
                            std::string_view tag, std::chrono::steady_clock::time_point now) {
  if (!previous.first.empty() && now < previous.second) return false;
  const bool encounter = previous.first != tag || now - previous.second >= std::chrono::seconds(8);
  if (encounter) previous.first.assign(tag);
  previous.second = now;
  return encounter;
}

inline History& Store() {
  static History store;
  return store;
}
}  // namespace heavy_weapon::recent_players