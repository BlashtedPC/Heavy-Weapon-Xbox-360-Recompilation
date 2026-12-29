#pragma once
#include "hw_obs_state.h"
#include <memory>

namespace heavy_weapon::streamer_obs {
inline constexpr unsigned kOverlayPort=19464;
inline constexpr const char* kOverlayURL="http://127.0.0.1:19464/";
class BrowserSource {
 public:
    explicit BrowserSource(State& state);
    ~BrowserSource();
    BrowserSource(const BrowserSource&)=delete;
    BrowserSource& operator=(const BrowserSource&)=delete;
    bool Start();
    void Stop();
    bool Listening() const;
 private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
