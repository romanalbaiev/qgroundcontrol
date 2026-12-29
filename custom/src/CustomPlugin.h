#pragma once

#include <QtQml/QQmlAbstractUrlInterceptor>

#include "QGCCorePlugin.h"
#include "QGCOptions.h"

class CustomOptions;
class CustomPlugin;
class StabKController;
class FlightEfficiency;
class CruiseControl;
class StabLandControl;
class FcBatterySync;
class CompassCal;
class StabReturn;
class NavOverlay;
class PowerLink;
class GcsOptions;
class FlightHealth;
class UsbVideo;
class FcParams;
class BatteryBook;
class CameraMedia;
class RtspLink;
class TopotekCamera;
class QQmlApplicationEngine;

Q_DECLARE_LOGGING_CATEGORY(CustomLog)

class CustomFlyViewOptions : public QGCFlyViewOptions
{
    Q_OBJECT

public:
    explicit CustomFlyViewOptions(CustomOptions *options, QObject *parent = nullptr);

    /// Our own OSD strips replace the standard instrument panel
    bool showInstrumentPanel() const final { return false; }
    /// One vehicle only
    bool showMultiVehicleList() const final { return false; }
};

class CustomOptions : public QGCOptions
{
    Q_OBJECT

public:
    explicit CustomOptions(CustomPlugin *plugin, QObject *parent = nullptr);

    QGCFlyViewOptions *flyViewOptions() const final { return _flyViewOptions; }
    bool multiVehicleEnabled() const final { return false; }

private:
    CustomFlyViewOptions *_flyViewOptions = nullptr;
};

class CustomPlugin : public QGCCorePlugin
{
    Q_OBJECT
    Q_MOC_INCLUDE("StabKController.h")
    Q_MOC_INCLUDE("FlightEfficiency.h")
    Q_MOC_INCLUDE("CruiseControl.h")
    Q_MOC_INCLUDE("StabLandControl.h")
    Q_MOC_INCLUDE("FcBatterySync.h")
    Q_MOC_INCLUDE("CompassCal.h")
    Q_MOC_INCLUDE("StabReturn.h")
    Q_MOC_INCLUDE("NavOverlay.h")
    Q_MOC_INCLUDE("PowerLink.h")
    Q_MOC_INCLUDE("GcsOptions.h")
    Q_MOC_INCLUDE("FlightHealth.h")
    Q_MOC_INCLUDE("UsbVideo.h")
    Q_MOC_INCLUDE("BatteryBook.h")
    Q_MOC_INCLUDE("CameraMedia.h")
    Q_MOC_INCLUDE("RtspLink.h")
    Q_MOC_INCLUDE("TopotekCamera.h")
    Q_PROPERTY(StabKController  *stabK      READ stabK      CONSTANT)
    Q_PROPERTY(FlightEfficiency *efficiency READ efficiency CONSTANT)
    Q_PROPERTY(CruiseControl    *cruise     READ cruise     CONSTANT)
    Q_PROPERTY(StabLandControl  *stabLand   READ stabLand   CONSTANT)
    Q_PROPERTY(FcBatterySync    *batterySync READ batterySync CONSTANT)
    Q_PROPERTY(CompassCal       *compassCal READ compassCal CONSTANT)
    Q_PROPERTY(StabReturn       *stabReturn READ stabReturn CONSTANT)
    Q_PROPERTY(NavOverlay       *nav        READ nav        CONSTANT)
    Q_PROPERTY(PowerLink        *power      READ power      CONSTANT)
    Q_PROPERTY(GcsOptions       *ui         READ ui         CONSTANT)
    Q_PROPERTY(FlightHealth     *health     READ health     CONSTANT)
    Q_PROPERTY(UsbVideo         *usbVideo   READ usbVideo   CONSTANT)
    Q_PROPERTY(BatteryBook      *batteries  READ batteries  CONSTANT)
    /// Big Eye: the two-band camera on its 3-axis gimbal, reached over the network
    Q_PROPERTY(TopotekCamera    *camera     READ camera     CONSTANT)
    Q_PROPERTY(CameraMedia      *media      READ media      CONSTANT)
    Q_PROPERTY(RtspLink         *rtsp       READ rtsp       CONSTANT)
    /// STABK_DEMO_BACKGROUND=/path/image.png: draws the image as fake video (demos, training, screenshots)
    Q_PROPERTY(QString          demoBackground READ demoBackground CONSTANT)

public:
    explicit CustomPlugin(QObject *parent = nullptr);

    static QGCCorePlugin *instance();

    StabKController *stabK() const { return _stabK; }
    FlightEfficiency *efficiency() const { return _efficiency; }
    CruiseControl *cruise() const { return _cruise; }
    StabLandControl *stabLand() const { return _stabLand; }
    FcBatterySync *batterySync() const { return _batterySync; }
    CompassCal *compassCal() const { return _compassCal; }
    StabReturn *stabReturn() const { return _stabReturn; }
    NavOverlay *nav() const { return _nav; }
    PowerLink *power() const { return _power; }
    GcsOptions *ui() const { return _ui; }
    FlightHealth *health() const { return _health; }
    UsbVideo *usbVideo() const { return _usbVideo; }
    BatteryBook *batteries() const { return _batteries; }
    TopotekCamera *camera() const { return _camera; }
    CameraMedia *media() const { return _media; }
    RtspLink *rtsp() const { return _rtsp; }
    QString demoBackground() const;

    /// No first-run prompts. The stock build opens a modal Preferences dialog on a fresh
    /// install; it is centred on the application window, and when that window is larger than
    /// the screen the dialog lands off-screen, leaving every control dead with nothing visible
    /// to explain why (Roman, 29.12). This build has no use for it: units are metric and the
    /// firmware is ArduPilot already.
    QList<int> firstRunPromptStdIds() override { return QList<int>(); }

    QGCOptions *options() final { return _options; }
    void adjustSettingMetaData(const QString &settingsGroup, FactMetaData &metaData, bool &userVisible) final;
    bool mavlinkMessage(Vehicle *vehicle, LinkInterface *link, const mavlink_message_t &message) final;
    bool skipInitialDownloads(Vehicle *vehicle) final;
    QQmlApplicationEngine *createQmlApplicationEngine(QObject *parent) final;
    void destroyQmlApplicationEngine(QQmlApplicationEngine *qmlEngine) final;

private:
    CustomOptions *_options = nullptr;
    StabKController *_stabK = nullptr;
    FlightEfficiency *_efficiency = nullptr;
    CruiseControl *_cruise = nullptr;
    StabLandControl *_stabLand = nullptr;
    FcBatterySync *_batterySync = nullptr;
    CompassCal *_compassCal = nullptr;
    StabReturn *_stabReturn = nullptr;
    NavOverlay *_nav = nullptr;
    PowerLink *_power = nullptr;
    GcsOptions *_ui = nullptr;
    FlightHealth *_health = nullptr;
    UsbVideo *_usbVideo = nullptr;
    FcParams *_fcParams = nullptr;
    BatteryBook *_batteries = nullptr;
    TopotekCamera *_camera = nullptr;
    CameraMedia *_media = nullptr;
    RtspLink *_rtsp = nullptr;
    QQmlApplicationEngine *_qmlEngine = nullptr;
    class CustomOverrideInterceptor *_urlInterceptor = nullptr;
};

/// Redirects qrc:/X to qrc:/Custom/X when an override exists (FlyViewCustomLayer.qml)
class CustomOverrideInterceptor : public QQmlAbstractUrlInterceptor
{
public:
    CustomOverrideInterceptor() = default;
    QUrl intercept(const QUrl &url, QQmlAbstractUrlInterceptor::DataType type) final;
};
