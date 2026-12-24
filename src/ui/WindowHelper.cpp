#include "WindowHelper.h"

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace ui {

WindowHelper::WindowHelper(QObject* parent)
    : QObject(parent) {}

void WindowHelper::setClickThrough(QWindow* window, bool enabled) {
    if (!window) {
        return;
    }
#ifdef Q_OS_WIN
    const WId wid = window->winId();
    if (!wid) {
        return;
    }
    auto* hwnd = reinterpret_cast<HWND>(wid);
    LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (enabled) {
        exStyle |= (WS_EX_LAYERED | WS_EX_TRANSPARENT);
    } else {
        exStyle &= ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT);
    }
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
#else
    Q_UNUSED(enabled);
#endif
}

} // namespace ui
