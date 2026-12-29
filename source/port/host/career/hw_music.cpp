#include "hw_music.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <condition_variable>
#include <fstream>
#include <mutex>
#include <random>
#include <thread>

#include <SDL3/SDL.h>
#include <rex/string/text.h>

namespace heavy_weapon::music {
namespace {
namespace fs = std::filesystem;
constexpr std::uintmax_t kMaxWavBytes = 256 * 1024 * 1024;

struct Player {
  std::mutex mutex;
  std::condition_variable wake;
  std::thread thread;
  fs::path folder, choice_file;
  std::string choice, now;
  float volume = 0.6f;
  bool paused = false, stop = false, changed = false, skip = false;
};
Player& P() {
  static Player p;
  return p;
}

bool IsWav(const fs::directory_entry& e) {
  std::error_code ec;
  auto ext = rex::string::PathToUTF8(e.path().extension());
  for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
  return ext == ".wav" && e.is_regular_file(ec) && e.file_size(ec) <= kMaxWavBytes && !ec;
}

std::vector<fs::path> Tracks(const fs::path& folder, const std::string& choice) {
  std::vector<fs::path> tracks;
  if (choice.empty() || folder.empty()) return tracks;
  const bool one = choice.starts_with("track:"), all = choice == "*";
  const auto colon = choice.find(':');
  if (!all && colon == std::string::npos) return tracks;
  const auto name = all ? std::string() : choice.substr(colon + 1);
  const auto where = all || one ? folder : folder / "Playlists" / rex::string::to_path(name);
  std::error_code ec;
  for (fs::directory_iterator it(where, ec), end; !ec && it != end && tracks.size() < 500; it.increment(ec))
    if (IsWav(*it) && (!one || rex::string::PathToUTF8(it->path().filename()) == name)) tracks.push_back(it->path());
  std::sort(tracks.begin(), tracks.end());
  return tracks;
}

void Run() {
  auto& p = P();
  if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
  std::mt19937 random(std::random_device{}());
  std::vector<fs::path> tracks;
  std::size_t next = 0;
  SDL_AudioStream* stream = nullptr;
  Uint8* data = nullptr;
  const auto close = [&] {
    if (stream) SDL_DestroyAudioStream(stream);
    SDL_free(data);
    stream = nullptr;
    data = nullptr;
  };
  std::unique_lock lock(p.mutex);
  p.changed = true;
  while (!p.stop) {
    if (p.changed) {
      p.changed = false;
      close();
      tracks = Tracks(p.folder, p.choice);
      if (p.choice == "*" || p.choice.starts_with("mix:")) std::shuffle(tracks.begin(), tracks.end(), random);
      next = 0;
      p.now.clear();
    }
    if (p.skip || (stream && SDL_GetAudioStreamQueued(stream) == 0)) {
      p.skip = false;
      close();
    }
    if (!stream && !tracks.empty()) {
      const auto track = tracks[next++ % tracks.size()];
      lock.unlock();
      SDL_AudioSpec spec{};
      Uint32 size = 0;
      if (SDL_LoadWAV(rex::string::PathToUTF8(track).c_str(), &spec, &data, &size) && size) {
        stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (stream) {
          SDL_PutAudioStreamData(stream, data, int(size));
          SDL_FlushAudioStream(stream);
        }
      }
      lock.lock();
      if (stream)
        p.now = rex::string::PathToUTF8(track.stem());
      else {
        close();
        tracks.erase(std::find(tracks.begin(), tracks.end(), track));  // unreadable
      }
    }
    if (stream) {
      SDL_SetAudioStreamGain(stream, p.volume);
      if (p.paused)
        SDL_PauseAudioStreamDevice(stream);
      else
        SDL_ResumeAudioStreamDevice(stream);
    }
    p.wake.wait_for(lock, std::chrono::milliseconds(200));
  }
  close();
  SDL_QuitSubSystem(SDL_INIT_AUDIO);
}
void Wake() {
  P().wake.notify_all();
}
}  // namespace

void Start(const fs::path& folder, const fs::path& choice_file) {
  auto& p = P();
  Stop();
  p.folder = folder;
  p.choice_file = choice_file;
  std::error_code ec;
  fs::create_directories(folder / "Playlists", ec);
  std::ifstream in(choice_file);
  std::string choice;
  std::getline(in, choice);
  float volume = 0.6f;
  if (in >> volume) p.volume = std::clamp(volume, 0.f, 1.f);
  p.choice = choice;
  p.stop = false;
  p.thread = std::thread(Run);
}
void Stop() {
  auto& p = P();
  {
    std::lock_guard lock(p.mutex);
    p.stop = true;
  }
  Wake();
  if (p.thread.joinable()) p.thread.join();
}
namespace {
void Remember() {  // with the lock held
  std::ofstream(P().choice_file, std::ios::trunc) << P().choice << '\n' << P().volume << '\n';
}
}
std::string Choice() {
  std::lock_guard lock(P().mutex);
  return P().choice;
}
void Choose(const std::string& choice) {
  {
    std::lock_guard lock(P().mutex);
    P().choice = choice;
    P().changed = true;
    Remember();
  }
  Wake();
}
bool WantsStockMusicMuted() {
  std::lock_guard lock(P().mutex);
  return !Tracks(P().folder, P().choice).empty();
}
std::vector<std::string> Playlists() {
  std::vector<std::string> names;
  std::error_code ec;
  for (fs::directory_iterator it(P().folder / "Playlists", ec), end; !ec && it != end && names.size() < 64; it.increment(ec))
    if (it->is_directory(ec)) names.push_back(rex::string::PathToUTF8(it->path().filename()));
  std::sort(names.begin(), names.end());
  return names;
}
std::vector<std::string> TrackNames() {
  std::vector<std::string> names;
  std::error_code ec;
  for (fs::directory_iterator it(P().folder, ec), end; !ec && it != end && names.size() < 500; it.increment(ec))
    if (IsWav(*it)) names.push_back(rex::string::PathToUTF8(it->path().filename()));
  std::sort(names.begin(), names.end());
  return names;
}
std::string NowPlaying() {
  std::lock_guard lock(P().mutex);
  return P().now;
}
void Next() {
  {
    std::lock_guard lock(P().mutex);
    P().skip = true;
  }
  Wake();
}
float Volume() {
  std::lock_guard lock(P().mutex);
  return P().volume;
}
void SetVolume(float volume) {
  std::lock_guard lock(P().mutex);
  P().volume = std::clamp(volume, 0.f, 1.f);
  Remember();
}
void Pause(bool paused) {
  std::lock_guard lock(P().mutex);
  P().paused = paused;
}
}
