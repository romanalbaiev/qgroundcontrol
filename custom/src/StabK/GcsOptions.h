#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>

class Vehicle;

/// Pilot-facing interface options (QSettings group "StabK/Ui") and the telemetry stream policy.
///
/// QGC asks ArduPilot for its own stream rates on connect and again whenever BATTERY_STATUS or
/// HOME_POSITION go missing for 10 s. Over the ELRS MAVLink link (~3.9 kbit/s, rates set on the FC
/// with MAVn_*) that overrides the FC's rates and floods the link, so QGC's request is switched off
/// and this class asks for streams itself, by default only on links that are not UDP (USB/serial).
class GcsOptions : public QObject
{
    Q_OBJECT

    Q_PROPERTY(int    streamPolicy   READ streamPolicy   WRITE setStreamPolicy   NOTIFY changed) ///< 0 auto (not on UDP), 1 always, 2 never
    Q_PROPERTY(int    reticleMode    READ reticleMode    WRITE setReticleMode    NOTIFY changed) ///< 0 cross, 1 large cross, 2 off
    Q_PROPERTY(int    osdScalePct    READ osdScalePct    WRITE setOsdScalePct    NOTIFY changed) ///< 60..150
    Q_PROPERTY(int    staleSec       READ staleSec       WRITE setStaleSec       NOTIFY changed) ///< telemetry age that greys the OSD
    Q_PROPERTY(bool   showQgcToolbar READ showQgcToolbar WRITE setShowQgcToolbar NOTIFY changed)
    Q_PROPERTY(QString streamStatus  READ streamStatus   NOTIFY streamStatusChanged)

public:
    explicit GcsOptions(QObject *parent = nullptr);

    int streamPolicy() const { return _streamPolicy; }
    int reticleMode() const { return _reticleMode; }
    int osdScalePct() const { return _osdScalePct; }
    int staleSec() const { return _staleSec; }
    bool showQgcToolbar() const { return _showQgcToolbar; }
    QString streamStatus() const { return _streamStatus; }

    void setStreamPolicy(int v);
    void setReticleMode(int v);
    void setOsdScalePct(int v);
    void setStaleSec(int v);
    void setShowQgcToolbar(bool v);

    void setVehicle(Vehicle *vehicle);

signals:
    void changed();
    void streamStatusChanged();

private:
    void _save();
    void _tick();

    QPointer<Vehicle> _vehicle;
    QTimer _timer;
    int _streamPolicy = 0;
    int _reticleMode = 0;
    int _osdScalePct = 100;
    int _staleSec = 3;
    bool _showQgcToolbar = false;
    QString _streamStatus;
};
