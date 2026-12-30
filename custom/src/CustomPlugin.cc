#include "CustomPlugin.h"
#include "StabKController.h"
#include "FlightEfficiency.h"
#include "CruiseControl.h"
#include "StabLandControl.h"
#include "FcBatterySync.h"
#include "CompassCal.h"
#include "StabReturn.h"
#include "NavOverlay.h"
#include "PowerLink.h"
#include "GcsOptions.h"
#include "FlightHealth.h"
#include "UsbVideo.h"
#include "FcParams.h"
#include "BatteryBook.h"
#include "CameraMedia.h"
#include "RtspLink.h"
#include "TopotekCamera.h"
#include "MavlinkSettings.h"
#include "MultiVehicleManager.h"

#include "AppSettings.h"
#include "QGCLoggingCategory.h"
#include "QGCMAVLink.h"
#include "UnitsSettings.h"
#include "VideoSettings.h"

#include <QtCore/QApplicationStatic>
#include <QtCore/QFile>
#include <QtQml/QQmlApplicationEngine>

QGC_LOGGING_CATEGORY(CustomLog, "Custom.CustomPlugin")

Q_APPLICATION_STATIC(CustomPlugin, _customPluginInstance);

CustomFlyViewOptions::CustomFlyViewOptions(CustomOptions *options, QObject *parent)
    : QGCFlyViewOptions(options, parent)
{
}

CustomOptions::CustomOptions(CustomPlugin *plugin, QObject *parent)
    : QGCOptions(parent)
    , _flyViewOptions(new CustomFlyViewOptions(this, this))
{
    Q_UNUSED(plugin);
}

CustomPlugin::CustomPlugin(QObject *parent)
    : QGCCorePlugin(parent)
    , _options(new CustomOptions(this, this))
    , _stabK(new StabKController(this))
    , _efficiency(new FlightEfficiency(this))
    , _cruise(new CruiseControl(this))
    , _stabLand(new StabLandControl(this))
    , _nav(new NavOverlay(this))
    , _power(new PowerLink(this))
    , _ui(new GcsOptions(this))
    , _health(new FlightHealth(_power, _stabK, _ui, this))
    // No USB capture on this airframe: video comes over the network from the Topotek camera.
    // Left unbuilt rather than deleted, so the 10" build can keep using it.
    , _usbVideo(nullptr)
    , _fcParams(new FcParams(this))
    , _batteries(new BatteryBook(this))
    , _camera(new TopotekCamera(this))
    , _media(new CameraMedia(this))
    , _rtsp(new RtspLink(this))
{
    _power->setBatteryBook(_batteries);
    _efficiency->setBatteryBook(_batteries);
    _health->setBatteryBook(_batteries);
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged,
                   _batteries, &BatteryBook::setVehicle);
    _nav->setFcParams(_fcParams);
    _power->setFcParams(_fcParams);
    _health->setFcParams(_fcParams);
    _batterySync = new FcBatterySync(_batteries, _fcParams, this);
    _health->setBatterySync(_batterySync);
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged,
                   _batterySync, &FcBatterySync::setVehicle);
    _stabReturn = new StabReturn(_fcParams, this);
    _health->setStabReturn(_stabReturn);
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged,
                   _stabReturn, &StabReturn::setVehicle);
    // the landing chip follows SLND_ALT_MAX from the FC (3 m while unknown)
    (void) connect(_stabReturn, &StabReturn::changed, this, [this]() { _stabLand->setMaxAlt(_stabReturn->landAltLimit()); });
    _compassCal = new CompassCal(this);
    _health->setCompassCal(_compassCal);
    (void) connect(_compassCal, &CompassCal::offsetsChanged, this, [this]() {
        _fcParams->refresh({ QStringLiteral("COMPASS_OFS_X"), QStringLiteral("COMPASS_OFS_Y"), QStringLiteral("COMPASS_OFS_Z") });
    });
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged,
                   _compassCal, &CompassCal::setVehicle);
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged,
                   _fcParams, &FcParams::setVehicle);
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged,
                   _cruise, &CruiseControl::setVehicle);
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged,
                   _stabLand, &StabLandControl::setVehicle);
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged,
                   _nav, &NavOverlay::setVehicle);
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged,
                   _power, &PowerLink::setVehicle);
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged,
                   _ui, &GcsOptions::setVehicle);
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged,
                   _health, &FlightHealth::setVehicle);
}

QString CustomPlugin::demoBackground() const
{
    const QString path = qEnvironmentVariable("STABK_DEMO_BACKGROUND");
    return path.isEmpty() ? QString() : QUrl::fromLocalFile(path).toString();
}

QGCCorePlugin *CustomPlugin::instance()
{
    return _customPluginInstance();
}

void CustomPlugin::adjustSettingMetaData(const QString &settingsGroup, FactMetaData &metaData, bool &userVisible)
{
    QGCCorePlugin::adjustSettingMetaData(settingsGroup, metaData, userVisible);

    if (settingsGroup == AppSettings::settingsGroup) {
        if (metaData.name() == AppSettings::offlineEditingFirmwareClassName) {
            metaData.setRawDefaultValue(QGCMAVLink::FirmwareClassArduPilot);
            userVisible = false;
        } else if (metaData.name() == AppSettings::offlineEditingVehicleClassName) {
            metaData.setRawDefaultValue(QGCMAVLink::VehicleClassMultiRotor);
            userVisible = false;
        } else if (metaData.name() == AppSettings::indoorPaletteName) {
            // Dark QGC widgets (tool strip, dialogs) to match the OSD over the video
            metaData.setRawDefaultValue(1);
        }
    }
    if (metaData.name() == MavlinkSettings::apmStartMavlinkStreamsName) {
        // Stream requests are made by GcsOptions, per link (not over ELRS)
        metaData.setRawDefaultValue(false);
        userVisible = false;
    }
    if (settingsGroup == VideoSettings::settingsGroup) {
        // Topotek camera video, as measured on the target PC (30.12.2026, glass-to-glass):
        // GStreamer + Low Latency Mode + software decoder ~95 ms, the maker's TOPOTEK V41 ~130 ms;
        // the hardware d3d11h264dec added ~95 ms and the default jitter buffer/clock sync ~80 ms.
        if (metaData.name() == VideoSettings::videoSourceName) {
            metaData.setRawDefaultValue(QString::fromLatin1(VideoSettings::videoSourceRTSP));
        } else if (metaData.name() == VideoSettings::rtspUrlName) {
            metaData.setRawDefaultValue(QStringLiteral("rtsp://192.168.144.108:554/stream=0"));
        } else if (metaData.name() == VideoSettings::lowLatencyModeName) {
            metaData.setRawDefaultValue(true);
        } else if (metaData.name() == VideoSettings::forceVideoDecoderName) {
            metaData.setRawDefaultValue(1);     // 1 = "Force software decoder" (Video.SettingsGroup.json)
        }
    }
    if (settingsGroup == UnitsSettings::settingsGroup) {
        // GUI requirements: speed in m/s, distances and altitude in metres
        if (metaData.name() == UnitsSettings::speedUnitsName) {
            metaData.setRawDefaultValue(UnitsSettings::SpeedUnitsMetersPerSecond);
        } else if (metaData.name() == UnitsSettings::horizontalDistanceUnitsName) {
            metaData.setRawDefaultValue(UnitsSettings::HorizontalDistanceUnitsMeters);
        } else if (metaData.name() == UnitsSettings::verticalDistanceUnitsName) {
            metaData.setRawDefaultValue(UnitsSettings::VerticalDistanceUnitsMeters);
        }
    }
}

bool CustomPlugin::mavlinkMessage(Vehicle *vehicle, LinkInterface *link, const mavlink_message_t &message)
{
    Q_UNUSED(link);
    _ui->noteMessage(vehicle, message);
    _fcParams->handleMessage(vehicle, message);
    _efficiency->handleMessage(vehicle, message);
    _cruise->handleMessage(vehicle, message);
    _stabLand->handleMessage(vehicle, message);
    _compassCal->handleMessage(vehicle, message);
    _stabReturn->handleMessage(vehicle, message);
    _nav->handleMessage(vehicle, message);
    _power->handleMessage(vehicle, message);
    _health->handleMessage(vehicle, message);
    return _stabK->handleMessage(vehicle, message);
}

bool CustomPlugin::skipInitialDownloads(Vehicle *vehicle)
{
    // Over ELRS a full parameter download takes minutes and starves the telemetry: FcParams fetches what we use
    return _ui->isRadioLink(vehicle);
}

QQmlApplicationEngine *CustomPlugin::createQmlApplicationEngine(QObject *parent)
{
    _qmlEngine = QGCCorePlugin::createQmlApplicationEngine(parent);
    _qmlEngine->addImportPath(QStringLiteral("qrc:/qml"));
    _urlInterceptor = new CustomOverrideInterceptor();
    _qmlEngine->addUrlInterceptor(_urlInterceptor);
    return _qmlEngine;
}

void CustomPlugin::destroyQmlApplicationEngine(QQmlApplicationEngine *qmlEngine)
{
    if (qmlEngine && (qmlEngine == _qmlEngine)) {
        qmlEngine->removeUrlInterceptor(_urlInterceptor);
        delete _urlInterceptor;
        _urlInterceptor = nullptr;
        _qmlEngine = nullptr;
    }
    QGCCorePlugin::destroyQmlApplicationEngine(qmlEngine);
}

QUrl CustomOverrideInterceptor::intercept(const QUrl &url, QQmlAbstractUrlInterceptor::DataType type)
{
    switch (type) {
    case QQmlAbstractUrlInterceptor::QmlFile:
    case QQmlAbstractUrlInterceptor::UrlString:
        if (url.scheme() == QStringLiteral("qrc")) {
            const QString overrideRes = QStringLiteral(":/Custom%1").arg(url.path());
            if (QFile::exists(overrideRes)) {
                QUrl result;
                result.setScheme(QStringLiteral("qrc"));
                result.setPath(QLatin1Char('/') + overrideRes.mid(2));
                return result;
            }
        }
        break;
    default:
        break;
    }
    return url;
}
