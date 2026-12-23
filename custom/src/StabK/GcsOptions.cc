#include "GcsOptions.h"

#include "APMMavlinkStreamRateSettings.h"
#include "LinkConfiguration.h"
#include "LinkInterface.h"
#include "MavlinkSettings.h"
#include "SettingsManager.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

#include <QtCore/QSettings>

#include <algorithm>

namespace {
constexpr const char *kGroup = "StabK/Ui";
constexpr int kStreamRepeatMs = 10000;   // same period QGC uses for its own re-request
// FlyView PiP: which item is full is kept by QGC under this key; video is the main view until the pilot swaps
constexpr const char *kQmlGlobalGroup = "QGCQml";
constexpr const char *kMainIsMapKey = "StabKMainIsMap";
}

GcsOptions::GcsOptions(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    s.beginGroup(kGroup);
    _streamPolicy = std::clamp(s.value("streamPolicy", 0).toInt(), 0, 2);
    _reticleMode = std::clamp(s.value("reticleMode", 0).toInt(), 0, 2);
    _osdScalePct = std::clamp(s.value("osdScalePct", 100).toInt(), 60, 150);
    _staleSec = std::clamp(s.value("staleSec", 3).toInt(), 1, 10);
    _showQgcToolbar = s.value("showQgcToolbar", false).toBool();
    _motorsX = s.value("motorsX", -1.0).toDouble();
    _motorsY = s.value("motorsY", -1.0).toDouble();
    _pipWidthPct = std::clamp(s.value("pipWidthPct", 25).toInt(), 10, 75);
    s.endGroup();

    s.beginGroup(kQmlGlobalGroup);
    if (!s.contains(kMainIsMapKey)) {
        s.setValue(kMainIsMapKey, false);
    }
    s.endGroup();

    _timer.setInterval(kStreamRepeatMs);
    (void) connect(&_timer, &QTimer::timeout, this, &GcsOptions::_tick);
    _timer.start();
}

void GcsOptions::_save()
{
    QSettings s;
    s.beginGroup(kGroup);
    s.setValue("streamPolicy", _streamPolicy);
    s.setValue("reticleMode", _reticleMode);
    s.setValue("osdScalePct", _osdScalePct);
    s.setValue("staleSec", _staleSec);
    s.setValue("showQgcToolbar", _showQgcToolbar);
    s.setValue("motorsX", _motorsX);
    s.setValue("motorsY", _motorsY);
    s.setValue("pipWidthPct", _pipWidthPct);
    s.endGroup();
    emit changed();
}

void GcsOptions::setStreamPolicy(int v)
{
    v = std::clamp(v, 0, 2);
    if (v != _streamPolicy) {
        _streamPolicy = v;
        _save();
        _tick();
    }
}

void GcsOptions::setReticleMode(int v)
{
    v = std::clamp(v, 0, 2);
    if (v != _reticleMode) {
        _reticleMode = v;
        _save();
    }
}

void GcsOptions::setOsdScalePct(int v)
{
    v = std::clamp(v, 60, 150);
    if (v != _osdScalePct) {
        _osdScalePct = v;
        _save();
    }
}

void GcsOptions::setStaleSec(int v)
{
    v = std::clamp(v, 1, 10);
    if (v != _staleSec) {
        _staleSec = v;
        _save();
    }
}

void GcsOptions::setShowQgcToolbar(bool v)
{
    if (v != _showQgcToolbar) {
        _showQgcToolbar = v;
        _save();
    }
}

void GcsOptions::setMotorsX(double v)
{
    v = (v < 0) ? -1.0 : std::clamp(v, 0.0, 1.0);
    if (v != _motorsX) {
        _motorsX = v;
        _save();
    }
}

void GcsOptions::setMotorsY(double v)
{
    v = (v < 0) ? -1.0 : std::clamp(v, 0.0, 1.0);
    if (v != _motorsY) {
        _motorsY = v;
        _save();
    }
}

void GcsOptions::setPipWidthPct(int v)
{
    v = std::clamp(v, 10, 75);
    if (v != _pipWidthPct) {
        _pipWidthPct = v;
        _save();
    }
}

void GcsOptions::resetLayout()
{
    _motorsX = _motorsY = -1.0;
    _pipWidthPct = 25;
    _save();
}

void GcsOptions::setVehicle(Vehicle *vehicle)
{
    if (_vehicle) {
        (void) disconnect(_vehicle->vehicleLinkManager(), nullptr, this, nullptr);
    }
    _vehicle = vehicle;
    if (_vehicle) {
        (void) connect(_vehicle->vehicleLinkManager(), &VehicleLinkManager::primaryLinkChanged, this, &GcsOptions::_tick);
    }
    _tick();
}

void GcsOptions::_tick()
{
    // QGC's own request stays off: it would run on every link and repeat every 10 s
    if (SettingsManager *sm = SettingsManager::instance()) {
        if (MavlinkSettings *ms = sm->mavlinkSettings()) {
            if (ms->apmStartMavlinkStreams()->rawValue().toBool()) {
                ms->apmStartMavlinkStreams()->setRawValue(false);
            }
        }
    }

    QString status;
    bool request = false;
    if (!_vehicle || !_vehicle->apmFirmware()) {
        status = tr("немає ArduPilot");
    } else {
        const SharedLinkInterfacePtr link = _vehicle->vehicleLinkManager()->primaryLink().lock();
        const bool udp = link && link->linkConfiguration() && link->linkConfiguration()->type() == LinkConfiguration::TypeUdp;
        request = (_streamPolicy == 1) || (_streamPolicy == 0 && !udp);
        status = request ? tr("станція замовляє потоки") : tr("частоти задає польотник (MAVn_*)");
    }

    if (request) {
        APMMavlinkStreamRateSettings *rates = SettingsManager::instance()->apmMavlinkStreamRateSettings();
        const struct { MAV_DATA_STREAM stream; int rate; } streams[] = {
            { MAV_DATA_STREAM_RAW_SENSORS,     rates->streamRateRawSensors()->rawValue().toInt() },
            { MAV_DATA_STREAM_EXTENDED_STATUS, rates->streamRateExtendedStatus()->rawValue().toInt() },
            { MAV_DATA_STREAM_RC_CHANNELS,     rates->streamRateRCChannels()->rawValue().toInt() },
            { MAV_DATA_STREAM_POSITION,        rates->streamRatePosition()->rawValue().toInt() },
            { MAV_DATA_STREAM_EXTRA1,          rates->streamRateExtra1()->rawValue().toInt() },
            { MAV_DATA_STREAM_EXTRA2,          rates->streamRateExtra2()->rawValue().toInt() },
            { MAV_DATA_STREAM_EXTRA3,          rates->streamRateExtra3()->rawValue().toInt() },
        };
        for (const auto &s : streams) {
            if (s.rate >= 0) {   // -1 = "Controlled By Vehicle"
                _vehicle->requestDataStream(s.stream, static_cast<uint16_t>(s.rate), false);
            }
        }
    }

    if (status != _streamStatus) {
        _streamStatus = status;
        emit streamStatusChanged();
    }
}
