#include "WindowEffects.h"

#include <QRegion>
#include <QWidget>
#include <QWindow>

#ifdef FYLIX_HAVE_KWINDOWSYSTEM
#include <KWindowEffects>
#endif

namespace WindowEffects {

bool blurCompiledIn() {
#ifdef FYLIX_HAVE_KWINDOWSYSTEM
    return true;
#else
    return false;
#endif
}

bool blurSupported() {
#ifdef FYLIX_HAVE_KWINDOWSYSTEM
    return KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind);
#else
    return false;
#endif
}

void setBlurBehind(QWidget* window, bool enabled) {
#ifdef FYLIX_HAVE_KWINDOWSYSTEM
    if (window == nullptr || window->windowHandle() == nullptr || !blurSupported()) {
        return;
    }
    // An empty region means "the whole window".
    KWindowEffects::enableBlurBehind(window->windowHandle(), enabled, QRegion());
#else
    Q_UNUSED(window)
    Q_UNUSED(enabled)
#endif
}

} // namespace WindowEffects
