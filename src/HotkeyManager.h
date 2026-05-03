#ifndef HOTKEY_MANAGER_H
#define HOTKEY_MANAGER_H

#include <QObject>
#include <QMap>
#include <functional>

// Hotkey constants matching FrankACER.cpp
namespace Hotkeys {
    constexpr int TEST_EXECUTE = Qt::Key_T;
    constexpr int HACK_MODE     = Qt::Key_H;
    constexpr int RELOAD        = Qt::Key_R;
    constexpr int LOG_FLUSH     = Qt::Key_F;
    constexpr int LOG_MODE      = Qt::Key_L;
    constexpr int THEME_CYCLE   = Qt::Key_U;
    constexpr int PROGRAM_INFO  = Qt::Key_N;
    constexpr int SAVE_CONFIG   = Qt::Key_S;
    constexpr int EXIT_APP      = Qt::Key_E;
    constexpr int SHOW_PLAN_TABLE= Qt::Key_G;

    // Hack mode commands
    constexpr int HACK_T = Qt::Key_T;
    constexpr int HACK_D = Qt::Key_D;
    constexpr int HACK_O = Qt::Key_O;
    constexpr int HACK_C = Qt::Key_C;
    constexpr int HACK_I = Qt::Key_I;
    constexpr int HACK_R = Qt::Key_R;
    constexpr int HACK_P = Qt::Key_P;
    constexpr int HACK_L = Qt::Key_L;
    constexpr int HACK_H = Qt::Key_H;
    constexpr int HACK_X = Qt::Key_X;
    constexpr int HACK_B = Qt::Key_B;
    constexpr int HACK_N = Qt::Key_N;  // V9: NTP time sync
    constexpr int HACK_M = Qt::Key_M;  // V10: Hack manual
    constexpr int HACK_J = Qt::Key_J;  // V0.0.5: VIM-style scroll down
    constexpr int HACK_K = Qt::Key_K;  // V0.0.5: VIM-style scroll up
}

class HotkeyManager : public QObject {
    Q_OBJECT
public:
    explicit HotkeyManager(QObject *parent = nullptr);

    using Callback = std::function<void()>;

    void bindMainKey(int key, Callback cb);
    void bindHackKey(int key, Callback cb);
    void setHackMode(bool enabled);
    bool isInHackMode() const { return m_hackMode; }

    // Call this from MainWindow's keyPressEvent
    bool handleKeyPress(int key);

signals:
    void hackModeEntered();
    void hackModeExited();

private:
    QMap<int, Callback> m_mainKeys;
    QMap<int, Callback> m_hackKeys;
    bool m_hackMode = false;
};

#endif
