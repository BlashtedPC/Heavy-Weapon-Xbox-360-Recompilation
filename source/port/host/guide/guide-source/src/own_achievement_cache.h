#pragma once
// Guide presentation cache only. Never calls native unlock or server report.
#include <cstdint>
#include <optional>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace rexglue_guide {
struct OwnAchievementKey {
  std::uintptr_t backend;
  std::uint64_t xuid, generation;
  std::string title, gamertag;
  bool operator==(const OwnAchievementKey&) const = default;
};
struct OwnAchievementRequest {
  OwnAchievementKey key;
  std::uint64_t serial;
};
class OwnAchievementCache {
 public:
  std::optional<OwnAchievementRequest> Observe(std::optional<OwnAchievementKey> key, double now) {
    if (key_ != key) {
      key_=std::move(key);
      ++serial_;
      pending_=false;
      retry_=now;
      ids_.clear();
      dates_.clear();
    }
    if (!key_ || now<retry_) return {};
    pending_=true;
    retry_=now+30.0;
    return OwnAchievementRequest{*key_,++serial_};
  }
  bool Complete(const OwnAchievementRequest& request,const std::optional<OwnAchievementKey>& current,
                bool ok,std::set<std::uint32_t> ids, std::map<uint32_t, int64_t> dates = {}) {
    if (!pending_ || key_!=request.key || serial_!=request.serial) return false;
    if (current!=request.key) {
      key_.reset(); pending_=false; ids_.clear(); dates_.clear(); return false;
    }
    pending_=false;
    if (ok) {
      ids.erase(0);
      ids_=std::move(ids);
      dates_=std::move(dates);
    }
    return true;
  }
  std::set<std::uint32_t> DisplayIds(const std::optional<OwnAchievementKey>& current) const {
    return current && key_==current ? ids_ : std::set<std::uint32_t>{};
  }
  int64_t DisplayUnlockTime(const std::optional<OwnAchievementKey>& current, uint32_t id) const {
    if (!current || key_ != current) return 0;
    const auto i = dates_.find(id);
    return i == dates_.end() ? 0 : i->second;
  }
 private:
  std::optional<OwnAchievementKey> key_;
  std::set<std::uint32_t> ids_;
  std::map<uint32_t, int64_t> dates_;
  std::uint64_t serial_=0;
  double retry_=0.0;
  bool pending_=false;
};
}
