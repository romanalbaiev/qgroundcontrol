#include "GcsOptions.h"

#include <QtCore/QSysInfo>
#include <cstdlib>
#include <QtGui/QColor>

#include "APMMavlinkStreamRateSettings.h"
#include "LinkConfiguration.h"
#include "LinkInterface.h"
#ifndef QGC_NO_SERIAL_LINK
#include "SerialLink.h"
#endif
#include "QmlObjectListModel.h"
#include "LinkManager.h"
#include "MavlinkSettings.h"
#include "SettingsManager.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDate>
#include <QtCore/QFile>
#include <QtCore/QSettings>
#include <QtCore/QTemporaryDir>
#include <QtCore/QPointer>
#ifdef Q_OS_ANDROID
#include <QtCore/QJniEnvironment>
#include <QtCore/QJniObject>
#include <QtCore/private/qandroidextras_p.h>
#endif

#include <algorithm>

namespace {
constexpr const char *kGroup = "StabK/Ui";
constexpr int kReticleColorCount = 6;   // StabKStyle.reticleColors
constexpr int kThemeCount = 6;          // Theme.names (last: own colours)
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
    _reticleColor = std::clamp(s.value("reticleColor", 0).toInt(), 0, kReticleColorCount - 1);
    _theme = std::clamp(s.value("theme", 0).toInt(), 0, kThemeCount - 1);
    _themeSaturationPct = std::clamp(s.value("themeSaturationPct", 100).toInt(), 0, 200);
    _barOpacityPct = std::clamp(s.value("barOpacityPct", 100).toInt(), 20, 100);
    _panelOpacityPct = std::clamp(s.value("panelOpacityPct", 100).toInt(), 20, 100);
    _textOpacityPct = std::clamp(s.value("textOpacityPct", 100).toInt(), 30, 100);
    _compassOpacityPct = std::clamp(s.value("compassOpacityPct", 35).toInt(), 0, 100);
    _motorsOpacityPct = std::clamp(s.value("motorsOpacityPct", 40).toInt(), 0, 100);
    _pfdScalePct = std::clamp(s.value("pfdScalePct", 100).toInt(), 50, 250);
    _hiddenItems = s.value("hiddenItems").toStringList();
    {
        const QString bg = s.value("themeBg", _themeBg).toString();
        const QString fg = s.value("themeFg", _themeFg).toString();
        if (QColor::isValidColorName(bg)) { _themeBg = bg; }
        if (QColor::isValidColorName(fg)) { _themeFg = fg; }
    }
    _osdScalePct = std::clamp(s.value("osdScalePct", 100).toInt(), 60, 150);
    _headingScalePct = std::clamp(s.value("headingScalePct", 100).toInt(), 50, 200);
    _staleSec = std::clamp(s.value("staleSec", 3).toInt(), 1, 10);
    _stabKCollapsed = s.value("stabKCollapsed", false).toBool();
    s.beginGroup("pos");
    for (const QString &key : s.childKeys()) {
        _positions.insert(key, s.value(key).toPointF());
    }
    s.endGroup();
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
    s.setValue("reticleColor", _reticleColor);
    s.setValue("theme", _theme);
    s.setValue("themeSaturationPct", _themeSaturationPct);
    s.setValue("barOpacityPct", _barOpacityPct);
    s.setValue("panelOpacityPct", _panelOpacityPct);
    s.setValue("textOpacityPct", _textOpacityPct);
    s.setValue("compassOpacityPct", _compassOpacityPct);
    s.setValue("motorsOpacityPct", _motorsOpacityPct);
    s.setValue("pfdScalePct", _pfdScalePct);
    s.setValue("hiddenItems", _hiddenItems);
    s.setValue("themeBg", _themeBg);
    s.setValue("themeFg", _themeFg);
    s.setValue("osdScalePct", _osdScalePct);
    s.setValue("headingScalePct", _headingScalePct);
    s.setValue("staleSec", _staleSec);
    s.setValue("stabKCollapsed", _stabKCollapsed);
    s.remove("motorsX");   // before panel positions became per-panel
    s.remove("motorsY");
    s.remove("pos");
    s.beginGroup("pos");
    for (auto it = _positions.cbegin(); it != _positions.cend(); ++it) {
        s.setValue(it.key(), it.value());
    }
    s.endGroup();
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

void GcsOptions::setReticleColor(int v)
{
    v = std::clamp(v, 0, kReticleColorCount - 1);
    if (v != _reticleColor) {
        _reticleColor = v;
        _save();
    }
}

void GcsOptions::setTheme(int v)
{
    v = std::clamp(v, 0, kThemeCount - 1);
    if (v != _theme) {
        _theme = v;
        _save();
    }
}

void GcsOptions::setThemeSaturationPct(int v)
{
    v = std::clamp(v, 0, 200);
    if (v != _themeSaturationPct) {
        _themeSaturationPct = v;
        _save();
    }
}

void GcsOptions::setThemeBg(const QString &v)
{
    if (QColor::isValidColorName(v) && v != _themeBg) {
        _themeBg = v;
        _save();
    }
}

void GcsOptions::setThemeFg(const QString &v)
{
    if (QColor::isValidColorName(v) && v != _themeFg) {
        _themeFg = v;
        _save();
    }
}

void GcsOptions::setBarOpacityPct(int v)
{
    v = std::clamp(v, 20, 100);
    if (v != _barOpacityPct) {
        _barOpacityPct = v;
        _save();
    }
}

void GcsOptions::setPanelOpacityPct(int v)
{
    v = std::clamp(v, 20, 100);
    if (v != _panelOpacityPct) {
        _panelOpacityPct = v;
        _save();
    }
}

void GcsOptions::setTextOpacityPct(int v)
{
    v = std::clamp(v, 30, 100);
    if (v != _textOpacityPct) {
        _textOpacityPct = v;
        _save();
    }
}

void GcsOptions::setCompassOpacityPct(int v)
{
    v = std::clamp(v, 0, 100);
    if (v != _compassOpacityPct) {
        _compassOpacityPct = v;
        _save();
    }
}

void GcsOptions::setMotorsOpacityPct(int v)
{
    v = std::clamp(v, 0, 100);
    if (v != _motorsOpacityPct) {
        _motorsOpacityPct = v;
        _save();
    }
}

void GcsOptions::setPfdScalePct(int v)
{
    v = std::clamp(v, 50, 250);
    if (v != _pfdScalePct) {
        _pfdScalePct = v;
        _save();
    }
}

void GcsOptions::setShown(const QString &key, bool shown)
{
    if (key.isEmpty() || shown == !_hiddenItems.contains(key)) {
        return;
    }
    if (shown) {
        _hiddenItems.removeAll(key);
    } else {
        _hiddenItems.append(key);
    }
    _save();
}

void GcsOptions::setHeadingScalePct(int v)
{
    v = std::clamp(v, 50, 200);
    if (v != _headingScalePct) {
        _headingScalePct = v;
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

void GcsOptions::setStabKCollapsed(bool v)
{
    if (v != _stabKCollapsed) {
        _stabKCollapsed = v;
        _save();
    }
}

void GcsOptions::setPos(const QString &key, double x, double y)
{
    _positions.insert(key, QPointF(std::clamp(x, 0.0, 1.0), std::clamp(y, 0.0, 1.0)));
    ++_layoutRevision;
    _save();
    emit layoutChanged();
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
    _positions.clear();
    _stabKCollapsed = false;
    _pipWidthPct = 25;
    ++_layoutRevision;
    _save();
    emit layoutChanged();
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

bool GcsOptions::isRadioLink(Vehicle *vehicle) const
{
    if (!vehicle) {
        return false;
    }
    if (_streamPolicy != 0) {
        return _streamPolicy == 2;
    }
    const SharedLinkInterfacePtr link = vehicle->vehicleLinkManager()->primaryLink().lock();
    const LinkConfiguration *cfg = link ? link->linkConfiguration().get() : nullptr;
    if (!cfg) {
        return false;
    }
    if (cfg->type() == LinkConfiguration::TypeUdp) {
        return true;                                // WiFi backpack
    }
#ifndef QGC_NO_SERIAL_LINK
    if (cfg->type() == LinkConfiguration::TypeSerial) {
        // ELRS also comes on a COM port (radio's USB, 460800). A direct USB cable to the FC is wide.
        if (const auto *serial = qobject_cast<const SerialConfiguration *>(cfg); serial && serial->baud() >= 400000) {
            return true;
        }
        return _radioSeen.isValid() && _radioSeen.elapsed() < 30000;
    }
#endif
    return false;
}

void GcsOptions::noteMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    if (vehicle == _vehicle && (message.msgid == MAVLINK_MSG_ID_RADIO_STATUS || message.compid == MAV_COMP_ID_TELEMETRY_RADIO)) {
        _radioSeen.start();
    }
}

// ELRS on a COM port: with RTS/CTS flow control the radio module lost control of the drone (Roman,
// 25.12 21:05); Flow Control off + Force DTR Low works. Serial links at radio speed get that once.
void GcsOptions::_fixSerialConfigs()
{
#ifndef QGC_NO_SERIAL_LINK
    auto *list = LinkManager::instance()->property("linkConfigurations").value<QmlObjectListModel *>();
    if (!list) {
        return;
    }
    bool changedAny = false;
    for (int i = 0; i < list->count(); i++) {
        auto *serial = qobject_cast<SerialConfiguration *>(list->get(i));
        if (!serial || serial->isAutoConnect() || serial->baud() < 400000) {
            continue;
        }
        if (serial->flowControl() != QSerialPort::NoFlowControl || !serial->dtrForceLow()) {
            serial->setFlowControl(QSerialPort::NoFlowControl);
            serial->setdtrForceLow(true);
            changedAny = true;
            _serialNote = tr("%1: вимкнено Flow Control, увімкнено Force DTR Low — перепідключіть").arg(serial->name());
        }
    }
    if (changedAny) {
        LinkManager::instance()->saveLinkConfigurationList();
        emit changed();
    }
#endif
}

void GcsOptions::_tick()
{
    _fixSerialConfigs();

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
        request = !isRadioLink(_vehicle);
        status = request ? tr("станція замовляє потоки") : tr("частоти задає польотник (MAVn_*), параметри — лише потрібні");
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

    if (!_serialNote.isEmpty()) {
        status += QStringLiteral(" · ") + _serialNote;
    }
    if (status != _streamStatus) {
        _streamStatus = status;
        emit streamStatusChanged();
    }
}

namespace {

// A content:// URL (Android's file picker) opens through QFile as its string; a file:// one by its path.
// The string must stay percent-encoded: decoded, "primary%3ADownload%2Fx.ini" becomes another document,
// and the file the picker created stayed empty (0 bytes on the tablet).
QString urlPath(const QUrl &url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString(QUrl::FullyEncoded);
}

constexpr const char *kBackupMarker = "StabK/backup/app";
constexpr const char *kBackupPlatform = "StabK/backup/platform";

// Keys that belong to one device: taken over only from a file of the same kind of device
// (tablet → tablet). From a tablet to the laptop the laptop keeps its COM port link, folders and
// window; packs, propellers, colours, panels and the rest still come over.
bool deviceSpecific(const QString &key)
{
    static const QStringList prefixes = {
        QStringLiteral("LinkConfigurations/"), QStringLiteral("LinkManager/"), QStringLiteral("MainWindowState/"),
        QStringLiteral("StabK/UsbVideo/"), QStringLiteral("StabK/FcParams/"),
    };
    if (key == QLatin1String("savePath") || key.endsWith(QLatin1String("/savePath"))) {
        return true;
    }
    for (const QString &p : prefixes) {
        if (key.startsWith(p)) {
            return true;
        }
    }
    return false;
}

} // namespace

QString GcsOptions::backupFileName() const
{
    return QStringLiteral("StabK-GCS-nalashtuvannia-%1.ini").arg(QDate::currentDate().toString(Qt::ISODate));
}

QString GcsOptions::exportSettings(const QUrl &url) const
{
    QSettings settings;
    settings.setValue(kBackupMarker, QCoreApplication::applicationName());
    settings.setValue(kBackupPlatform, QSysInfo::productType());
    settings.sync();
    QFile in(settings.fileName());
    if (!in.open(QIODevice::ReadOnly)) {
        return tr("не читається файл налаштувань %1").arg(settings.fileName());
    }
    const QByteArray data = in.readAll();
    QFile out(urlPath(url));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return tr("не записується %1: %2").arg(url.toDisplayString(), out.errorString());
    }
    if (out.write(data) != data.size()) {
        return tr("записано не все: %1").arg(out.errorString());
    }
    out.close();
    if (out.error() != QFileDevice::NoError) {
        return tr("файл не закрився: %1").arg(out.errorString());
    }

    // Read it back: a picker file that stayed empty must not look saved
    QFile check(urlPath(url));
    if (!check.open(QIODevice::ReadOnly) || check.readAll() != data) {
        return tr("файл після запису порожній або інший (%1 байт замість %2)").arg(check.size()).arg(data.size());
    }
    return {};
}

QString GcsOptions::importSettings(const QUrl &url)
{
    QFile in(urlPath(url));
    if (!in.open(QIODevice::ReadOnly)) {
        return tr("не відкривається %1: %2").arg(url.toDisplayString(), in.errorString());
    }
    return _importData(in.readAll());
}

#ifdef Q_OS_ANDROID
namespace {
// The picked document read through the ContentResolver, not QFile: works for every provider
QByteArray readContentUri(const QString &uri, QString *error)
{
    QJniEnvironment env;
    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    const QJniObject resolver = context.callObjectMethod("getContentResolver", "()Landroid/content/ContentResolver;");
    const QJniObject jUri = QJniObject::callStaticObjectMethod("android/net/Uri", "parse", "(Ljava/lang/String;)Landroid/net/Uri;",
                                                               QJniObject::fromString(uri).object<jstring>());
    const QJniObject stream = resolver.isValid() && jUri.isValid()
        ? resolver.callObjectMethod("openInputStream", "(Landroid/net/Uri;)Ljava/io/InputStream;", jUri.object())
        : QJniObject();
    if (env.checkAndClearExceptions() || !stream.isValid()) {
        *error = QObject::tr("Android не дав прочитати файл");
        return {};
    }
    QByteArray out;
    jbyteArray buffer = env->NewByteArray(16384);
    while (out.size() < 4 * 1024 * 1024) {
        const jint n = stream.callMethod<jint>("read", "([B)I", buffer);
        if (env.checkAndClearExceptions()) {
            *error = QObject::tr("помилка читання файлу");
            break;
        }
        if (n < 0) {
            break;
        }
        const qsizetype at = out.size();
        out.resize(at + n);
        env->GetByteArrayRegion(buffer, 0, n, reinterpret_cast<jbyte *>(out.data() + at));
    }
    env->DeleteLocalRef(buffer);
    stream.callMethod<void>("close");
    env.checkAndClearExceptions();
    return out;
}
}
#endif

void GcsOptions::pickImportFile()
{
#ifdef Q_OS_ANDROID
    // The system document picker started by the app itself: the QML FileDialog on the tablet showed the
    // file but never reported it back (Roman 27.12: "файл взагалі не підхоплюється", no message at all)
    QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V",
                      QJniObject::fromString(QStringLiteral("android.intent.action.OPEN_DOCUMENT")).object<jstring>());
    (void) intent.callObjectMethod("addCategory", "(Ljava/lang/String;)Landroid/content/Intent;",
                                   QJniObject::fromString(QStringLiteral("android.intent.category.OPENABLE")).object<jstring>());
    (void) intent.callObjectMethod("setType", "(Ljava/lang/String;)Landroid/content/Intent;",
                                   QJniObject::fromString(QStringLiteral("*/*")).object<jstring>());
    QPointer<GcsOptions> self(this);
    QtAndroidPrivate::startActivity(intent, 0x5741, [self](int, int resultCode, const QJniObject &data) {
        QString uri;
        if (resultCode == -1 /* RESULT_OK */ && data.isValid()) {
            const QJniObject u = data.callObjectMethod("getData", "()Landroid/net/Uri;");
            if (u.isValid()) {
                uri = u.toString();
            }
        }
        QString error;
        const QByteArray bytes = uri.isEmpty() ? QByteArray() : readContentUri(uri, &error);
        QMetaObject::invokeMethod(qApp, [self, uri, bytes, error]() {
            if (!self) {
                return;
            }
            if (uri.isEmpty()) {
                emit self->importFinished(tr("файл не вибрано"));
            } else if (!error.isEmpty()) {
                emit self->importFinished(error);
            } else {
                emit self->importFinished(self->_importData(bytes));
            }
        }, Qt::QueuedConnection);
    });
#else
    emit importFinished(tr("лише на Android; тут — звичайне вікно вибору файлу"));
#endif
}

QString GcsOptions::_importData(const QByteArray &data)
{
    if (data.isEmpty()) {
        return tr("файл порожній (0 байт) — збережіть налаштування ще раз новою версією");
    }
    QTemporaryDir dir;
    if (!dir.isValid()) {
        return tr("немає тимчасової папки");
    }
    const QString copyPath = dir.filePath(QStringLiteral("import.ini"));
    QFile copy(copyPath);
    if (!copy.open(QIODevice::WriteOnly) || copy.write(data) != data.size()) {
        return tr("не вдалося підготувати файл");
    }
    copy.close();

    QSettings source(copyPath, QSettings::IniFormat);
    if (source.status() != QSettings::NoError || !source.contains(kBackupMarker)) {
        return tr("це не файл налаштувань StabK-GCS");
    }
    // a file from another kind of device (Android ↔ Windows) leaves this device's own keys alone;
    // files from before the platform mark are treated the same way
    const bool samePlatform = source.value(kBackupPlatform).toString() == QSysInfo::productType();
    QSettings target;
    const QStringList keys = source.allKeys();
    int skipped = 0;
    for (const QString &key : keys) {
        if (key == QLatin1String(kBackupPlatform)) {
            continue;
        }
        if (!samePlatform && deviceSpecific(key)) {
            ++skipped;
            continue;
        }
        target.setValue(key, source.value(key));
    }
    importDone() = true;
    _importNote = skipped > 0
        ? tr("Файл з іншого пристрою: з'єднання, папки, вікно й USB-відео лишились цього пристрою.")
        : QString();
    target.sync();
    return target.status() == QSettings::NoError ? QString() : tr("налаштування не записались");
}

void GcsOptions::quitApp()
{
#ifdef Q_OS_ANDROID
    // Android may keep the process (and every store's old copy in memory) after quit(); the settings
    // are already on disk (sync above), so end the process for a clean start
    if (importDone()) {
        std::_Exit(0);
    }
#endif
    QCoreApplication::quit();
}

