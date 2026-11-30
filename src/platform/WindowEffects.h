#pragma once

class QWidget;

// Background blur behind translucent windows. Uses KDE's KWindowSystem when
// Fylix is built with it (KDE Plasma on X11 and Wayland). Other compositors
// that blur windows (Hyprland, Wayfire, SwayFX, picom) do so from their own
// configuration and need nothing from the application.
namespace WindowEffects {

// True when Fylix was built with KWindowSystem support.
[[nodiscard]] bool blurCompiledIn();

// True when the running desktop honours blur requests from applications.
[[nodiscard]] bool blurSupported();

// Requests (or removes) blur behind the whole window. Safe to call at any
// time; does nothing when blur is unsupported or the window has no native
// handle yet.
void setBlurBehind(QWidget* window, bool enabled);

} // namespace WindowEffects
