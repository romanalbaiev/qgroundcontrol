#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QVariantList>

class Vehicle;

/// The pilot's own packs and which one is installed now.
///
/// A pack: name, chemistry, cells, full and minimum voltage per cell, real (measured) capacity, weight.
/// The installed pack replaces BATT_CAPACITY and the cell count derived from MOT_BAT_VOLT_MAX in the
/// charge and flight-time estimates, its chemistry and limits shape the voltage-to-charge curve, and
/// its weight is added to the drone's dry mass for the efficiency estimate. Its cells and warning /
/// critical voltages are written to the FC by FcBatterySync when the pack is chosen (Roman 27.12).
/// Each arming adds a flight to the installed pack. QSettings group "StabK/Batteries".
class BatteryBook : public QObject
{
    Q_OBJECT

    /// [{name, chemistry, chemistryName, cells, vFull, vMin, vWarn, vCrit, vArm, capacity, weight, flights, lastUsed}]
    Q_PROPERTY(QVariantList batteries   READ batteries   NOTIFY changed)
    Q_PROPERTY(int          activeIndex READ activeIndex WRITE setActiveIndex NOTIFY changed)   ///< -1: FC parameters
    Q_PROPERTY(QString      activeName  READ activeName  NOTIFY changed)
    Q_PROPERTY(QStringList  chemistries READ chemistries CONSTANT)

public:
    enum Chemistry { LiPo = 0, LiHV, LiIon, LiFePO4, ChemistryCount };
    Q_ENUM(Chemistry)

    explicit BatteryBook(QObject *parent = nullptr);

    QStringList chemistries() const;
    /// Typical per-cell limits of a chemistry: {full, min}, V
    Q_INVOKABLE QVariantMap defaultLimits(int chemistry) const;
    /// Resting cell voltage -> charge %, on the chemistry's curve stretched to the pack's own limits
    static double percentFromCell(int chemistry, double vMin, double vFull, double cellVolts);

    QVariantList batteries() const;
    int activeIndex() const { return _active; }
    void setActiveIndex(int index);
    QString activeName() const;

    /// Installed pack, or 0 / NaN when none is chosen (then the FC parameters are used)
    double activeCapacity() const;
    int activeCells() const;
    int activeChemistry() const;
    double activeVFull() const;
    double activeVMin() const;
    double activeVWarn() const;    ///< V per cell, NaN when no pack
    double activeVCrit() const;
    double activeVArm() const;     ///< V per cell below which the FC refuses to arm (BATT_ARM_VOLT)
    double activeWeight() const;   ///< g, 0 = unknown

    /// pack: {name, chemistry, cells, vFull, vMin, vWarn, vCrit, vArm, capacity, weight}
    Q_INVOKABLE void add(const QVariantMap &pack);
    Q_INVOKABLE void update(int index, const QVariantMap &pack);
    Q_INVOKABLE void remove(int index);

    void setVehicle(Vehicle *vehicle);

signals:
    void changed();
    void activePackChanged();   ///< the pilot chose, edited or removed the installed pack

private:
    struct Pack {
        QString name;
        int chemistry = LiPo;
        int cells = 4;
        double vFull = 4.20;
        double vMin = 3.30;
        double vWarn = 3.60;
        double vCrit = 3.50;
        double vArm = 3.70;
        int capacity = 3300;
        int weight = 0;
        int flights = 0;
        qint64 lastUsed = 0;   ///< ms since epoch, 0 = never
    };

    void _save();
    void _armedChanged(bool armed);
    static void _fromMap(Pack &p, const QVariantMap &m);

    QList<Pack> _packs;
    int _active = -1;
    QPointer<Vehicle> _vehicle;
};
