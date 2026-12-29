#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimer>

class QTcpSocket;
class QUdpSocket;

/// Talks RTSP to the camera itself, so the video pipeline never has to.
///
/// Why this exists. The manufacturer's own ground station plays this camera, and so does VLC;
/// our build does not. The difference is not a setting but the library version: their station
/// carries GStreamer 1.18.6, ours 1.28.4, and the newer rtspsrc puts a Session header in its
/// SETUP that the camera is not expecting - it answers nothing and drops the connection.
/// Captures of VLC and of our build side by side left that as the only difference
/// (29.12.2026).
///
/// So the conversation is held here, byte for byte the way VLC holds it:
///
///     OPTIONS -> DESCRIBE -> SETUP (no Session) -> PLAY
///
/// and the camera is asked to send its RTP to a port of ours. From there the video is an
/// ordinary UDP stream that any GStreamer can decode, which puts the version question out of
/// the picture for good.
///
/// Two sockets of our own are bound before SETUP (RTP and RTCP, consecutive ports, RTP even)
/// and held open: that both reserves the pair and lets the first packets tell us the stream is
/// really flowing. They are closed again once the pipeline takes over the RTP port.
class RtspLink : public QObject
{
    Q_OBJECT

    /// One short line for the interface: what the video link is doing right now.
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)

public:
    enum State {
        Idle,
        Connecting,
        Negotiating,
        Playing,
        Failed,
    };
    Q_ENUM(State)

    explicit RtspLink(QObject *parent = nullptr);
    ~RtspLink() override;

    State state() const { return _state; }
    QString status() const;
    /// Why it failed, for the interface to show. Empty while things are fine.
    QString error() const { return _error; }
    /// The port the camera has been asked to send video to. Valid once playing.
    int rtpPort() const { return _rtpPort; }
    /// The payload type and encoding read out of the camera's own SDP, as GStreamer caps.
    QString caps() const { return _caps; }

    /// Begin, or begin again, on this URL. Any session in progress is torn down first.
    void start(const QString &url);
    /// TEARDOWN and close. Safe to call when nothing is running.
    void stop();

signals:
    void stateChanged();
    void statusChanged();
    void errorChanged();
    /// The camera has accepted PLAY and video is on its way to rtpPort().
    void playing(int rtpPort, const QString &caps);
    void failed(const QString &reason);
    /// The camera accepted PLAY but nothing arrived on the port it was asked to send to.
    /// On Windows this is what an inbound block on that UDP port looks like.
    void noPackets(int rtpPort);

private slots:
    void _onConnected();
    void _onReadyRead();
    void _onSocketError();
    void _onKeepAlive();
    void _onTimeout();

private:
    void _setState(State state);
    void _fail(const QString &reason);
    void _send(const QByteArray &method, const QByteArray &uri, const QByteArray &extraHeaders);
    void _handleResponse(int code, const QByteArray &headers, const QByteArray &body);
    bool _bindLocalPorts();
    void _releaseLocalPorts();
    static QByteArray _header(const QByteArray &headers, const QByteArray &name);
    /// Pull the payload type and encoding out of the SDP, and the track's own path.
    void _parseSdp(const QByteArray &sdp);

    QTcpSocket *_socket = nullptr;
    QUdpSocket *_rtpProbe = nullptr;
    QUdpSocket *_rtcpProbe = nullptr;
    QTimer _keepAlive;
    QTimer _timeout;

    QString _url;               ///< as given
    QByteArray _baseUri;        ///< the URL the camera is addressed by
    QByteArray _trackUri;       ///< what DESCRIBE's SDP says to SETUP
    QByteArray _session;        ///< the camera's session id, once it gives one
    QByteArray _pending;        ///< bytes read so far
    QString _caps;
    QString _error;

    /// Which request is outstanding. Kept explicitly rather than guessed from what came back:
    /// guessing from an empty body would break on the first camera that answers OPTIONS with
    /// one.
    enum Step { NoStep, OptionsSent, DescribeSent, SetupSent, PlaySent };
    Step _step = NoStep;

    int _cseq = 1;
    int _rtpPort = 0;
    int _payloadType = 96;
    QString _encoding = QStringLiteral("H264");
    State _state = Idle;
    bool _sawPackets = false;
};
