#ifndef LUNAR_CLIENT_QT_BORDERLESS_H
#define LUNAR_CLIENT_QT_BORDERLESS_H

#include <QSize>
#include <QtGlobal>

namespace Borderless {

QSize primaryMonitorPhysicalSize();

#ifdef Q_OS_WIN
// Runs in a short-lived detached helper invocation (`lunar-client-qt --apply-borderless <pid>`).
// Waits for the target Minecraft/LWJGL/GLFW window, strips WS_THICKFRAME/WS_CAPTION/frame ex-styles,
// disables Windows 11 rounded corners, and snaps the window to exact physical monitor bounds
// so DWM Independent Flip / MPO / Windows 11 Optimizations for Windowed Games & Game Mode engage.
int runWindowBorderlessHelper(qint64 targetPid);
#endif

} // namespace Borderless

#endif // LUNAR_CLIENT_QT_BORDERLESS_H
