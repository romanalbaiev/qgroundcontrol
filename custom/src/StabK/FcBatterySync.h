#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QTimer>

class BatteryBook;
class FcParams;
class Vehicle;

/// Writes the installed pack's cells and voltages to the FC (queue item 17, Roman 27.12):
///   OSD_CELL_COUNT = cells, BATT_LOW_VOLT = warning x cells, BATT_CRT_VOLT = critical x cells,
///   OSD_W_AVGCELLV = warning per cell, OSD_W_BATVOLT = warning x cells,
///   MOT_BAT_VOLT_MAX = full x cells (4.2, or 4.35 for LiHV), MOT_BAT_VOLT_MIN = 3.3 x cells.
/// BATT_FS_LOW_ACT / BATT_FS_CRT_ACT are never touched.
///
/// Only when the pilot chooses or edits the installed pack, or presses "write", and only disarmed.
/// One PARAM_SET at a time, the next after the FC's PARAM_VALUE confirms the last, up to 3 tries
/// 1.5 s apart (about 70 bytes each way per parameter: nothing for the ELRS link). A value the FC
/// already holds is skipped. After connecting, the FC's values are only compared and a mismatch is
/// reported; nothing is written without the pilot's action.
class FcBatterySync : public QObject
{
    Q_OBJECT

    Q_PROPERTY(int     state      READ state      NOTIFY changed)   ///< see State
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(bool    canWrite   READ canWrite   NOTIFY changed)

public:
    enum State {
        StateNoPack = 0,    ///< no pack chosen: the FC's own values stand
        StateUnknown,       ///< the FC's values are not read yet
        StateInSync,        ///< the FC holds the pack's values
        StateMismatch,      ///< the FC holds other values (not written: armed, or found after connecting)
        StateWriting,
        StateFailed,        ///< some parameter was not confirmed
    };
    Q_ENUM(State)

    static constexpr int kRetryMs  = 1500;
    static constexpr int kMaxTries = 3;

    FcBatterySync(BatteryBook *book, FcParams *params, QObject *parent = nullptr);

    int state() const { return _state; }
    QString statusText() const;
    bool canWrite() const;

    /// Write the installed pack's values now (battery dialog button)
    Q_INVOKABLE void write();

    void setVehicle(Vehicle *vehicle);

signals:
    void changed();

private:
    struct Item { QString name; double value; };

    QList<Item> _targets() const;
    static bool _same(double a, double b);
    void _packChanged();
    void _paramsChanged();
    void _compare();
    void _next();
    void _send(const Item &item);
    void _setState(int state);

    BatteryBook *_book = nullptr;
    FcParams *_params = nullptr;
    QPointer<Vehicle> _vehicle;

    int _state = StateNoPack;
    QList<Item> _queue;             // still to write; the first one is in flight
    int _tries = 0;
    QTimer _retry;
    QStringList _failed;            // parameters not confirmed after kMaxTries
    QStringList _mismatched;
};
