#include "BatteryBook.h"
#include "GcsOptions.h"

#include "Vehicle.h"

#include <QtCore/QDateTime>
#include <QtCore/QLocale>
#include <QtCore/QSettings>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {
constexpr const char *kGroup = "StabK/Batteries";

struct CurvePoint { double volts; double percent; };
struct ChemistryInfo {
    const char *name;
    double vFull;
    double vMin;
    double vWarn;   ///< default warning voltage per cell (written to the FC as BATT_LOW_VOLT)
    double vCrit;   ///< default critical voltage per cell (BATT_CRT_VOLT)
    double vArm;    ///< default arming minimum per cell (BATT_ARM_VOLT)
    const CurvePoint *curve;
    int points;
};

// Resting cell voltage vs charge (approximate, pack dependent)
constexpr CurvePoint kLipo[] = {
    {3.27, 0}, {3.61, 5}, {3.69, 10}, {3.71, 15}, {3.73, 20}, {3.75, 25}, {3.77, 30},
    {3.79, 35}, {3.80, 40}, {3.82, 45}, {3.84, 50}, {3.85, 55}, {3.87, 60}, {3.91, 65},
    {3.95, 70}, {3.98, 75}, {4.02, 80}, {4.08, 85}, {4.11, 90}, {4.15, 95}, {4.20, 100},
};
// LiHV: the LiPo curve stretched to 4.35 V
constexpr CurvePoint kLihv[] = {
    {3.30, 0}, {3.68, 5}, {3.77, 10}, {3.79, 15}, {3.81, 20}, {3.84, 25}, {3.86, 30},
    {3.88, 35}, {3.89, 40}, {3.92, 45}, {3.94, 50}, {3.95, 55}, {3.97, 60}, {4.02, 65},
    {4.06, 70}, {4.10, 75}, {4.14, 80}, {4.21, 85}, {4.25, 90}, {4.29, 95}, {4.35, 100},
};
// Li-ion (NMC 18650/21700)
constexpr CurvePoint kLiion[] = {
    {2.80, 0}, {3.00, 2}, {3.20, 5}, {3.30, 10}, {3.40, 18}, {3.50, 28}, {3.60, 40},
    {3.70, 52}, {3.80, 63}, {3.90, 74}, {4.00, 84}, {4.10, 93}, {4.20, 100},
};
// LiFePO4: flat in the middle, the voltage says little between ~20 and ~90 %
constexpr CurvePoint kLifepo4[] = {
    {2.50, 0}, {2.90, 2}, {3.10, 5}, {3.20, 10}, {3.25, 20}, {3.27, 30}, {3.29, 40},
    {3.30, 50}, {3.31, 60}, {3.32, 70}, {3.33, 80}, {3.35, 90}, {3.40, 95}, {3.60, 100},
};

constexpr ChemistryInfo kChemistry[] = {
    // warning / critical: LiPo and LiHV 3.6 / 3.5 (Roman 27.12); Li-ion and LiFePO4 sag lower under load
    { "LiPo",    4.20, 3.30, 3.60, 3.50, 3.70, kLipo,    int(std::size(kLipo)) },
    { "LiHV",    4.35, 3.30, 3.60, 3.50, 3.70, kLihv,    int(std::size(kLihv)) },
    { "Li-ion",  4.20, 2.80, 3.30, 3.10, 3.40, kLiion,   int(std::size(kLiion)) },
    { "LiFePO4", 3.60, 2.50, 3.00, 2.80, 3.10, kLifepo4, int(std::size(kLifepo4)) },
};

const ChemistryInfo &chem(int c)
{
    return kChemistry[std::clamp(c, 0, int(BatteryBook::ChemistryCount) - 1)];
}
} // namespace

BatteryBook::BatteryBook(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    s.beginGroup(kGroup);
    const int n = s.beginReadArray("packs");
    for (int i = 0; i < n; ++i) {
        s.setArrayIndex(i);
        Pack p;
        QVariantMap m;
        for (const QString &key : s.childKeys()) {
            m.insert(key, s.value(key));
        }
        _fromMap(p, m);
        p.flights = std::max(0, s.value("flights", 0).toInt());
        p.lastUsed = s.value("lastUsed", 0).toLongLong();
        _packs.append(p);
    }
    s.endArray();
    _active = s.value("active", -1).toInt();
    s.endGroup();
    if (_active >= _packs.size()) {
        _active = -1;
    }
}

void BatteryBook::_fromMap(Pack &p, const QVariantMap &m)
{
    if (m.contains("name") && !m.value("name").toString().trimmed().isEmpty()) {
        p.name = m.value("name").toString().trimmed();
    }
    p.chemistry = std::clamp(m.value("chemistry", p.chemistry).toInt(), 0, int(ChemistryCount) - 1);
    p.cells = std::clamp(m.value("cells", p.cells).toInt(), 1, 14);
    const ChemistryInfo &c = chem(p.chemistry);
    p.vFull = std::clamp(m.value("vFull", c.vFull).toDouble(), 2.5, 4.5);
    p.vMin = std::clamp(m.value("vMin", c.vMin).toDouble(), 2.0, p.vFull - 0.1);
    // the critical voltage is always below the warning one
    p.vWarn = std::clamp(m.value("vWarn", c.vWarn).toDouble(), 2.2, p.vFull - 0.1);
    p.vCrit = std::clamp(m.value("vCrit", c.vCrit).toDouble(), 2.1, p.vWarn - 0.05);
    // arming needs more than the warning level, else the FC would warn right after take-off
    p.vArm = std::clamp(m.value("vArm", c.vArm).toDouble(), p.vWarn + 0.05, p.vFull);
    p.capacity = std::clamp(m.value("capacity", p.capacity).toInt(), 100, 100000);
    p.weight = std::clamp(m.value("weight", p.weight).toInt(), 0, 20000);
    // the pilot may correct or zero the arm counter (a new pack under an old name, bench arms)
    if (m.contains("flights")) {
        p.flights = std::clamp(m.value("flights").toInt(), 0, 100000);
    }
}

QStringList BatteryBook::chemistries() const
{
    QStringList l;
    for (const ChemistryInfo &c : kChemistry) {
        l.append(QString::fromLatin1(c.name));
    }
    return l;
}

QVariantMap BatteryBook::defaultLimits(int chemistry) const
{
    const ChemistryInfo &c = chem(chemistry);
    return { { QStringLiteral("vFull"), c.vFull }, { QStringLiteral("vMin"), c.vMin },
             { QStringLiteral("vWarn"), c.vWarn }, { QStringLiteral("vCrit"), c.vCrit },
             { QStringLiteral("vArm"), c.vArm } };
}

double BatteryBook::percentFromCell(int chemistry, double vMin, double vFull, double cellVolts)
{
    if (std::isnan(cellVolts) || !(vFull > vMin)) {
        return qQNaN();
    }
    const ChemistryInfo &c = chem(chemistry);
    // map the pack's own limits onto the chemistry's curve
    const double v = c.curve[0].volts + (cellVolts - vMin) / (vFull - vMin) * (c.curve[c.points - 1].volts - c.curve[0].volts);
    if (v <= c.curve[0].volts) {
        return 0;
    }
    for (int i = 1; i < c.points; ++i) {
        if (v <= c.curve[i].volts) {
            const CurvePoint &a = c.curve[i - 1];
            const CurvePoint &b = c.curve[i];
            return a.percent + (v - a.volts) / (b.volts - a.volts) * (b.percent - a.percent);
        }
    }
    return 100;
}

QVariantList BatteryBook::batteries() const
{
    QVariantList list;
    for (const Pack &p : _packs) {
        QVariantMap m;
        m[QStringLiteral("name")] = p.name;
        m[QStringLiteral("chemistry")] = p.chemistry;
        m[QStringLiteral("chemistryName")] = QString::fromLatin1(chem(p.chemistry).name);
        m[QStringLiteral("cells")] = p.cells;
        m[QStringLiteral("vFull")] = p.vFull;
        m[QStringLiteral("vMin")] = p.vMin;
        m[QStringLiteral("vWarn")] = p.vWarn;
        m[QStringLiteral("vCrit")] = p.vCrit;
        m[QStringLiteral("vArm")] = p.vArm;
        m[QStringLiteral("capacity")] = p.capacity;
        m[QStringLiteral("weight")] = p.weight;
        m[QStringLiteral("flights")] = p.flights;
        m[QStringLiteral("lastUsed")] = p.lastUsed > 0
            ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(p.lastUsed), QStringLiteral("dd.MM.yyyy"))
            : QString();
        list.append(m);
    }
    return list;
}

void BatteryBook::setActiveIndex(int index)
{
    if (index < -1 || index >= _packs.size() || index == _active) {
        return;
    }
    _active = index;
    _save();
    emit activePackChanged();
}

QString BatteryBook::activeName() const
{
    return (_active >= 0) ? _packs.at(_active).name : QString();
}

double BatteryBook::activeCapacity() const
{
    return (_active >= 0) ? _packs.at(_active).capacity : 0.0;
}

int BatteryBook::activeCells() const
{
    return (_active >= 0) ? _packs.at(_active).cells : 0;
}

int BatteryBook::activeChemistry() const
{
    return (_active >= 0) ? _packs.at(_active).chemistry : int(LiPo);
}

double BatteryBook::activeVFull() const
{
    return (_active >= 0) ? _packs.at(_active).vFull : qQNaN();
}

double BatteryBook::activeVMin() const
{
    return (_active >= 0) ? _packs.at(_active).vMin : qQNaN();
}

double BatteryBook::activeVWarn() const
{
    return (_active >= 0) ? _packs.at(_active).vWarn : qQNaN();
}

double BatteryBook::activeVCrit() const
{
    return (_active >= 0) ? _packs.at(_active).vCrit : qQNaN();
}

double BatteryBook::activeVArm() const
{
    return (_active >= 0) ? _packs.at(_active).vArm : qQNaN();
}

double BatteryBook::activeWeight() const
{
    return (_active >= 0) ? _packs.at(_active).weight : 0.0;
}

void BatteryBook::add(const QVariantMap &pack)
{
    Pack p;
    p.name = tr("Батарея %1").arg(_packs.size() + 1);
    _fromMap(p, pack);
    _packs.append(p);
    _active = static_cast<int>(_packs.size()) - 1;   // a new pack is usually the one just installed
    _save();
    emit activePackChanged();
}

void BatteryBook::update(int index, const QVariantMap &pack)
{
    if (index < 0 || index >= _packs.size()) {
        return;
    }
    _fromMap(_packs[index], pack);
    _save();
    if (index == _active) {
        emit activePackChanged();
    }
}

void BatteryBook::remove(int index)
{
    if (index < 0 || index >= _packs.size()) {
        return;
    }
    _packs.removeAt(index);
    if (_active == index) {
        _active = -1;
        _save();
        emit activePackChanged();
        return;
    } else if (_active > index) {
        --_active;
    }
    _save();
}

void BatteryBook::setVehicle(Vehicle *vehicle)
{
    if (_vehicle) {
        (void) disconnect(_vehicle, nullptr, this, nullptr);
    }
    _vehicle = vehicle;
    if (_vehicle) {
        (void) connect(_vehicle, &Vehicle::armedChanged, this, &BatteryBook::_armedChanged);
    }
}

void BatteryBook::_armedChanged(bool armed)
{
    if (!armed || _active < 0) {
        return;
    }
    Pack &p = _packs[_active];
    ++p.flights;
    p.lastUsed = QDateTime::currentMSecsSinceEpoch();
    _save();
}

void BatteryBook::_save()
{
    if (GcsOptions::importDone()) {
        return;                     // a settings file was loaded: do not overwrite it with the old copy
    }
    QSettings s;
    s.beginGroup(kGroup);
    s.remove("packs");
    s.beginWriteArray("packs", static_cast<int>(_packs.size()));
    for (int i = 0; i < _packs.size(); ++i) {
        s.setArrayIndex(i);
        const Pack &p = _packs.at(i);
        s.setValue("name", p.name);
        s.setValue("chemistry", p.chemistry);
        s.setValue("cells", p.cells);
        s.setValue("vFull", p.vFull);
        s.setValue("vMin", p.vMin);
        s.setValue("vWarn", p.vWarn);
        s.setValue("vCrit", p.vCrit);
        s.setValue("vArm", p.vArm);
        s.setValue("capacity", p.capacity);
        s.setValue("weight", p.weight);
        s.setValue("flights", p.flights);
        s.setValue("lastUsed", p.lastUsed);
    }
    s.endArray();
    s.setValue("active", _active);
    s.endGroup();
    emit changed();
}
