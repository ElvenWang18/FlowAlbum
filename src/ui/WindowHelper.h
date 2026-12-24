#pragma once

#include <QObject>
#include <QWindow>

namespace ui {

// Platform window helper providing true OS-level click-through (Win32 WS_EX_TRANSPARENT | WS_EX_LAYERED)
// for the floating desktop lyrics window.
class WindowHelper : public QObject {
    Q_OBJECT

public:
    explicit WindowHelper(QObject* parent = nullptr);

    Q_INVOKABLE void setClickThrough(QWindow* window, bool enabled);
};

} // namespace ui
