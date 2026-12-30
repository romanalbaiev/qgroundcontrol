#include "RtspLink.h"

#include "QGCLoggingCategory.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QTcpSocket>
#include <QtNetwork/QUdpSocket>

QGC_LOGGING_CATEGORY(RtspLinkLog, "BigEye.RtspLink")

namespace {
// VLC's own agent string. This camera was seen answering VLC and dropping our build, and the
// agent was one of the few differences between the two SETUP requests.
constexpr const char *kUserAgent = "LibVLC/3.0.20 (LIVE555 Streaming Media v2016.11.28)";
constexpr int kRtspPort = 554;
constexpr int kConnectTimeoutMs = 6000;
constexpr int kStepTimeoutMs = 6000;
constexpr int kKeepAliveMs = 20000;
// How long to watch our own socket for the first packets before handing the port over.
constexpr int kFirstPacketWaitMs = 2500;
// The RTP port to ask for. Even, with RTCP on the odd one above it, as the protocol wants.
constexpr quint16 kFirstRtpPort = 5600;
constexpr quint16 kLastRtpPort = 5698;
} // namespace

RtspLink::RtspLink(QObject *parent)
    : QObject(parent)
{
    _keepAlive.setInterval(kKeepAliveMs);
    _timeout.setSingleShot(true);
    (void) connect(&_keepAlive, &QTimer::timeout, this, &RtspLink::_onKeepAlive);
    (void) connect(&_timeout, &QTimer::timeout, this, &RtspLink::_onTimeout);
}

RtspLink::~RtspLink()
{
    stop();
}

void RtspLink::start(const QString &url)
{
    stop();

    const QUrl parsed(url);
    if (!parsed.isValid() || parsed.host().isEmpty()) {
        _fail(tr("Негодяща адреса потоку: %1").arg(url));
        return;
    }

    // No trailing slash on the base. Proved on the camera (30.12.2026): OPTIONS and DESCRIBE
    // answer either way, but SETUP against "stream=0/" is dropped, while "stream=0" plays
    // (2918 packets). The track from the SDP's control field keeps its own form.
    QString clean = url;
    while (clean.endsWith(QLatin1Char('/'))) {
        clean.chop(1);
    }

    _url = clean;
    _baseUri = clean.toUtf8();
    _trackUri.clear();
    _session.clear();
    _pending.clear();
    _cseq = 1;
    _caps.clear();

    if (!_bindLocalPorts()) {
        _fail(tr("Немає вільної пари портів для відео"));
        return;
    }

    _error.clear();
    emit errorChanged();
    _setState(Connecting);

    _socket = new QTcpSocket(this);
    (void) connect(_socket, &QTcpSocket::connected, this, &RtspLink::_onConnected);
    (void) connect(_socket, &QTcpSocket::readyRead, this, &RtspLink::_onReadyRead);
    (void) connect(_socket, &QAbstractSocket::errorOccurred, this, &RtspLink::_onSocketError);

    const quint16 port = parsed.port(kRtspPort) <= 0 ? kRtspPort : quint16(parsed.port(kRtspPort));
    _timeout.start(kConnectTimeoutMs);
    _socket->connectToHost(parsed.host(), port);

    qCDebug(RtspLinkLog) << "connecting to" << parsed.host() << port << "rtp port" << _rtpPort;
}

void RtspLink::stop()
{
    _keepAlive.stop();
    _timeout.stop();

    if (_socket) {
        if ((_socket->state() == QAbstractSocket::ConnectedState) && !_session.isEmpty()) {
            // Tell the camera we are done. Some of these servers hold a session open until
            // told otherwise and then refuse new ones, so this matters.
            _send("TEARDOWN", _baseUri, QByteArray());
            _socket->waitForBytesWritten(300);
        }
        _socket->disconnect(this);
        _socket->abort();
        _socket->deleteLater();
        _socket = nullptr;
    }

    _releaseLocalPorts();
    _session.clear();
    _pending.clear();
    _step = NoStep;

    if (_state != Failed) {
        _setState(Idle);
    }
}

bool RtspLink::_bindLocalPorts()
{
    _releaseLocalPorts();

    for (quint16 port = kFirstRtpPort; port <= kLastRtpPort; port += 2) {
        auto *rtp = new QUdpSocket(this);
        auto *rtcp = new QUdpSocket(this);
        if (rtp->bind(QHostAddress::AnyIPv4, port) && rtcp->bind(QHostAddress::AnyIPv4, port + 1)) {
            _rtpProbe = rtp;
            _rtcpProbe = rtcp;
            _rtpPort = port;
            return true;
        }
        rtp->deleteLater();
        rtcp->deleteLater();
    }
    return false;
}

void RtspLink::_releaseLocalPorts()
{
    if (_rtpProbe) {
        _rtpProbe->close();
        _rtpProbe->deleteLater();
        _rtpProbe = nullptr;
    }
    if (_rtcpProbe) {
        _rtcpProbe->close();
        _rtcpProbe->deleteLater();
        _rtcpProbe = nullptr;
    }
}

void RtspLink::_onConnected()
{
    _setState(Negotiating);
    _timeout.start(kStepTimeoutMs);
    _step = OptionsSent;
    _send("OPTIONS", _baseUri, QByteArray());
}

void RtspLink::_send(const QByteArray &method, const QByteArray &uri, const QByteArray &extraHeaders)
{
    if (!_socket || (_socket->state() != QAbstractSocket::ConnectedState)) {
        return;
    }

    QByteArray request;
    request += method + " " + uri + " RTSP/1.0\r\n";
    request += "CSeq: " + QByteArray::number(_cseq++) + "\r\n";
    request += QByteArray("User-Agent: ") + kUserAgent + "\r\n";
    // Session goes only where the protocol asks for it, never in SETUP: putting it there is
    // exactly what the newer rtspsrc does and what this camera refuses.
    if (!_session.isEmpty() && (method != "SETUP") && (method != "OPTIONS")
        && (method != "DESCRIBE")) {
        request += "Session: " + _session + "\r\n";
    }
    request += extraHeaders;
    request += "\r\n";

    qCDebug(RtspLinkLog) << ">>" << method << uri;
    (void) _socket->write(request);
}

void RtspLink::_onReadyRead()
{
    if (!_socket) {
        return;
    }
    _pending += _socket->readAll();

    // One response at a time: headers to the blank line, then as much body as Content-Length
    // asks for.
    forever {
        const int headerEnd = _pending.indexOf("\r\n\r\n");
        if (headerEnd < 0) {
            return;
        }
        const QByteArray head = _pending.left(headerEnd);
        const int bodyStart = headerEnd + 4;

        int contentLength = 0;
        const QByteArray lengthValue = _header(head, "content-length");
        if (!lengthValue.isEmpty()) {
            contentLength = lengthValue.toInt();
        }
        if (_pending.size() < bodyStart + contentLength) {
            return;                 // the body is still arriving
        }

        const QByteArray body = _pending.mid(bodyStart, contentLength);
        _pending.remove(0, bodyStart + contentLength);

        const int firstLineEnd = head.indexOf("\r\n");
        const QByteArray statusLine = (firstLineEnd < 0) ? head : head.left(firstLineEnd);
        const QList<QByteArray> parts = statusLine.split(' ');
        const int code = (parts.size() > 1) ? parts.at(1).toInt() : 0;

        qCDebug(RtspLinkLog) << "<<" << statusLine;
        _handleResponse(code, head, body);
    }
}

QByteArray RtspLink::_header(const QByteArray &headers, const QByteArray &name)
{
    const QList<QByteArray> lines = headers.split('\n');
    for (const QByteArray &line : lines) {
        const int colon = line.indexOf(':');
        if (colon <= 0) {
            continue;
        }
        if (line.left(colon).trimmed().toLower() == name) {
            return line.mid(colon + 1).trimmed();
        }
    }
    return QByteArray();
}

void RtspLink::_parseSdp(const QByteArray &sdp)
{
    // m=video <port> RTP/AVP <payload type>
    static const QRegularExpression media(QStringLiteral("^m=video\\s+\\d+\\s+\\S+\\s+(\\d+)"),
                                          QRegularExpression::MultilineOption);
    const QRegularExpressionMatch mediaMatch = media.match(QString::fromLatin1(sdp));
    if (mediaMatch.hasMatch()) {
        _payloadType = mediaMatch.captured(1).toInt();
    }

    // a=rtpmap:<payload type> <encoding>/<clock>
    static const QRegularExpression rtpmap(QStringLiteral("^a=rtpmap:(\\d+)\\s+([A-Za-z0-9-]+)"),
                                           QRegularExpression::MultilineOption);
    QRegularExpressionMatchIterator it = rtpmap.globalMatch(QString::fromLatin1(sdp));
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        if (match.captured(1).toInt() == _payloadType) {
            _encoding = match.captured(2).toUpper();
            break;
        }
    }

    // a=control:<uri or suffix> - what SETUP is addressed to
    static const QRegularExpression control(QStringLiteral("^a=control:(\\S+)"),
                                            QRegularExpression::MultilineOption);
    const QRegularExpressionMatch controlMatch = control.match(QString::fromLatin1(sdp));
    QByteArray track = controlMatch.hasMatch() ? controlMatch.captured(1).toLatin1() : QByteArray();
    if (track.isEmpty() || (track == "*")) {
        _trackUri = _baseUri;
    } else if (track.startsWith("rtsp://")) {
        _trackUri = track;
    } else {
        QByteArray base = _baseUri;
        if (!base.endsWith('/')) {
            base += '/';
        }
        _trackUri = base + track;
    }

    _caps = QStringLiteral("application/x-rtp,media=(string)video,clock-rate=(int)90000,"
                           "encoding-name=(string)%1,payload=(int)%2")
                .arg(_encoding)
                .arg(_payloadType);
}

void RtspLink::_handleResponse(int code, const QByteArray &headers, const QByteArray &body)
{
    if (code != 200) {
        _fail(tr("Камера відповіла %1 на запит потоку").arg(code));
        return;
    }

    const QByteArray session = _header(headers, "session");
    if (!session.isEmpty()) {
        // The id only, without any timeout parameter after the semicolon.
        _session = session.split(';').first().trimmed();
    }

    switch (_step) {
    case OptionsSent:
        _timeout.start(kStepTimeoutMs);
        _step = DescribeSent;
        _send("DESCRIBE", _baseUri, "Accept: application/sdp\r\n");
        return;

    case DescribeSent: {
        if (body.isEmpty()) {
            _fail(tr("Камера не описала потік"));
            return;
        }
        // The session id some cameras hand out with the description is exactly what must not
        // go into SETUP - putting it there is what the newer rtspsrc does and what this
        // camera refuses - so it is dropped before the next request.
        _session.clear();
        _parseSdp(body);
        const QByteArray transport =
            "Transport: RTP/AVP;unicast;client_port=" + QByteArray::number(_rtpPort) + "-"
            + QByteArray::number(_rtpPort + 1) + "\r\n";
        _timeout.start(kStepTimeoutMs);
        _step = SetupSent;
        _send("SETUP", _trackUri, transport);
        return;
    }

    case SetupSent:
        // The camera has accepted the ports. Ask it to play.
        _timeout.start(kStepTimeoutMs);
        _step = PlaySent;
        _send("PLAY", _baseUri, "Range: npt=0.000-\r\n");
        return;

    case PlaySent:
        // The camera has accepted. Listen on our own socket for a moment before handing the
        // port over: if the packets never arrive, the picture stays black and nothing says
        // why, so it is worth knowing here and saying so plainly.
        _timeout.stop();
        _step = NoStep;
        _setState(Playing);
        _keepAlive.start();
        _sawPackets = false;
        if (_rtpProbe) {
            (void) connect(_rtpProbe, &QUdpSocket::readyRead, this, [this]() {
                _sawPackets = true;
            });
        }
        QTimer::singleShot(kFirstPacketWaitMs, this, [this]() {
            if (_state != Playing) {
                return;
            }
            if (!_sawPackets) {
                qCWarning(RtspLinkLog) << "no RTP arrived on port" << _rtpPort;
                emit noPackets(_rtpPort);
            }
            emit statusChanged();
            // Either way the pipeline takes over: it binds this port itself, so our own hold
            // on it has to go first.
            _releaseLocalPorts();
            qCDebug(RtspLinkLog) << "handing port" << _rtpPort << "to the pipeline" << _caps;
            emit playing(_rtpPort, _caps);
        });
        return;

    case NoStep:
        return;                 // a keep-alive answered; nothing to do
    }
}

void RtspLink::_onKeepAlive()
{
    // Cameras of this kind drop a session that goes quiet. OPTIONS is the one every server
    // answers, whatever else it supports.
    _send("OPTIONS", _baseUri, QByteArray());
}

void RtspLink::_onSocketError()
{
    if (!_socket) {
        return;
    }
    if (_state == Playing) {
        // The video itself goes over UDP, so a lost control connection is worth saying but is
        // not the end of the picture; the camera keeps sending until the session times out.
        qCWarning(RtspLinkLog) << "control connection lost:" << _socket->errorString();
        return;
    }
    _fail(_socket->errorString());
}

void RtspLink::_onTimeout()
{
    _fail(tr("Камера не відповіла на запит потоку"));
}

void RtspLink::_fail(const QString &reason)
{
    _error = reason;
    emit errorChanged();
    emit statusChanged();
    _setState(Failed);
    qCWarning(RtspLinkLog) << "failed:" << reason;
    emit failed(reason);
}

QString RtspLink::status() const
{
    switch (_state) {
    case Idle:
        return tr("відео вимкнено");
    case Connecting:
        return tr("з'єднуюся з камерою");
    case Negotiating:
        return tr("домовляюся про потік");
    case Playing:
        return _sawPackets ? tr("відео йде на порт %1").arg(_rtpPort)
                           : tr("камера погодилась, порт %1").arg(_rtpPort);
    case Failed:
        return _error.isEmpty() ? tr("не вдалося") : _error;
    }
    return QString();
}

void RtspLink::_setState(State state)
{
    if (state == _state) {
        return;
    }
    _state = state;
    emit stateChanged();
    emit statusChanged();
}
