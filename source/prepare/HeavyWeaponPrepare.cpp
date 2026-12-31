// heavy_weapon_prepare.exe: RecompLauncher's entry to the setup and play scripts.
//   setup: --game=PATH --out=DIR [--accept-vs-license]
//   play:  --play --out=DIR
#include <windows.h>

#include <cstdio>
#include <string>

int wmain(int argc, wchar_t** argv) {
  std::wstring game, output;
  bool play = false, accept_vs_license = false;
  for (int i = 1; i < argc; ++i) {
    const std::wstring arg = argv[i];
    if (arg.rfind(L"--game=", 0) == 0) game = arg.substr(7);
    else if (arg.rfind(L"--out=", 0) == 0) output = arg.substr(6);
    else if (arg == L"--play") play = true;
    else if (arg == L"--accept-vs-license") accept_vs_license = true;
    else {
      fwprintf(stderr, L"Unknown option: %ls\n", arg.c_str());
      return 2;
    }
  }
  if (output.empty() || (!play && game.empty())) {
    fputs("Use --game=PATH --out=DIR, or --play --out=DIR.\n", stderr);
    return 2;
  }
  if (game.find(L'"') != std::wstring::npos || output.find(L'"') != std::wstring::npos) {
    fputs("A path may not contain quotes.\n", stderr);
    return 2;
  }

  std::wstring folder(32768, L'\0');
  folder.resize(GetModuleFileNameW(nullptr, folder.data(), DWORD(folder.size())));
  folder.resize(folder.find_last_of(L'\\') + 1);
  std::wstring system(MAX_PATH, L'\0');
  system.resize(GetSystemDirectoryW(system.data(), MAX_PATH));
  const std::wstring shell = system + L"\\WindowsPowerShell\\v1.0\\powershell.exe";

  auto trimmed = [](std::wstring value) {
    while (!value.empty() && value.back() == L'\\') value.pop_back();
    return value;
  };
  std::wstring command = L"\"" + shell + L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"" + folder +
                         L"tools\\" + (play ? L"Play.ps1" : L"Setup.ps1") + L"\" -InstallRoot \"" + trimmed(output) + L"\"";
  command += play ? std::wstring(L" -Wait") : L" -Game \"" + trimmed(game) + L"\"";
  if (!play && accept_vs_license) command += L" -AcceptVsLicense";

  // Nothing to read while the game runs, so no window stays open for it.
  if (play) FreeConsole();
  STARTUPINFOW startup{sizeof(startup)};
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(shell.c_str(), command.data(), nullptr, nullptr, TRUE, play ? CREATE_NO_WINDOW : 0, nullptr,
                      nullptr, &startup, &process)) {
    fputs("PowerShell could not be started.\n", stderr);
    return 1;
  }
  WaitForSingleObject(process.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(process.hProcess, &code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  if (play && code != 0)
    MessageBoxW(nullptr, L"Heavy Weapon could not start. Run setup again, and check the logs folder if it keeps happening.",
                L"Heavy Weapon", MB_ICONERROR);
  return int(code);
}
