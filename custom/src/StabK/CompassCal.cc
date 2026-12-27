#include "CompassCal.h"

#include "MAVLinkProtocol.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

#include <QtCore/QDateTime>
#include <QtCore/QSettings>

#include <algorithm>
#include <cmath>

namespace {
constexpr uint16_t kCmdStart = 42424;    // MAV_CMD_DO_START_MAG_CAL
constexpr uint16_t kCmdAccept = 42425;   // MAV_CMD_DO_ACCEPT_MAG_CAL
constexpr uint16_t kCmdCancel = 42426;   // MAV_CMD_DO_CANCEL_MAG_CAL

QString failText(int status)
{
    switch (status) {
    case MAG_CAL_FAILED_ORIENTATION:
        return QObject::tr("компас стоїть не так, як задано в COMPASS_ORIENT");
    case MAG_CAL_FAILED_RADIUS:
        return QObject::tr("сила поля не та: поруч метал, магніти чи дроти з струмом, або компас несправний");
    default:
        return QObject::tr("замало положень: обертайте повільніше, кожною стороною до землі, подалі від металу");
    }
}
}

CompassCal::CompassCal(QObject *parent)
    : QObject(parent)
{
    _retry.setSingleShot(true);
    (void) connect(&_retry, &QTimer::timeout, this, [this]() {
        if (_state == StateStarting) {
            if (_tries >= kMaxTries) {
                _reason = tr("польотник не відповів на команду (3 спроби)");
                _setState(StateFailed);
                return;
            }
            _sendCommand(kCmdStart, 0, 0, 1, 0, 0);
            ++_tries;
            _retry.start(kRetryMs);
        } else if (_state == StateRebooting && !_heartbeatGap && _tries < kMaxTries) {
            // no answer and the FC never went quiet: the command was lost, send it again
            _sendCommand(MAV_CMD_PREFLIGHT_REBOOT_SHUTDOWN, 1);
            ++_tries;
            _retry.start(4000);
        }
    });
    _ticker.setInterval(1000);
    (void) connect(&_ticker, &QTimer::timeout, this, &CompassCal::_tick);
    _ticker.start();
}

void CompassCal::setVehicle(Vehicle *vehicle)
{
    _vehicle = vehicle;
    _armed = vehicle && vehicle->armed();
    if (_state == StateRebooting && vehicle) {
        _setState(StateRebooted);
    } else if (_state == StateStarting || _state == StateRunning) {
        _reason = tr("зв'язок із дроном втрачено");
        _retry.stop();
        _setState(StateFailed);
    }
    emit changed();
}

bool CompassCal::canStart() const
{
    return _vehicle && !_armed && _state != StateStarting && _state != StateRunning && _state != StateRebooting;
}

bool CompassCal::canReboot() const
{
    return _vehicle && !_armed && _state != StateStarting && _state != StateRunning && _state != StateRebooting;
}

int CompassCal::percent() const
{
    if (_mags.isEmpty()) {
        return -1;
    }
    int p = 100;
    for (const Mag &m : _mags) {
        p = std::min(p, m.reported && m.status == MAG_CAL_SUCCESS ? 100 : m.percent);
    }
    return p;
}

QVariantList CompassCal::compasses() const
{
    QVariantList l;
    for (const Mag &m : _mags) {
        QString text;
        if (m.reported && m.status == MAG_CAL_SUCCESS) {
            text = tr("якість %1 (менше — краще), зміщення %2 / %3 / %4")
                       .arg(m.fitness, 0, 'f', 1).arg(std::lround(m.ofs[0])).arg(std::lround(m.ofs[1])).arg(std::lround(m.ofs[2]));
            if (m.oldOrient != m.newOrient) {
                text += tr(" · орієнтацію змінено %1 → %2").arg(m.oldOrient).arg(m.newOrient);
            }
        } else if (m.reported) {
            text = failText(m.status);
        }
        l.append(QVariantMap{ { QStringLiteral("id"), m.id }, { QStringLiteral("percent"), m.percent },
                              { QStringLiteral("done"), m.reported }, { QStringLiteral("ok"), m.reported && m.status == MAG_CAL_SUCCESS },
                              { QStringLiteral("text"), text } });
    }
    return l;
}

int CompassCal::staleSec() const
{
    if (_state != StateRunning || !_sinceProgress.isValid()) {
        return 0;
    }
    return static_cast<int>(_sinceProgress.elapsed() / 1000);
}

QString CompassCal::statusText() const
{
    switch (_state) {
    case StateStarting:  return tr("Запускаю калібрування…");
    case StateRunning: {
        const int s = staleSec();
        if (s >= 5) {
            return tr("Обертайте дрон. Даних про хід немає %1 с (канал повільний або польотник їх не шле)").arg(s);
        }
        return tr("Обертайте дрон, доки смуга не заповниться");
    }
    case StateSuccess:   return tr("Калібрування успішне, збережено. Перезавантажте дрон, щоб воно почало діяти");
    case StateFailed:    return tr("Калібрування не вдалося: %1").arg(_reason);
    case StateCancelled: return tr("Скасовано, нічого не збережено");
    case StateRebooting: return tr("Перезавантажую польотник… зв'язок пропаде на 5–15 с");
    case StateRebooted:  return tr("Польотник перезавантажено, зв'язок є. Перевірте курс на шкалі");
    default:             return QString();
    }
}

void CompassCal::start()
{
    if (!canStart()) {
        return;
    }
    _mags.clear();
    _calMask = 0;
    _reason.clear();
    _tries = 1;
    _sinceProgress.invalidate();
    _setState(StateStarting);
    // mask 0 = every compass, no retry (a failure is shown, the pilot repeats), autosave, no delay, no reboot
    _sendCommand(kCmdStart, 0, 0, 1, 0, 0);
    _retry.start(kRetryMs);
}

void CompassCal::cancel()
{
    if (_state != StateStarting && _state != StateRunning) {
        return;
    }
    _retry.stop();
    _sendCommand(kCmdCancel);
    // a second one a moment later in case ELRS drops the first; cancelling twice is harmless
    QTimer::singleShot(800, this, [this]() { if (_state == StateCancelled) { _sendCommand(kCmdCancel); } });
    _sinceCancel.start();
    _setState(StateCancelled);
}

void CompassCal::reboot()
{
    if (!canReboot()) {
        return;
    }
    _tries = 1;
    _heartbeatGap = false;
    _sinceHeartbeat.start();
    _setState(StateRebooting);
    _sendCommand(MAV_CMD_PREFLIGHT_REBOOT_SHUTDOWN, 1);
    _retry.start(4000);
}

void CompassCal::reset()
{
    if (_state == StateStarting || _state == StateRunning || _state == StateRebooting) {
        return;
    }
    _mags.clear();
    _setState(StateIdle);
}

void CompassCal::handleMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    if (vehicle != _vehicle || message.compid != MAV_COMP_ID_AUTOPILOT1) {
        return;
    }
    switch (message.msgid) {
    case MAVLINK_MSG_ID_HEARTBEAT: {
        mavlink_heartbeat_t hb;
        mavlink_msg_heartbeat_decode(&message, &hb);
        const bool armed = (hb.base_mode & MAV_MODE_FLAG_SAFETY_ARMED) != 0;
        if (_state == StateRebooting && _sinceHeartbeat.isValid() && _sinceHeartbeat.elapsed() > 2500) {
            _heartbeatGap = true;
        }
        if (_state == StateRebooting && _heartbeatGap) {
            _retry.stop();
            _setState(StateRebooted);           // quiet, then back: it has rebooted
        }
        _sinceHeartbeat.start();
        if (armed != _armed) {
            _armed = armed;
            emit changed();
        }
        break;
    }
    case MAVLINK_MSG_ID_COMMAND_ACK: {
        mavlink_command_ack_t ack;
        mavlink_msg_command_ack_decode(&message, &ack);
        _onAck(ack);
        break;
    }
    case MAVLINK_MSG_ID_MAG_CAL_PROGRESS: {
        mavlink_mag_cal_progress_t p;
        mavlink_msg_mag_cal_progress_decode(&message, &p);
        _onProgress(p);
        break;
    }
    case MAVLINK_MSG_ID_MAG_CAL_REPORT: {
        mavlink_mag_cal_report_t r;
        mavlink_msg_mag_cal_report_decode(&message, &r);
        _onReport(r);
        break;
    }
    default:
        break;
    }
}

void CompassCal::_onAck(const mavlink_command_ack_t &ack)
{
    if (ack.command == kCmdStart && _state == StateStarting) {
        _retry.stop();
        if (ack.result == MAV_RESULT_ACCEPTED || ack.result == MAV_RESULT_IN_PROGRESS) {
            _sinceProgress.start();
            _setState(StateRunning);
        } else {
            _reason = ack.result == MAV_RESULT_TEMPORARILY_REJECTED
                          ? tr("польотник зараз не може (заармлено або калібрування вже йде)")
                          : tr("польотник відмовив (код %1)").arg(ack.result);
            _setState(StateFailed);
        }
    } else if (ack.command == MAV_CMD_PREFLIGHT_REBOOT_SHUTDOWN && _state == StateRebooting) {
        if (ack.result == MAV_RESULT_ACCEPTED) {
            _retry.stop();                      // it reboots; the next heartbeat after the gap ends the wait
        } else {
            _retry.stop();
            _reason = tr("польотник відмовив у перезавантаженні (код %1); вимкніть і ввімкніть живлення").arg(ack.result);
            _setState(StateFailed);
        }
    }
}

CompassCal::Mag &CompassCal::_mag(int id)
{
    for (Mag &m : _mags) {
        if (m.id == id) {
            return m;
        }
    }
    Mag m;
    m.id = id;
    _mags.append(m);
    std::sort(_mags.begin(), _mags.end(), [](const Mag &a, const Mag &b) { return a.id < b.id; });
    return _mag(id);
}

void CompassCal::_onProgress(const mavlink_mag_cal_progress_t &p)
{
    if (_state == StateCancelled && _sinceCancel.isValid() && _sinceCancel.elapsed() < 5000) {
        return;                                 // stragglers sent before the cancel arrived
    }
    if (_state != StateStarting && _state != StateRunning) {
        return;
    }
    if (_state == StateStarting) {
        _retry.stop();
        _setState(StateRunning);
    }
    _sinceProgress.start();
    _calMask = p.cal_mask;
    Mag &m = _mag(p.compass_id);
    if (!m.reported) {
        m.percent = p.completion_pct;
        m.status = p.cal_status;
    }
    emit changed();
}

void CompassCal::_onReport(const mavlink_mag_cal_report_t &r)
{
    if (_state != StateStarting && _state != StateRunning) {
        return;
    }
    if (_state == StateStarting) {
        _retry.stop();
        _setState(StateRunning);
    }
    _sinceProgress.start();
    _calMask = r.cal_mask;
    Mag &m = _mag(r.compass_id);
    m.reported = true;
    m.status = r.cal_status;
    m.fitness = r.fitness;
    m.ofs[0] = r.ofs_x;
    m.ofs[1] = r.ofs_y;
    m.ofs[2] = r.ofs_z;
    m.oldOrient = r.old_orientation;
    m.newOrient = r.new_orientation;
    m.autosaved = r.autosaved != 0;
    if (m.status == MAG_CAL_SUCCESS) {
        m.percent = 100;
    }

    // done when every compass in the mask has reported
    for (int id = 0; id < 8; ++id) {
        if (!(_calMask & (1 << id))) {
            continue;
        }
        const auto it = std::find_if(_mags.cbegin(), _mags.cend(), [id](const Mag &x) { return x.id == id; });
        if (it == _mags.cend() || !it->reported) {
            emit changed();
            return;
        }
    }
    bool ok = true;
    bool saved = true;
    for (const Mag &x : _mags) {
        ok = ok && x.status == MAG_CAL_SUCCESS;
        saved = saved && x.autosaved;
    }
    if (ok && !saved) {
        _sendCommand(kCmdAccept);               // autosave was asked for; accept in case it did not happen
    }
    if (ok) {
        float worst = 0;
        for (const Mag &x : _mags) {
            worst = std::max(worst, x.fitness);
        }
        QSettings s;
        s.setValue(QStringLiteral("StabK/CompassCal/fitness"), worst);
        s.setValue(QStringLiteral("StabK/CompassCal/date"), QDateTime::currentDateTime().toString(QStringLiteral("dd.MM.yyyy HH:mm")));
        _setState(StateSuccess);
        emit offsetsChanged();
    } else {
        _reason = failText(std::find_if(_mags.cbegin(), _mags.cend(), [](const Mag &x) { return x.status != MAG_CAL_SUCCESS; })->status);
        _setState(StateFailed);
    }
}

void CompassCal::_tick()
{
    if (_state == StateRunning) {
        emit changed();                         // staleSec
    }
    if (_state == StateRebooting && _sinceHeartbeat.isValid() && _sinceHeartbeat.elapsed() > 2500) {
        _heartbeatGap = true;
    }
}

void CompassCal::_setState(int state)
{
    const bool backAfterReboot = state == StateRebooted && _state != StateRebooted;
    _state = state;
    emit changed();
    if (backAfterReboot) {
        emit offsetsChanged();
    }
}

double CompassCal::lastFitness() const
{
    const QVariant v = QSettings().value(QStringLiteral("StabK/CompassCal/fitness"));
    return v.isValid() ? v.toDouble() : qQNaN();
}

QString CompassCal::lastDate() const
{
    return QSettings().value(QStringLiteral("StabK/CompassCal/date")).toString();
}

void CompassCal::_sendCommand(uint16_t command, float p1, float p2, float p3, float p4, float p5)
{
    const SharedLinkInterfacePtr link = _vehicle ? _vehicle->vehicleLinkManager()->primaryLink().lock() : nullptr;
    if (!link) {
        return;
    }
    mavlink_message_t msg{};
    mavlink_msg_command_long_pack_chan(MAVLinkProtocol::instance()->getSystemId(), MAVLinkProtocol::getComponentId(),
                                       link->mavlinkChannel(), &msg,
                                       static_cast<uint8_t>(_vehicle->id()), MAV_COMP_ID_AUTOPILOT1,
                                       command, 0, p1, p2, p3, p4, p5, 0, 0);
    (void) _vehicle->sendMessageOnLinkThreadSafe(link.get(), msg);
}
