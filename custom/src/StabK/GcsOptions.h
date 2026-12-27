#pragma once

#include <QtCore/QElapsedTimer>
#include "MAVLinkLib.h"

#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QPointF>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QUrl>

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
    Q_PROPERTY(int    reticleColor   READ reticleColor   WRITE setReticleColor   NOTIFY changed) ///< index into StabKStyle.reticleColors
    Q_PROPERTY(int    theme          READ theme          WRITE setTheme          NOTIFY changed) ///< colour theme, index into Theme.names
    Q_PROPERTY(int    themeSaturationPct READ themeSaturationPct WRITE setThemeSaturationPct NOTIFY changed) ///< 0..200, theme colours only
    Q_PROPERTY(QString themeBg       READ themeBg        WRITE setThemeBg        NOTIFY changed) ///< own theme: background "#rrggbb"
    Q_PROPERTY(QString themeFg       READ themeFg        WRITE setThemeFg        NOTIFY changed) ///< own theme: letters "#rrggbb"
    Q_PROPERTY(int    barOpacityPct   READ barOpacityPct   WRITE setBarOpacityPct   NOTIFY changed) ///< 20..100, top and bottom bars over the video
    Q_PROPERTY(int    panelOpacityPct READ panelOpacityPct WRITE setPanelOpacityPct NOTIFY changed) ///< 20..100, panels and scales over the video
    Q_PROPERTY(int    textOpacityPct  READ textOpacityPct  WRITE setTextOpacityPct  NOTIFY changed) ///< 30..100, letters, scales, frames over the video
    Q_PROPERTY(int    compassOpacityPct READ compassOpacityPct WRITE setCompassOpacityPct NOTIFY changed) ///< 0..100, backing of the heading tape
    Q_PROPERTY(int    motorsOpacityPct  READ motorsOpacityPct  WRITE setMotorsOpacityPct  NOTIFY changed) ///< 0..100, backing of the motor panel
    Q_PROPERTY(int    pfdScalePct       READ pfdScalePct       WRITE setPfdScalePct       NOTIFY changed) ///< 50..250, attitude indicator on top of the OSD scale
    Q_PROPERTY(QStringList hiddenItems  READ hiddenItems       NOTIFY changed) ///< flight-screen elements switched off in settings
    Q_PROPERTY(int    osdScalePct    READ osdScalePct    WRITE setOsdScalePct    NOTIFY changed) ///< 60..150
    Q_PROPERTY(int    headingScalePct READ headingScalePct WRITE setHeadingScalePct NOTIFY changed) ///< compass tape on top of the OSD scale, 50..200
    Q_PROPERTY(int    staleSec       READ staleSec       WRITE setStaleSec       NOTIFY changed) ///< telemetry age that greys the OSD
    Q_PROPERTY(bool   stabKCollapsed READ stabKCollapsed WRITE setStabKCollapsed NOTIFY changed) ///< Stab-K panel shows only the lock quality
    Q_PROPERTY(int    layoutRevision READ layoutRevision NOTIFY layoutChanged)  ///< bumps when a panel position changes
    Q_PROPERTY(int    pipWidthPct    READ pipWidthPct    WRITE setPipWidthPct    NOTIFY changed) ///< map/video PiP width, % of the view
    Q_PROPERTY(QString streamStatus  READ streamStatus   NOTIFY streamStatusChanged)

public:
    explicit GcsOptions(QObject *parent = nullptr);

    int streamPolicy() const { return _streamPolicy; }
    int reticleMode() const { return _reticleMode; }
    int reticleColor() const { return _reticleColor; }
    int theme() const { return _theme; }
    int themeSaturationPct() const { return _themeSaturationPct; }
    QString themeBg() const { return _themeBg; }
    QString themeFg() const { return _themeFg; }
    int barOpacityPct() const { return _barOpacityPct; }
    int panelOpacityPct() const { return _panelOpacityPct; }
    int textOpacityPct() const { return _textOpacityPct; }
    int compassOpacityPct() const { return _compassOpacityPct; }
    int motorsOpacityPct() const { return _motorsOpacityPct; }
    int pfdScalePct() const { return _pfdScalePct; }
    QStringList hiddenItems() const { return _hiddenItems; }
    Q_INVOKABLE void setShown(const QString &key, bool shown);
    int osdScalePct() const { return _osdScalePct; }
    int headingScalePct() const { return _headingScalePct; }
    int staleSec() const { return _staleSec; }
    bool stabKCollapsed() const { return _stabKCollapsed; }
    int layoutRevision() const { return _layoutRevision; }
    int pipWidthPct() const { return _pipWidthPct; }
    QString streamStatus() const { return _streamStatus; }

    void setStreamPolicy(int v);
    void setReticleMode(int v);
    void setReticleColor(int v);
    void setTheme(int v);
    void setThemeSaturationPct(int v);
    void setThemeBg(const QString &v);
    void setThemeFg(const QString &v);
    void setBarOpacityPct(int v);
    void setPanelOpacityPct(int v);
    void setTextOpacityPct(int v);
    void setCompassOpacityPct(int v);
    void setMotorsOpacityPct(int v);
    void setPfdScalePct(int v);
    void setOsdScalePct(int v);
    void setHeadingScalePct(int v);
    void setStaleSec(int v);
    void setStabKCollapsed(bool v);
    void setPipWidthPct(int v);
    Q_INVOKABLE void resetLayout();

    /// The whole settings file (Stab-K and QGC: packs, panels, video, links) to a file the pilot picks,
    /// so it outlives an uninstall or moves to another tablet. Returns "" or the reason it failed.
    Q_INVOKABLE QString exportSettings(const QUrl &url) const;
    /// Takes every key from such a file over the current settings; the app must restart to use them.
    Q_INVOKABLE QString importSettings(const QUrl &url);
    /// Android: the system document picker, read through the ContentResolver; ends in importFinished
    Q_INVOKABLE void pickImportFile();
    Q_INVOKABLE QString backupFileName() const;
    Q_INVOKABLE QString importNote() const { return _importNote; }
    /// Set once a settings file was taken over: the stores (packs, propellers) keep their old copy in
    /// memory and must not write it back over the file before the app restarts
    static bool &importDone() { static bool done = false; return done; }   ///< after importSettings: what was left out
    Q_INVOKABLE void quitApp();

    /// Dragged panel position as a fraction (0..1) of the free width/height; -1 = default place
    Q_INVOKABLE double posX(const QString &key) const { return _positions.value(key, QPointF(-1, -1)).x(); }
    Q_INVOKABLE double posY(const QString &key) const { return _positions.value(key, QPointF(-1, -1)).y(); }
    Q_INVOKABLE void setPos(const QString &key, double x, double y);

    void setVehicle(Vehicle *vehicle);
    /// Slow radio link (ELRS): the FC sets the stream rates and the full parameter download is skipped.
    /// Auto: every UDP link (Wi-Fi to the ELRS Backpack); USB/serial is a fast link.
    bool isRadioLink(Vehicle *vehicle) const;
    /// Every FC message, to notice the ELRS module (RADIO_STATUS / component 68) on a serial link
    void noteMessage(Vehicle *vehicle, const mavlink_message_t &message);

signals:
    void changed();
    void importFinished(const QString &error);     ///< "" = loaded
    void streamStatusChanged();
    void layoutChanged();

private:
    void _save();
    QString _importData(const QByteArray &data);
    void _tick();
    void _fixSerialConfigs();

    QPointer<Vehicle> _vehicle;
    QElapsedTimer _radioSeen;       // last RADIO_STATUS / component 68 on the vehicle's link
    QTimer _timer;
    int _streamPolicy = 0;
    int _reticleMode = 0;
    int _reticleColor = 0;
    int _theme = 0;
    int _themeSaturationPct = 100;
    QString _themeBg = QStringLiteral("#3a3d3a");
    QString _themeFg = QStringLiteral("#86d46b");
    int _barOpacityPct = 100;
    int _panelOpacityPct = 100;
    int _textOpacityPct = 100;
    int _compassOpacityPct = 35;
    int _motorsOpacityPct = 40;
    int _pfdScalePct = 100;
    QStringList _hiddenItems;
    int _osdScalePct = 100;
    int _headingScalePct = 100;
    int _staleSec = 3;
    bool _stabKCollapsed = false;
    QHash<QString, QPointF> _positions;
    int _layoutRevision = 0;
    int _pipWidthPct = 25;
    QString _streamStatus;
    QString _serialNote;            // shown with streamStatus after a serial link config was corrected
    QString _importNote;
};
