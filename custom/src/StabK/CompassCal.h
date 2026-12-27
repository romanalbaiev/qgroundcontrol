#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>

#include "MAVLinkLib.h"

class Vehicle;

/// Onboard compass calibration (ArduPilot), Roman 27.12: a card with the poses, then a start,
/// progress while the pilot turns the drone, the result and a reboot button.
///
/// MAV_CMD_DO_START_MAG_CAL (mask 0 = all compasses, no retry, autosave, no delay, no auto reboot);
/// progress comes as MAG_CAL_PROGRESS and the result as MAG_CAL_REPORT, both in the FC's EXTRA3
/// stream (1 Hz on ELRS with MAV5_EXTRA3 = 1), so the bar moves about once a second.
/// Over ELRS a COMMAND_ACK can be lost: the start also counts as done on the first progress
/// message; up to 3 tries 2.5 s apart. Only the commands are new traffic on the link.
class CompassCal : public QObject
{
    Q_OBJECT

    Q_PROPERTY(int          state      READ state      NOTIFY changed)
    Q_PROPERTY(int          percent    READ percent    NOTIFY changed)   ///< lowest of the compasses, -1 unknown
    Q_PROPERTY(QVariantList compasses  READ compasses  NOTIFY changed)   ///< [{id, percent, done, text}]
    Q_PROPERTY(QString      statusText READ statusText NOTIFY changed)
    Q_PROPERTY(int          staleSec   READ staleSec   NOTIFY changed)   ///< seconds without progress while running
    Q_PROPERTY(bool         canStart   READ canStart   NOTIFY changed)
    Q_PROPERTY(bool         canReboot  READ canReboot  NOTIFY changed)
    Q_PROPERTY(bool         armed      READ armed      NOTIFY changed)
    Q_PROPERTY(bool         connected  READ connected  NOTIFY changed)
    Q_PROPERTY(double       lastFitness READ lastFitness NOTIFY changed)   ///< worst compass of the last successful run here, NaN none
    Q_PROPERTY(QString      lastDate   READ lastDate   NOTIFY changed)

public:
    enum State { StateIdle = 0, StateStarting, StateRunning, StateSuccess, StateFailed, StateCancelled,
                 StateRebooting, StateRebooted };
    Q_ENUM(State)

    static constexpr int kRetryMs = 2500;
    static constexpr int kMaxTries = 3;

    explicit CompassCal(QObject *parent = nullptr);

    int state() const { return _state; }
    int percent() const;
    QVariantList compasses() const;
    QString statusText() const;
    int staleSec() const;
    bool canStart() const;
    bool canReboot() const;
    bool armed() const { return _armed; }
    bool connected() const { return _vehicle != nullptr; }
    double lastFitness() const;
    QString lastDate() const;

    Q_INVOKABLE void start();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reboot();
    Q_INVOKABLE void reset();       ///< closing the card after a finished run

    void setVehicle(Vehicle *vehicle);
    void handleMessage(Vehicle *vehicle, const mavlink_message_t &message);

signals:
    void changed();
    void offsetsChanged();          ///< saved after a success / back after the reboot: read COMPASS_OFS_* again

private:
    struct Mag {
        int id = 0;
        int percent = 0;
        int status = 0;         // MAG_CAL_STATUS
        bool reported = false;
        float fitness = 0;
        float ofs[3] = {0, 0, 0};
        int oldOrient = 0;
        int newOrient = 0;
        bool autosaved = false;
    };

    void _tick();
    void _sendCommand(uint16_t command, float p1 = 0, float p2 = 0, float p3 = 0, float p4 = 0, float p5 = 0);
    void _setState(int state);
    void _onAck(const mavlink_command_ack_t &ack);
    void _onProgress(const mavlink_mag_cal_progress_t &p);
    void _onReport(const mavlink_mag_cal_report_t &r);
    Mag &_mag(int id);

    Vehicle *_vehicle = nullptr;
    bool _armed = false;
    int _state = StateIdle;
    int _tries = 0;
    int _calMask = 0;
    QList<Mag> _mags;
    QString _reason;

    QTimer _retry;
    QTimer _ticker;
    QElapsedTimer _sinceProgress;
    QElapsedTimer _sinceCancel;
    QElapsedTimer _sinceHeartbeat;
    bool _heartbeatGap = false;     // the FC went quiet after the reboot command
};
