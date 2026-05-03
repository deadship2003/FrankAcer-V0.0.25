#include "NtpSyncer.h"
#include <QDateTime>
#include <QNetworkDatagram>
#include <QUdpSocket>
#include <QHostInfo>
#include <QEventLoop>
#include <QThread>
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX  // V0.0.16-fix: 防止Windows.h定义min/max宏污染std::min/std::max
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <sys/time.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <netdb.h>
#endif

// NTP epoch offset: 1900-01-01 to 1970-01-01 in seconds
static constexpr qint64 NTP_EPOCH_OFFSET = 2208988800LL;

NtpSyncer::NtpSyncer(QObject *parent) : QObject(parent) {
    m_servers = defaultServers();
}

QStringList NtpSyncer::defaultServers() {
    // V0.0.5: 从 JSON 配置文件运行时读取 NTP 地址列表
    QStringList servers;
    QString jsonPath = QCoreApplication::applicationDirPath() + "/plugins/ntp_syncer_plugin.json";
    QFile jsonFile(jsonPath);
    if (jsonFile.exists() && jsonFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QJsonDocument doc = QJsonDocument::fromJson(jsonFile.readAll());
        jsonFile.close();
        if (doc.isObject()) {
            QJsonObject root = doc.object();
            // JSON structure: { "Keys": { "MetaData": { "settings": { "default_servers": [...] } } } }
            QJsonObject settingsObj = root["settings"].toObject();
            if (settingsObj.isEmpty() && root.contains("Keys")) {
                QJsonObject keys = root["Keys"].toObject();
                if (keys.contains("MetaData")) {
                    QJsonObject meta = keys["MetaData"].toObject();
                    settingsObj = meta["settings"].toObject();
                }
            }
            if (settingsObj.contains("default_servers") && settingsObj["default_servers"].isArray()) {
                QJsonArray arr = settingsObj["default_servers"].toArray();
                for (const auto& val : arr) {
                    QString s = val.toString().trimmed();
                    if (!s.isEmpty()) servers.append(s);
                }
            }
        }
    }
    // V0.0.5: 不设硬编码 fallback，NTP 地址仅由 JSON 统一管理
    return servers;
}

QStringList NtpSyncer::currentServers() const {
    return m_servers;
}

void NtpSyncer::setServers(const QStringList& servers) {
    m_servers = servers;
}

void NtpSyncer::cancel() {
    m_cancelled.store(true);
}

#ifdef Q_OS_WIN

void NtpSyncer::NtpPacket::initClientRequest() {
    memset(this, 0, sizeof(NtpPacket));
    // LI = 0, VN = 3 (NTPv3), Mode = 3 (client) → 0b00_011_011 = 0x1B
    li_vn_mode = 0x1B;
    stratum = 0;
    poll = 4;
    precision = -6;
}

double NtpSyncer::ntpToMs(uint32_t sec, uint32_t frac) {
    double seconds = static_cast<double>(sec) + static_cast<double>(frac) / 4294967296.0;
    return seconds * 1000.0;
}

void NtpSyncer::systemToNtp(uint32_t& sec, uint32_t& frac) {
    // Get current system time
    SYSTEMTIME st;
    GetSystemTime(&st);

    // Convert to Unix timestamp
    FILETIME ft;
    SystemTimeToFileTime(&st, &ft);
    // FILETIME is 100-nanosecond intervals since 1601-01-01
    qint64 ft100ns = (static_cast<qint64>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    // 1601-01-01 to 1970-01-01 offset in 100ns
    constexpr qint64 EPOCH_DIFF = 116444736000000000LL;
    qint64 unixMs = (ft100ns - EPOCH_DIFF) / 10000;

    // Convert to NTP timestamp (seconds since 1900-01-01)
    double ntpSec = static_cast<double>(unixMs) / 1000.0 + static_cast<double>(NTP_EPOCH_OFFSET);
    sec = static_cast<uint32_t>(ntpSec);
    frac = static_cast<uint32_t>((ntpSec - sec) * 4294967296.0);
}

NtpSyncResult NtpSyncer::syncOnce(const QString& server) {
    NtpSyncResult result;
    result.roundNumber = 0;

    // Create UDP socket
    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) {
        result.errorString = "socket() failed";
        return result;
    }

    // Set receive timeout (200ms — fast sync interval)
    DWORD timeout = 200;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));

    // Resolve server address
    struct addrinfo hints = {}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    QString portStr = "123";
    int rc = getaddrinfo(server.toLocal8Bit().constData(), portStr.toLocal8Bit().constData(), &hints, &res);
    if (rc != 0 || !res) {
        result.errorString = QString("DNS resolve failed: %1").arg(server);
        closesocket(sock);
        return result;
    }

    // Build NTP request packet
    NtpPacket packet;
    packet.initClientRequest();

    // Record T1 (originate timestamp) using QPC for high precision
    LARGE_INTEGER freq, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t1);

    // Set originate timestamp in NTP packet
    systemToNtp(packet.originateTimestampSec, packet.originateTimestampFrac);

    // Send NTP request
    sockaddr_in* addr = reinterpret_cast<sockaddr_in*>(res->ai_addr);
    int sent = sendto(sock, reinterpret_cast<const char*>(&packet), sizeof(packet), 0,
                      reinterpret_cast<sockaddr*>(addr), sizeof(sockaddr_in));
    freeaddrinfo(res);

    if (sent != sizeof(packet)) {
        result.errorString = "sendto() failed";
        closesocket(sock);
        return result;
    }

    // Receive NTP response
    NtpPacket response;
    sockaddr_in fromAddr;
    int fromLen = sizeof(fromAddr);
    int recvLen = recvfrom(sock, reinterpret_cast<char*>(&response), sizeof(response), 0,
                           reinterpret_cast<sockaddr*>(&fromAddr), &fromLen);

    // Record T4 (destination timestamp)
    LARGE_INTEGER t4;
    QueryPerformanceCounter(&t4);

    closesocket(sock);

    if (recvLen < static_cast<int>(sizeof(NtpPacket))) {
        result.errorString = "recvfrom() failed or incomplete packet";
        return result;
    }

    // Extract timestamps from response (NTP epoch → milliseconds)
    double t1Ms = ntpToMs(response.originateTimestampSec, response.originateTimestampFrac);
    double t2Ms = ntpToMs(response.receiveTimestampSec, response.receiveTimestampFrac);
    double t3Ms = ntpToMs(response.transmitTimestampSec, response.transmitTimestampFrac);

    // T4 from QPC (convert to ms since some epoch — we only need differences)
    double t4QpcMs = static_cast<double>(t4.QuadPart) / static_cast<double>(freq.QuadPart) * 1000.0;
    double t1QpcMs = static_cast<double>(t1.QuadPart) / static_cast<double>(freq.QuadPart) * 1000.0;

    // ========================================================================
    // Offset 计算统一标准定义 (V0.0.7.17)
    // ========================================================================
    // 通用定义:
    //   T1 = 本地发送请求时间戳 (本地时钟)
    //   T4 = 本地接收响应时间戳 (本地时钟)
    //   θ (Offset) = 本地时钟 − 服务器时钟
    //   RTT = T4 − T1 (网络往返时间)
    // 符号语义:
    //   θ > 0 (+) → 本地时钟快于服务器 (local leading)
    //   θ < 0 (−) → 本地时钟慢于服务器 (server leading)
    //
    // NTP 模式 (完整4时间戳, RFC 5905):
    //   T2 = 服务器接收请求时间戳 (服务器时钟)
    //   T3 = 服务器发送响应时间戳 (服务器时钟)
    //   θ = [(T1−T2) + (T4−T3)] / 2
    //   RTT = (T4−T1) − (T3−T2)
    //
    // HTTP 模式 (仅3时间戳, 无T2):
    //   T3 = 服务器响应头 Date 字段 (服务器发送时间)
    //   θ = (T1+T4)/2 − T3
    //
    // 两套公式符号方向完全一致，没有任何反转！
    // ========================================================================

    // Calculate round-trip delay and offset using NTP algorithm
    // RTT = (T4 - T1) - (T3 - T2)
    // θ = [(T1 - T2) + (T4 - T3)] / 2
    // For maximum accuracy, we compute T4-T1 using QPC (local high-precision clock)
    // and T3-T2 using NTP server timestamps.
    // T1 NTP timestamp is echo'd back by server, so we can use it for offset.
    // T4 is estimated as T1_ntp + (T4_qpc - T1_qpc) in NTP time units.
    // This gives: θ = ((T1-T2) + (T1 + elapsed_qpc - T3)) / 2
    //                = ((T1-T2) + (T4_ntp_est - T3)) / 2
    double t4MinusT1_qpc = t4QpcMs - t1QpcMs;
    double t3MinusT2_ntp = t3Ms - t2Ms;

    result.roundTripMs = t4MinusT1_qpc - t3MinusT2_ntp;
    // T4 in NTP-scale: T1_ntp + local_elapsed (since both sampled at same instant)
    double t4NtpEstimated = t1Ms + t4MinusT1_qpc;
    // V0.0.7.17: θ = [(T1−T2) + (T4−T3)] / 2 (RFC 5905 标准方向)
    result.offsetMs = ((t1Ms - t2Ms) + (t4NtpEstimated - t3Ms)) / 2.0;
    result.passed = (qAbs(result.offsetMs) < m_targetAccuracyMs);

    return result;
}

// V0.0.3: applySystemTimeCorrection removed — measurement-only mode, no system time adjustment

NtpSyncSummary NtpSyncer::syncLoop(const QString& server) {
    NtpSyncSummary summary;
    summary.server = server;
    m_syncing.store(true);
    m_cancelled.store(false);

#ifdef Q_OS_WIN
    // Initialize Winsock once for the entire sync loop
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        summary.errorString = "WSAStartup failed";
        m_syncing.store(false);
        return summary;
    }
#endif

    int consecutivePass = 0;
    double bestOffset = 999999.0;

    while (!m_cancelled.load()) {
        NtpSyncResult result = syncOnce(server);
        result.roundNumber = summary.totalRounds + 1;
        summary.totalRounds++;

        if (!result.errorString.isEmpty()) {
            // Network error — log but don't count against consecutive
            emit roundComplete(result);
            QThread::msleep(200); // Brief pause before retry
            continue;
        }

        // V0.0.3: Measurement-only — no system time correction

        // Track best offset
        if (qAbs(result.offsetMs) < qAbs(bestOffset)) {
            bestOffset = result.offsetMs;
        }

        if (result.passed) {
            consecutivePass++;
        } else {
            consecutivePass = 0;
        }

        summary.consecutivePass = consecutivePass;
        summary.finalOffsetMs = result.offsetMs;
        summary.bestOffsetMs = bestOffset;

        emit roundComplete(result);

        // V0.0.3: Continuous measurement mode — no completion check
        // Loop continues until cancelled by user

        // Brief pause between rounds (200ms)
        QThread::msleep(200);
    }

    if (m_cancelled.load()) {
        summary.errorString = "Stopped by user";
    }

#ifdef Q_OS_WIN
    WSACleanup();
#endif
    m_syncing.store(false);
    return summary;
}

#else // Non-Windows stub

NtpSyncResult NtpSyncer::syncOnce(const QString& server) {
    NtpSyncResult result;
    result.errorString = "NTP sync not supported on non-Windows";
    return result;
}

NtpSyncSummary NtpSyncer::syncLoop(const QString& server) {
    NtpSyncSummary summary;
    summary.server = server;
    summary.errorString = "NTP sync not supported on non-Windows";
    return summary;
}

#endif // Q_OS_WIN
