#pragma once
// The clock follows the 12/24-hour setting of the operating system.
#include <cstdio>
#include <ctime>
#include <string>
#if defined(_WIN32)
#include <windows.h>
#elif defined(__ANDROID__)
#include <jni.h>
#include <SDL3/SDL_system.h>
#else
#include <SDL3/SDL_time.h>
#endif

namespace uno {

inline bool Uses24HourClock() {
#if defined(_WIN32)
  DWORD mode = 0;
  return GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_ITIME | LOCALE_RETURN_NUMBER,
                         reinterpret_cast<wchar_t*>(&mode), sizeof(mode) / sizeof(wchar_t)) && mode != 0;
#elif defined(__ANDROID__)
  auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
  if (!env) return false;
  auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
  if (!activity) return false;
  bool result = false;
  if (jclass format = env->FindClass("android/text/format/DateFormat")) {
    if (jmethodID is24 = env->GetStaticMethodID(format, "is24HourFormat", "(Landroid/content/Context;)Z"))
      result = env->CallStaticBooleanMethod(format, is24, activity) == JNI_TRUE;
    env->DeleteLocalRef(format);
  }
  if (env->ExceptionCheck()) env->ExceptionClear();
  env->DeleteLocalRef(activity);
  return result;
#else
  SDL_TimeFormat format = SDL_TIME_FORMAT_24HR;
  SDL_GetDateTimeLocalePreferences(nullptr, &format);
  return format == SDL_TIME_FORMAT_24HR;
#endif
}

inline std::string ClockText(std::time_t now = std::time(nullptr)) {
  std::tm local{};
#if defined(_WIN32)
  if (localtime_s(&local, &now) != 0) return {};
#else
  if (!localtime_r(&now, &local)) return {};
#endif
  char buffer[16];
  if (Uses24HourClock())
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d", local.tm_hour, local.tm_min);
  else
    std::snprintf(buffer, sizeof(buffer), "%d:%02d %s", (local.tm_hour + 11) % 12 + 1, local.tm_min,
                  local.tm_hour < 12 ? "AM" : "PM");
  return buffer;
}

}  // namespace uno
