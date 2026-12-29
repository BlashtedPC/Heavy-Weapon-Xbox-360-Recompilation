#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <string_view>
#include <utility>
#include <vector>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>

namespace rexglue_guide::sign_in_friends {

struct Identity {
  uint64_t xuid = 0;
  uint64_t generation = 0;
  bool operator==(const Identity&) const = default;
  explicit operator bool() const { return xuid != 0; }
};

struct Guard {
  const void* backend = nullptr;
  Identity identity;
  std::vector<uint64_t> message_ids;
};

struct MailGroup {
  std::string sender;
  std::vector<uint64_t> message_ids;
};

class Sequence {
 public:
  using Clock = std::chrono::steady_clock;
  static constexpr auto kRosterGrace = std::chrono::seconds(4);
  // Observe exactly the first successfully committed, identity-matched roster.
  template <typename Friends>
  void Observe(const void* backend, Identity current, uint64_t response_xuid,
               bool actual_roster, const Friends& friends) {
    if (!backend || !current || !actual_roster || current.xuid != response_xuid) return;
    std::lock_guard lock(mutex_);
    auto& state = states_[backend];
    if (state.observed == current) return;
    std::set<uint64_t> online;
    for (const auto& entry : friends) {
      const auto peer = entry.profile.xuid;
      if (entry.online && peer && peer != current.xuid) online.insert(peer);
    }
    state.observed = current;
    state.online = online.size();
  }

  void Arm(const void* backend, Identity current) {
    if (!backend || !current) return;
    std::lock_guard lock(mutex_);
    auto& state = states_[backend];
    if (state.armed == current) return;
    state.armed = current;
    state.consumed = false;
  }

  std::optional<size_t> Take(const void* backend, Identity current, bool connected) {
    if (!backend || !current || !connected) return std::nullopt;
    std::lock_guard lock(mutex_);
    const auto found = states_.find(backend);
    if (found == states_.end()) return std::nullopt;
    auto& state = found->second;
    if (state.armed != current || state.observed != current || state.consumed) return std::nullopt;
    state.consumed = true;  // An empty first roster is consumed, not retried later.
    return state.online ? std::optional(state.online) : std::nullopt;
  }

  void ConfigureMail(const void* backend, std::filesystem::path file, std::string realm) {
    std::lock_guard lock(mutex_);
    auto& receipt = receipts_[backend];
    receipt.file = std::move(file);
    receipt.realm = std::move(realm);
    std::error_code error;
    const auto size = std::filesystem::file_size(receipt.file, error);
    if (error || !size || size > 128 * 1024) return;
    std::ifstream input(receipt.file, std::ios::binary);
    int version = 0;
    if (!(input >> version) || version != 1) return;
    Entry entry;
    while (receipt.shown.size() < kReceiptLimit &&
           input >> std::quoted(entry.realm) >> entry.viewer >> entry.id) {
      if (!entry.realm.empty() && entry.realm.size() <= 256 && entry.viewer && entry.id)
        receipt.shown.push_back(entry);
    }
  }

  template <typename Messages>
  void ObserveMail(const void* backend, Identity current, uint64_t response_xuid,
                   bool actual_messages, const Messages& messages, Clock::time_point now = Clock::now()) {
    if (!backend || !current || !actual_messages || current.xuid != response_xuid) return;
    std::lock_guard lock(mutex_);
    auto& state = states_[backend];
    if (state.mail_observed == current && state.mail_taken) return;
    if (state.mail_observed != current) {
      state.mail_observed = current;
      state.mail_taken = false;
      state.inbox_at = now;
    }
    state.mail.clear();
    // Until this initial batch is released, keep the latest authoritative
    // unread snapshot. A live arrival during roster grace is not lost.
    std::map<std::string, MailGroup> grouped;
    const auto dedupe = receipts_.find(backend);
    std::set<uint64_t> used;
    for (const auto& message : messages) {
      if (message.sent || !message.unread || !message.id || !ValidSender(message.with) ||
          !used.insert(message.id).second ||
          (dedupe != receipts_.end() && WasShown(dedupe->second, current.xuid, message.id))) continue;
      std::string key = message.with;
      for (char& ch : key) if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
      auto& group = grouped[key];
      if (group.sender.empty()) group.sender = message.with;
      group.message_ids.push_back(message.id);
    }
    for (auto& [key, group] : grouped) {
      std::ranges::sort(group.message_ids, std::greater<>{});
      state.mail.push_back(std::move(group));
    }
    std::ranges::sort(state.mail, [](const auto& a, const auto& b) {
      return a.message_ids.front() > b.message_ids.front();
    });
  }

  bool HasMailBaseline(const void* backend, Identity current) {
    if (!backend || !current) return false;
    std::lock_guard lock(mutex_);
    const auto found = states_.find(backend);
    return found != states_.end() && found->second.armed == current &&
           found->second.mail_observed == current && found->second.mail_taken;
  }

  std::vector<MailGroup> TakeMail(const void* backend, Identity current, bool connected,
                                     Clock::time_point now = Clock::now()) {
    if (!backend || !current || !connected) return {};
    std::lock_guard lock(mutex_);
    const auto found = states_.find(backend);
    if (found == states_.end()) return {};
    auto& state = found->second;
    if (state.armed != current || state.mail_observed != current || state.mail_taken) return {};
    // Give a real roster priority over mail, including an explicit zero.
    // Some providers omit friends entirely. After a short grace, skip the
    // unavailable count (without asserting zero) so valid mail still shows.
    if (!state.consumed) {
      if (state.observed == current || now - state.inbox_at < kRosterGrace) return {};
      state.consumed = true;
    }
    state.mail_taken = true;
    return std::exchange(state.mail, {});
  }

  bool CanQueueMail(Guard owner, uint64_t id) {
    if (!owner.backend || !owner.identity || !id) return false;
    std::lock_guard lock(mutex_);
    const auto found = receipts_.find(owner.backend);
    if (found != receipts_.end() && WasShown(found->second, owner.identity.xuid, id)) return false;
    for (const auto& [key, guard] : queued_) {
      if (guard.backend == owner.backend && guard.identity == owner.identity &&
          std::ranges::find(guard.message_ids, id) != guard.message_ids.end()) return false;
    }
    return true;
  }

  // Acknowledges the popup locally only. No mark-read API is called.
  void MailShown(const Guard& owner) {
    if (!owner.backend || !owner.identity || owner.message_ids.empty()) return;
    std::lock_guard lock(mutex_);
    const auto found = receipts_.find(owner.backend);
    if (found == receipts_.end()) return;
    auto& receipt = found->second;
    bool changed = false;
    for (uint64_t id : owner.message_ids) {
      if (!id || WasShown(receipt, owner.identity.xuid, id)) continue;
      receipt.shown.insert(receipt.shown.begin(), {receipt.realm, owner.identity.xuid, id});
      if (receipt.shown.size() > kReceiptLimit) receipt.shown.resize(kReceiptLimit);
      changed = true;
    }
    if (!changed || receipt.file.empty()) return;
    std::error_code error;
    std::filesystem::create_directories(receipt.file.parent_path(), error);
    if (error) return;
    auto temp = receipt.file;
    temp += ".tmp";
    {
      std::ofstream output(temp, std::ios::binary | std::ios::trunc);
      output << "1\n";
      for (const auto& entry : receipt.shown)
        output << std::quoted(entry.realm) << ' ' << entry.viewer << ' ' << entry.id << '\n';
      if (!output.flush()) return;
    }
    std::filesystem::rename(temp, receipt.file, error);
  }

  void Forget(const void* backend) {
    std::lock_guard lock(mutex_);
    states_.erase(backend);
    receipts_.erase(backend);
  }

  void MarkQueued(const void* toast, Guard owner) {
    std::lock_guard lock(mutex_);
    queued_[toast] = owner;
  }

  std::optional<Guard> Queued(const void* toast) {
    std::lock_guard lock(mutex_);
    const auto found = queued_.find(toast);
    return found != queued_.end() ? std::optional(found->second) : std::nullopt;
  }

  void Unqueue(const void* toast) {
    std::lock_guard lock(mutex_);
    queued_.erase(toast);
  }

 private:
  static constexpr size_t kReceiptLimit = 1024;

  struct Entry {
    std::string realm;
    uint64_t viewer = 0;
    uint64_t id = 0;
  };

  struct Receipts {
    std::filesystem::path file;
    std::string realm;
    std::vector<Entry> shown;
  };

  static bool WasShown(const Receipts& receipt, uint64_t viewer, uint64_t id) {
    return std::ranges::any_of(receipt.shown, [&](const auto& entry) {
      return entry.viewer == viewer && entry.id == id && entry.realm == receipt.realm;
    });
  }

  static bool ValidSender(std::string_view name) {
    if (name.empty() || name.size() > 31) return false;
    return std::ranges::all_of(name, [](char ch) {
      return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
             (ch >= '0' && ch <= '9') || ch == ' ';
    }) && name.find_first_not_of(' ') != std::string_view::npos;
  }

  struct State {
    Identity observed;
    Identity mail_observed;
    Identity armed;
    Clock::time_point inbox_at{};
    size_t online = 0;
    bool consumed = false;
    bool mail_taken = false;
    std::vector<MailGroup> mail;
  };

  std::mutex mutex_;
  std::map<const void*, State> states_;
  std::map<const void*, Receipts> receipts_;
  std::map<const void*, Guard> queued_;
};

inline Sequence& Shared() {
  // The sidecar does not change Backend, Toast or GuideDialog layout. The
  // Android release can keep its unchanged cached native object files.
  static Sequence sequence;
  return sequence;
}

inline bool SameSender(std::string_view left, std::string_view right) {
  const auto lower = [](char ch) { return (ch >= 'A' && ch <= 'Z') ? char(ch - 'A' + 'a') : ch; };
  return std::ranges::equal(left, right, [&](char a, char b) { return lower(a) == lower(b); });
}

inline std::string OnlineLabel(size_t online) {
  return std::to_string(online) + (online == 1 ? " friend online" : " friends online");
}

}  // namespace rexglue_guide::sign_in_friends

