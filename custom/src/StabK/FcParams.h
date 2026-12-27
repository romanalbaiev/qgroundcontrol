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
    QTimer _timer;
};
