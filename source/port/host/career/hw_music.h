#pragma once
// Custom music: the player's own WAV files in place of the game's tracks.
#include <filesystem>
#include <string>
#include <vector>

namespace heavy_weapon::music {
// `folder` holds the WAV files and Playlists/<name>/ folders; the choice is remembered in `choice_file`.
void Start(const std::filesystem::path& folder, const std::filesystem::path& choice_file);
void Stop();
// "" = off, "*" = shuffle every track, "track:NAME" repeats one, "list:NAME" plays a
// playlist in order, "mix:NAME" shuffles it.
std::string Choice();
void Choose(const std::string& choice);
bool WantsStockMusicMuted();  // the saved choice plays something
std::vector<std::string> Playlists();
std::vector<std::string> TrackNames();  // in the Music folder itself
std::string NowPlaying();
void Next();
float Volume();
void SetVolume(float volume);
void Pause(bool paused);
}
