#include "NtpSyncerPluginImpl.h"
#include "VersionInfo.h"
#include <QThread>
#include <QDir>
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#include <ws2tcpip.h>
#include <winhttp.h>
#pragma comment(lib, "ntdll.lib")
#endif

static constexpr qint64 NTP_EPOCH_OFFSET = 2208988800LL;

// ============================================================================
// Constructor / Destructor
// ============================================================================
NtpSyncerPluginImpl::NtpSyncerPluginImpl(QObject *parent) : NtpPluginInterface(parent) {
    m_servers = availableServers();
}

NtpSyncerPluginImpl::~NtpSyncerPluginImpl() {
    cancelSync();
}

// ============================================================================
// V0.0.3: Protocol detection
// ============================================================================
bool NtpSyncerPluginImpl::isHttpUrl(const QString& url) {
    QString lower = url.toLower().trimmed();
    if (lower.startsWith("http://") || lower.startsWith("https://")) return true;
    // Auto-detect: if the URL contains a dot and is not a known NTP hostname,
    // treat it as an HTTP URL. This supports bare hostnames like "gz-arts.com".
    if (lower.contains('.') && !lower.contains("ntp")) return true;
    return false;
}

bool NtpSyncerPluginImpl::isNtpUrl(const QString& url) {
    return !isHttpUrl(url);
}

// ============================================================================
// Server management — Guangzhou-optimized default server list
// ============================================================================
QStringList NtpSyncerPluginImpl::availableServers() const {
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

QStringList NtpSyncerPluginImpl::currentServers() const {
    return m_servers;
}

void NtpSyncerPluginImpl::setServers(const QStringList& servers) {
    m_servers = servers;
}

// ============================================================================
// NTP Protocol implementation
// ============================================================================
void NtpSyncerPluginImpl::NtpPacket::initClientRequest() {
    memset(this, 0, sizeof(NtpPacket));
    li_vn_mode = 0x1B;  // LI=0, VN=3, Mode=3 (client)
    stratum = 0;
    poll = 4;
    precision = -6;
}

double NtpSyncerPluginImpl::ntpToMs(uint32_t sec, uint32_t frac) {
    double seconds = static_cast<double>(sec) + static_cast<double>(frac) / 4294967296.0;
    return seconds * 1000.0;
}

void NtpSyncerPluginImpl::systemToNtp(uint32_t& sec, uint32_t& frac) {
#ifdef Q_OS_WIN
    SYSTEMTIME st;
    GetSystemTime(&st);
    FILETIME ft;
    SystemTimeToFileTime(&st, &ft);
    qint64 ft100ns = (static_cast<qint64>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    constexpr qint64 EPOCH_DIFF = 116444736000000000LL;
    qint64 unixMs = (ft100ns - EPOCH_DIFF) / 10000;
    double ntpSec = static_cast<double>(unixMs) / 1000.0 + static_cast<double>(NTP_EPOCH_OFFSET);
    sec = static_cast<uint32_t>(ntpSec);
    frac = static_cast<uint32_t>((ntpSec - sec) * 4294967296.0);
#endif
}

void NtpSyncerPluginImpl::systemTimePreciseToNtp(uint32_t& sec, uint32_t& frac) {
#ifdef Q_OS_WIN
    FILETIME ft;
    GetSystemTimePreciseAsFileTime(&ft);
    qint64 ft100ns = (static_cast<qint64>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    constexpr qint64 EPOCH_DIFF = 116444736000000000LL;
    qint64 unixMs = (ft100ns - EPOCH_DIFF) / 10000;
    double ntpSec = static_cast<double>(unixMs) / 1000.0 + static_cast<double>(NTP_EPOCH_OFFSET);
    sec = static_cast<uint32_t>(ntpSec);
    frac = static_cast<uint32_t>((ntpSec - sec) * 4294967296.0);
#endif
}

NtpRoundResult NtpSyncerPluginImpl::ntpMeasureOnce(const QString& server) {
    NtpRoundResult result;

#ifdef Q_OS_WIN
    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) {
        result.errorString = "socket() failed";
        return result;
    }

    DWORD timeout = 200;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));

    struct addrinfo hints = {}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    int rc = getaddrinfo(server.toLocal8Bit().constData(), "123", &hints, &res);
    if (rc != 0 || !res) {
        result.errorString = QString("DNS resolve failed: %1").arg(server);
        closesocket(sock);
        return result;
    }

    // Build request packet
    NtpPacket packet;
    packet.initClientRequest();

    // Record T1 using high-precision system time -> NTP format
    uint32_t t1Sec, t1Frac;
    systemTimePreciseToNtp(t1Sec, t1Frac);

    // Convert to NETWORK byte order (big-endian) before sending
    packet.originateTimestampSec = htonl(t1Sec);
    packet.originateTimestampFrac = htonl(t1Frac);

    sockaddr_in* addr = reinterpret_cast<sockaddr_in*>(res->ai_addr);
    int sent = sendto(sock, reinterpret_cast<const char*>(&packet), sizeof(packet), 0,
                      reinterpret_cast<sockaddr*>(addr), sizeof(sockaddr_in));
    freeaddrinfo(res);

    if (sent != sizeof(packet)) {
        result.errorString = "sendto() failed";
        closesocket(sock);
        return result;
    }

    // Receive response
    NtpPacket response;
    sockaddr_in fromAddr;
    int fromLen = sizeof(fromAddr);
    int recvLen = recvfrom(sock, reinterpret_cast<char*>(&response), sizeof(response), 0,
                           reinterpret_cast<sockaddr*>(&fromAddr), &fromLen);
    closesocket(sock);

    if (recvLen < static_cast<int>(sizeof(NtpPacket))) {
        result.errorString = "recvfrom() failed or incomplete packet";
        return result;
    }

    // Record T4 using same high-precision system time -> NTP format
    uint32_t t4Sec, t4Frac;
    systemTimePreciseToNtp(t4Sec, t4Frac);

    // Convert server timestamps from NETWORK byte order to HOST byte order
    uint32_t t2Sec = ntohl(response.receiveTimestampSec);
    uint32_t t2Frac = ntohl(response.receiveTimestampFrac);
    uint32_t t3Sec = ntohl(response.transmitTimestampSec);
    uint32_t t3Frac = ntohl(response.transmitTimestampFrac);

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

    // Standard NTP offset calculation — all timestamps in same clock domain
    double t1Ms = ntpToMs(t1Sec, t1Frac);
    double t2Ms = ntpToMs(t2Sec, t2Frac);
    double t3Ms = ntpToMs(t3Sec, t3Frac);
    double t4Ms = ntpToMs(t4Sec, t4Frac);

    // V0.0.7.17: θ = [(T1−T2) + (T4−T3)] / 2 (RFC 5905 标准方向)
    //   θ > 0: 本地时钟快于服务器 (local leading)
    //   θ < 0: 本地时钟慢于服务器 (server leading)
    double offset = ((t1Ms - t2Ms) + (t4Ms - t3Ms)) / 2.0;
    // delta = (T4 - T1) - (T3 - T2)
    double rtt = (t4Ms - t1Ms) - (t3Ms - t2Ms);

    // Sanity checks: reject clearly bogus measurements
    if (qAbs(offset) > 5000.0) {
        result.errorString = QString("Offset sanity fail: %1ms (|offset|>5000ms)").arg(offset, 0, 'f', 1);
        return result;
    }
    if (rtt < 0.0 || rtt > 2000.0) {
        result.errorString = QString("RTT sanity fail: %1ms (expect 0~2000ms)").arg(rtt, 0, 'f', 1);
        return result;
    }

    result.roundTripMs = rtt;
    result.offsetMs = offset;
    result.passed = (qAbs(result.offsetMs) < m_targetAccuracyMs);

#else
    result.errorString = "NTP sync not supported on non-Windows";
#endif

    return result;
}

// ============================================================================
// V0.0.3: HTTP Date header measurement — measures system time offset via HTTP
// Uses WinHTTP to send HEAD request, parses Date header, compares with local time
// ============================================================================
NtpRoundResult NtpSyncerPluginImpl::httpMeasureOnce(const QString& url) {
    NtpRoundResult result;

#ifdef Q_OS_WIN
    QUrl qurl(url.trimmed());
    if (!qurl.isValid() || qurl.host().isEmpty()) {
        result.errorString = QString("Invalid URL: %1").arg(url);
        return result;
    }

    QString host = qurl.host();
    QString path = qurl.path(QUrl::FullyEncoded);
    if (path.isEmpty()) path = "/";
    if (qurl.hasQuery()) path += "?" + qurl.query(QUrl::FullyEncoded);
    bool https = qurl.scheme().toLower() == "https";
    int port = qurl.port(https ? 443 : 80);

    // Open WinHTTP session
    HINTERNET hSession = WinHttpOpen(
        reinterpret_cast<LPCWSTR>(QStringLiteral(FRANKACER_USER_AGENT).utf16()),
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        result.errorString = "WinHttpOpen failed";
        return result;
    }

    // Set timeouts (connect=3s, receive=5s)
    DWORD connectTimeout = 3000;
    DWORD receiveTimeout = 5000;
    WinHttpSetOption(hSession, WINHTTP_OPTION_CONNECT_TIMEOUT, &connectTimeout, sizeof(connectTimeout));
    WinHttpSetOption(hSession, WINHTTP_OPTION_RECEIVE_TIMEOUT, &receiveTimeout, sizeof(receiveTimeout));

    HINTERNET hConnect = WinHttpConnect(
        hSession,
        reinterpret_cast<LPCWSTR>(host.utf16()),
        static_cast<INTERNET_PORT>(port), 0);
    if (!hConnect) {
        result.errorString = QString("WinHttpConnect failed: %1").arg(host);
        WinHttpCloseHandle(hSession);
        return result;
    }

    DWORD flags = https ? WINHTTP_FLAG_SECURE : 0;

    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect, L"HEAD",
        reinterpret_cast<LPCWSTR>(path.utf16()),
        nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        result.errorString = QString("WinHttpOpenRequest failed: error %1")
            .arg(GetLastError());
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    // Ignore SSL certificate errors for HTTPS (must use WinHttpSetOption, NOT dwFlags)
    if (https) {
        DWORD securityFlags = SECURITY_FLAG_IGNORE_UNKNOWN_CA |
                              SECURITY_FLAG_IGNORE_CERT_DATE_INVALID |
                              SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                              SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
        WinHttpSetOption(hRequest, WINHTTP_OPTION_SECURITY_FLAGS,
                         &securityFlags, sizeof(securityFlags));
    }

    // Record T1 — local time before sending request
    FILETIME ft1;
    GetSystemTimePreciseAsFileTime(&ft1);

    // Send HEAD request
    BOOL sent = WinHttpSendRequest(hRequest,
        WINHTTP_NO_ADDITIONAL_HEADERS, 0,
        WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (!sent) {
        result.errorString = "WinHttpSendRequest failed";
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    // Receive response
    if (!WinHttpReceiveResponse(hRequest, nullptr)) {
        result.errorString = "WinHttpReceiveResponse failed";
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    // Record T2 — local time after receiving response
    FILETIME ft2;
    GetSystemTimePreciseAsFileTime(&ft2);

    // Query Date header size
    DWORD headerSize = 0;
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_DATE,
        WINHTTP_HEADER_NAME_BY_INDEX, nullptr,
        &headerSize, WINHTTP_NO_HEADER_INDEX);

    if (headerSize == 0) {
        result.errorString = "No Date header in response";
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    // Allocate and query Date header
    QVector<wchar_t> dateBuffer(headerSize / sizeof(wchar_t) + 2);
    if (!WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_DATE,
        WINHTTP_HEADER_NAME_BY_INDEX, dateBuffer.data(),
        &headerSize, WINHTTP_NO_HEADER_INDEX)) {
        result.errorString = "Failed to read Date header";
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    // Parse HTTP Date header using InternetTimeToSystemTime
    SYSTEMTIME serverTime;
    if (!InternetTimeToSystemTime(dateBuffer.data(), &serverTime, 0)) {
        result.errorString = QString("Failed to parse Date: %1").arg(QString::fromWCharArray(dateBuffer.data()));
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    // Convert server time to FILETIME
    FILETIME ftServer;
    SystemTimeToFileTime(&serverTime, &ftServer);

    // Calculate local time estimate at response moment: (T1 + T2) / 2
    auto fileTimeTo100ns = [](const FILETIME& ft) -> qint64 {
        return (static_cast<qint64>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    };

    qint64 t1_100ns = fileTimeTo100ns(ft1);
    qint64 t2_100ns = fileTimeTo100ns(ft2);
    qint64 server_100ns = fileTimeTo100ns(ftServer);

    qint64 localEstimate_100ns = t1_100ns + (t2_100ns - t1_100ns) / 2;

    // V0.0.7.17: θ = (T1+T4)/2 − T3 (HTTP标准，方向与NTP一致)
    //   θ > 0: 本地时钟快于服务器 (local leading)
    //   θ < 0: 本地时钟慢于服务器 (server leading)
    qint64 offset_100ns = localEstimate_100ns - server_100ns;
    double offsetMs = static_cast<double>(offset_100ns) / 10000.0;

    // RTT in ms
    qint64 rtt_100ns = t2_100ns - t1_100ns;
    double rttMs = static_cast<double>(rtt_100ns) / 10000.0;

    // Sanity checks
    if (qAbs(offsetMs) > 60000.0) {
        result.errorString = QString("Offset sanity fail: %1ms (|offset|>60s)").arg(offsetMs, 0, 'f', 1);
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    result.roundTripMs = rttMs;
    result.offsetMs = offsetMs;
    result.passed = (qAbs(result.offsetMs) < m_targetAccuracyMs);

    // Cleanup
    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

#else
    result.errorString = "HTTP measurement not supported on non-Windows";
#endif

    return result;
}

// ============================================================================
// V10: Median filter — eliminates outliers from multiple samples
// ============================================================================
double NtpSyncerPluginImpl::applyMedianFilter(const QVector<double>& offsets) {
    if (offsets.isEmpty()) return 0.0;
    if (offsets.size() == 1) return offsets[0];

    QVector<double> sorted = offsets;
    std::sort(sorted.begin(), sorted.end());
    return sorted[sorted.size() / 2];
}

// ============================================================================
// V0.0.3: Sync loop — measurement-only, continuous until cancelled
// Supports both NTP and HTTP measurement protocols
// ============================================================================
void NtpSyncerPluginImpl::syncLoopInternal(const QString& server, bool useHttp) {
#ifdef Q_OS_WIN
    if (!useHttp) {
        // NTP mode needs Winsock
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            NtpSyncSummaryData summary;
            summary.server = server;
            summary.errorString = "WSAStartup failed";
            emit syncFinished(summary);
            return;
        }
    }
#endif

    double bestOffset = 999999.0;
    int totalRounds = 0;

    // V10.1: EMA smoothing across rounds for stable convergence
    double emaOffset = 0.0;
    bool emaInitialized = false;
    constexpr double EMA_ALPHA = 0.3;  // 0=smooth/slow, 1=noisy/fast

    while (!m_cancelled.load()) {
        // V10: Median filtering — take multiple samples (NTP mode only)
        QVector<double> sampleOffsets;
        QVector<double> sampleRtts;
        bool allOk = true;

        if (useHttp) {
            // V0.0.3: HTTP mode — single sample per round (HTTP HEAD is slower)
            NtpRoundResult sample = httpMeasureOnce(server);
            totalRounds++;

            if (sample.errorString.isEmpty()) {
                sampleOffsets.append(sample.offsetMs);
                sampleRtts.append(sample.roundTripMs);
            } else {
                allOk = false;
                sample.roundNumber = totalRounds;
                emit roundComplete(sample);
                QThread::msleep(500);
            }
        } else {
            // NTP mode — multiple samples for median filtering
            for (int s = 0; s < m_medianSampleCount && !m_cancelled.load(); ++s) {
                NtpRoundResult sample = ntpMeasureOnce(server);
                if (sample.errorString.isEmpty()) {
                    sampleOffsets.append(sample.offsetMs);
                    sampleRtts.append(sample.roundTripMs);
                } else {
                    allOk = false;
                    sample.roundNumber = totalRounds + 1;
                    emit roundComplete(sample);
                    QThread::msleep(100);
                }
            }
            totalRounds++;
        }

        if (!allOk || sampleOffsets.isEmpty()) {
            QThread::msleep(200);
            continue;
        }

        // Apply median filter
        double medianOffset = applyMedianFilter(sampleOffsets);
        double medianRtt = applyMedianFilter(sampleRtts);

        // V10.1: EMA cross-round smoothing
        if (!emaInitialized) {
            emaOffset = medianOffset;
            emaInitialized = true;
        } else {
            emaOffset = EMA_ALPHA * medianOffset + (1.0 - EMA_ALPHA) * emaOffset;
        }

        NtpRoundResult result;
        result.roundNumber = totalRounds;
        result.offsetMs = medianOffset;
        result.roundTripMs = medianRtt;
        result.passed = (qAbs(emaOffset) < m_targetAccuracyMs);

        m_lastOffsetMs.store(medianOffset);
        m_lastRttMs.store(medianRtt);

        if (qAbs(medianOffset) < qAbs(bestOffset)) {
            bestOffset = medianOffset;
        }

        emit roundComplete(result);

        // V0.0.3: Continuous measurement — loop until user cancels
        QThread::msleep(useHttp ? 500 : 200);
    }

    if (m_cancelled.load()) {
        NtpSyncSummaryData summary;
        summary.server = server;
        summary.totalRounds = totalRounds;
        summary.bestOffsetMs = bestOffset;
        summary.finalOffsetMs = m_lastOffsetMs.load();
        summary.errorString = "Stopped by user";
        emit syncFinished(summary);
    }

#ifdef Q_OS_WIN
    if (!useHttp) {
        WSACleanup();
    }
#endif
    m_syncing.store(false);
}

// ============================================================================
// Public sync API — runs sync loop on worker thread
// ============================================================================
void NtpSyncerPluginImpl::startSync(int serverIndex) {
    if (m_syncing.load()) return;
    if (serverIndex < 0 || serverIndex >= m_servers.size()) return;

    QString server = m_servers[serverIndex];
    bool useHttp = isHttpUrl(server);
    // V0.0.3: Auto-prepend https:// for bare HTTP domains
    if (useHttp && !server.toLower().startsWith("http://") && !server.toLower().startsWith("https://")) {
        server = "https://" + server;
    }

    m_syncing.store(true);
    m_cancelled.store(false);

    m_syncThread = QThread::create([this, server, useHttp]() {
        syncLoopInternal(server, useHttp);
    });
    m_syncThread->setObjectName("NtpSync");
    connect(m_syncThread, &QThread::finished, m_syncThread, &QThread::deleteLater);
    m_syncThread->start();
}

// V0.0.3: Start sync with arbitrary URL (NTP or HTTP)
void NtpSyncerPluginImpl::startSyncWithUrl(const QString& url) {
    if (m_syncing.load()) return;
    if (url.trimmed().isEmpty()) return;

    QString server = url.trimmed();
    bool useHttp = isHttpUrl(server);
    // V0.0.3: Auto-prepend https:// for bare HTTP domains (e.g. "gz-arts.com")
    if (useHttp && !server.toLower().startsWith("http://") && !server.toLower().startsWith("https://")) {
        server = "https://" + server;
    }

    m_syncing.store(true);
    m_cancelled.store(false);

    m_syncThread = QThread::create([this, server, useHttp]() {
        syncLoopInternal(server, useHttp);
    });
    m_syncThread->setObjectName("NtpSync");
    connect(m_syncThread, &QThread::finished, m_syncThread, &QThread::deleteLater);
    m_syncThread->start();
}

void NtpSyncerPluginImpl::cancelSync() {
    m_cancelled.store(true);
    if (m_syncThread && m_syncThread->isRunning()) {
        // V0.0.7.13: 等待10秒（覆盖 HTTP 模式最坏情况: connect 3s + receive 5s + 安全余量）
        // 旧方案 wait(3000) 不足以覆盖 8s 网络超时，导致 DLL unload 时线程仍在执行
        m_syncThread->wait(10000);
        // 保底: 若线程仍未退出（极端情况），强制终止
        // terminate() 仅在退出清理路径中使用，正常运行不会触发
        if (m_syncThread->isRunning()) {
            m_syncThread->terminate();
            m_syncThread->wait(1000);
        }
    }
    m_syncing.store(false);
    m_syncThread = nullptr;
}

bool NtpSyncerPluginImpl::isSyncing() const {
    return m_syncing.load();
}
