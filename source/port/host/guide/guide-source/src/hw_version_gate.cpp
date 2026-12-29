#include "hw_version_gate.h"
#include "http.h"
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <string>
#include <windows.h>

namespace heavy_weapon::version_gate {
namespace {
std::wstring UpdateScript() {
  std::wstring value(32768, L'\0');
  const auto size = GetEnvironmentVariableW(L"HEAVY_WEAPON_UPDATE_SCRIPT", value.data(), DWORD(value.size()));
  value.resize(size < value.size() ? size : 0);
  return value;
}
}
Decision Check() {
  static std::mutex mutex;
  static std::chrono::steady_clock::time_point expires{};
  static Decision cached = Decision::kUnavailable;
  std::lock_guard lock(mutex);
  if (std::chrono::steady_clock::now() < expires) return cached;
  const char* mock = std::getenv("REXLIVELESS_MOCK");
  if (mock && std::string_view(mock) == "1") {
    cached = Decision::kAllow;  // the mock server never asks GitHub
  } else {
    try {
      // The release service receives no account token or player data.
      const auto response = rexglue_guide::http::Request({"api.github.com", 443, true}, "GET",
          "/repos/BlashtedPC/Heavy-Weapon-Xbox-360-Recompilation/releases/latest", "", "", "application/json", 2500);
      cached = Evaluate(response.status, response.body);
    } catch (...) {
      cached = Decision::kUnavailable;
    }
  }
  expires = std::chrono::steady_clock::now() +
            (cached == Decision::kUnavailable ? std::chrono::seconds(15) : std::chrono::seconds(180));
  return cached;
}
bool CanUpdate() { return !UpdateScript().empty() && Check() == Decision::kUpdate; }
bool StartUpdate() {
  const auto script = UpdateScript();
  wchar_t system[MAX_PATH]{};
  const auto size = GetSystemDirectoryW(system, MAX_PATH);
  if (script.empty() || !size || size >= MAX_PATH) return false;
  const auto shell = std::wstring(system) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
  std::wstring command = L"\"" + shell + L"\" -NoProfile -ExecutionPolicy Bypass -File \"" + script +
                         L"\" -WaitPid " + std::to_wstring(GetCurrentProcessId());
  STARTUPINFOW startup{sizeof(startup)};
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(shell.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, nullptr,
                      &startup, &process)) return false;
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
}
}
