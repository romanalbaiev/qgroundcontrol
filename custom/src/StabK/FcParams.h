#pragma once

#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QTimer>

#include "MAVLinkLib.h"

class Vehicle;

/// The few FC parameters the Stab-K screens use (battery, failsafes, mode and gimbal switches).
///
/// Over the ELRS radio link the full parameter download is skipped (it would take minutes and starve
/// the telemetry streams). Then the values come from the last known copy kept in QSettings and are
/// refreshed one at a time with PARAM_REQUEST_READ, slowly enough to leave the link to the streams.
/// When QGC has loaded all parameters (USB), the live values are used and the copy is updated.
class FcParams : public QObject
{
    Q_OBJECT

public:
    explicit FcParams(QObject *parent = nullptr);

    /// NaN when the value is unknown
    double value(const QString &name) const;
    /// Only what the FC said on this connection (or QGC's full list): for parameters a Lua script
    /// creates, a copy from an earlier session says nothing about whether the script is there now
    double liveValue(const QString &name) const;
    /// Asked kMaxReads times without an answer on this connection: the FC does not have it
    bool missing(const QString &name) const { return _missing.contains(name); }
    static constexpr int kMaxReads = 3;

    void setVehicle(Vehicle *vehicle);
    /// Read these again from the FC now (after it changed them itself)
    void refresh(const QStringList &names);
    void handleMessage(Vehicle *vehicle, const mavlink_message_t &message);

    static const QStringList &names();

signals:
    void changed();

private:
    void _requestNext();
    void _sendRead(const QString &name);
    void _storeFromParameterManager();
    void _store(const QString &name, double value);

    Vehicle *_vehicle = nullptr;
    QHash<QString, double> _values;
    QStringList _pending;
    QSet<QString> _fresh;           ///< names with a PARAM_VALUE received on this connection
    QHash<QString, int> _reads;     ///< PARAM_REQUEST_READ sent per name on this connection
    QSet<QString> _missing;
    QTimer _timer;
};
