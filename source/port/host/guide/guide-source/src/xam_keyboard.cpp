// XamShowKeyboardUI: the title's text entry on the Guide's on-screen keyboard
// (keyboard.h), in place of the rexglue runtime's text box.

#include <algorithm>
#include <array>
#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include <rex/logging/log_category.h>
#include <rex/kernel/object/notification_broadcaster.h>
#include <rex/kernel/thread_registry.h>
#include <rex/kernel/types/io.h>
#include <rex/ppc/recompiled_code.h>

#include "guest.h"
#include "keyboard.h"

namespace {

using namespace rexglue_guide::guest;
using namespace rex::kernel;

// VKBD_LATIN_PASSWORD: show * for each character.
constexpr uint32_t kPasswordFlag = 0x00000080;
// XN_SYS_UI: system UI is showing (1) or gone (0).
constexpr uint32_t kNotifySystemUi = 0x00000009;

// Guest strings are big-endian UTF-16, zero-terminated.
std::u16string ReadString(uint32_t address) {
  std::u16string s;
  if (!address) return s;
  const auto memory = rex::kernel::detail::GetProcessView();
  if (!memory) return s;
  for (size_t i = 0; i < 4096; ++i) {
    const uint64_t offset = uint64_t(address) + i * 2;
    if (offset > UINT32_MAX) break;
    const auto c = memory->TryLoad<uint16_t>(uint32_t(offset));
    if (!c || *c == 0) break;
    s.push_back(char16_t(*c));
  }
  return s;
}

bool WriteString(uint32_t address, uint32_t capacity, const std::u16string& s) {
  const auto memory = rex::kernel::detail::GetProcessView();
  if (!memory || !address || !capacity) return false;
  size_t n = std::min<size_t>(s.size(), capacity - 1);
  if (n && n < s.size() && s[n - 1] >= 0xD800 && s[n - 1] <= 0xDBFF) --n;
  if (uint64_t(address) + uint64_t(n) * 2 + 1 > UINT32_MAX) return false;
  for (size_t i = 0; i < n; ++i) {
    if (!memory->TryStore<uint16_t>(uint32_t(address + i * 2), uint16_t(s[i]))) return false;
  }
  return memory->TryStore<uint16_t>(uint32_t(address + n * 2), 0);
}

void NotifyKeyboardUi(bool open) {
  if (auto* title = REX_RUNTIME(); title && title->IsRunning()) {
    title->GetNotificationBroadcaster().BroadcastNotification(kNotifySystemUi, open ? 1 : 0);
  }
}

}  // namespace

// XamShowKeyboardUI(user, flags, default_text, title, description, buffer,
// buffer_length, overlapped). Done or cancelled, it succeeds; cancelled has
// the extended error ERROR_CANCELLED and leaves the buffer alone, as the
// runtime's does.
extern "C" REX_FUNC(__imp__XamShowKeyboardUI) {
  const uint32_t flags = ctx.r4.u32;
  const uint32_t buffer = ctx.r8.u32;
  const uint32_t buffer_length = ctx.r9.u32;
  const uint32_t overlapped = ctx.r10.u32;
  if (!buffer_length || !REX_GUEST_PTR((std::array<uint8_t, 2>), buffer))
    return Return(ctx, X_ERROR_INVALID_PARAMETER);
  auto* dispatcher = REX_INTERFACE(IOverlappedDispatcher);
  if (overlapped) {
    if (!REX_GUEST_PTR(XOVERLAPPED, overlapped)) return Return(ctx, X_ERROR_INVALID_PARAMETER);
    if (!dispatcher) return CallOriginal("__imp__XamShowKeyboardUI", ctx, base);
  }

  auto answer = std::make_shared<std::promise<std::optional<std::string>>>();
  std::shared_future<std::optional<std::string>> result = answer->get_future().share();
  rexglue_guide::KeyboardRequest request;
  request.text = rexglue_guide::Utf16ToUtf8(ReadString(ctx.r5.u32));
  request.title = rexglue_guide::Utf16ToUtf8(ReadString(ctx.r6.u32));
  request.description = rexglue_guide::Utf16ToUtf8(ReadString(ctx.r7.u32));
  request.masked = (flags & kPasswordFlag) != 0;
  request.max_length = buffer_length - 1;
  request.done = [answer](std::optional<std::string> text) { answer->set_value(std::move(text)); };
  // Without the Guide (not installed), the runtime's own.
  if (!rexglue_guide::ShowTitleKeyboard(std::move(request))) {
    return CallOriginal("__imp__XamShowKeyboardUI", ctx, base);
  }
  REXLOG_INFO("Rexglue Guide: XamShowKeyboardUI (flags {:08X}, up to {} characters)", flags, buffer_length - 1);

  auto run = [buffer, buffer_length, result]() -> CompletionOptions {
    const std::optional<std::string> text = result.get();
    if (!text) {
      return {.result = X_ERROR_SUCCESS, .extended_error = X_ERROR_CANCELLED, .length = 0};
    }
    const bool written = WriteString(buffer, buffer_length, rexglue_guide::Utf8ToUtf16(*text));
    return {.result = written ? X_ERROR_SUCCESS : X_ERROR_INVALID_PARAMETER, .length = 0};
  };
  // System UI up while it's shown; gone a little after, for titles that only
  // start listening once the overlapped completes.
  auto pre = [] { NotifyKeyboardUi(true); };
  auto post = [] {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    NotifyKeyboardUi(false);
  };
  if (overlapped) {
    dispatcher->CompleteDeferred(overlapped, std::move(run), std::move(pre), std::move(post));
    return Return(ctx, X_ERROR_IO_PENDING);
  }
  pre();
  const auto completion = run();
  post();
  Return(ctx, completion.result);
}
