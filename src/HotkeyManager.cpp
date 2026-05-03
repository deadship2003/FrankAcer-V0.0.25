#include "HotkeyManager.h"
#include <cctype>

HotkeyManager::HotkeyManager(QObject *parent) : QObject(parent) {
}

void HotkeyManager::bindMainKey(int key, Callback cb) {
    m_mainKeys[key] = cb;
}

void HotkeyManager::bindHackKey(int key, Callback cb) {
    m_hackKeys[key] = cb;
}

void HotkeyManager::setHackMode(bool enabled) {
    m_hackMode = enabled;
}

bool HotkeyManager::handleKeyPress(int key) {
    // Convert to uppercase for comparison
    int upperKey = key;
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        upperKey = std::toupper(key);
    }

    if (m_hackMode) {
        auto it = m_hackKeys.find(upperKey);
        if (it != m_hackKeys.end()) {
            it.value()();
            return true;
        }
        return false;
    } else {
        auto it = m_mainKeys.find(upperKey);
        if (it != m_mainKeys.end()) {
            it.value()();
            return true;
        }
        return false;
    }
}
