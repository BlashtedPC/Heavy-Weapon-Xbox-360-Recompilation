#pragma once
// Host-only title sign-in request routing. The request may have been queued
// while signed out, but the primary account can complete sign-in before its
// UI-thread consumer. Do not open a profile/Home Guide in that case or claim a
// different player's sign-in screen belongs to the title request.
namespace heavy_weapon::signin_request {
enum class Screen { Closed, SignIn, Other };
enum class Action { None, OpenPrimarySignIn, AttachPrimarySignIn };
constexpr Action Decide(bool primary_signed_in, Screen screen, bool closing,
                        bool primary_owner) noexcept {
  if (primary_signed_in || closing) return Action::None;
  if (screen == Screen::Closed) return Action::OpenPrimarySignIn;
  if (screen == Screen::SignIn && primary_owner) return Action::AttachPrimarySignIn;
  return Action::None;
}
static_assert(Decide(true, Screen::Closed, false, true) == Action::None);
static_assert(Decide(false, Screen::Closed, false, true) == Action::OpenPrimarySignIn);
static_assert(Decide(false, Screen::Closed, false, false) == Action::OpenPrimarySignIn);
static_assert(Decide(false, Screen::SignIn, false, true) == Action::AttachPrimarySignIn);
static_assert(Decide(false, Screen::SignIn, false, false) == Action::None);
static_assert(Decide(true, Screen::SignIn, false, true) == Action::None);
static_assert(Decide(false, Screen::SignIn, true, true) == Action::None);
static_assert(Decide(false, Screen::Other, false, true) == Action::None);
} // namespace heavy_weapon::signin_request
