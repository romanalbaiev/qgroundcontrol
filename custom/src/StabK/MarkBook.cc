#include "MarkBook.h"
#include "GcsOptions.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>

#include <cmath>

namespace {
constexpr const char *kGroup = "StabK/Marks";
} // namespace

MarkBook::MarkBook(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    s.beginGroup(kGroup);
    const int n = s.beginReadArray("marks");
    for (int i = 0; i < n && i < kMax; ++i) {
        s.setArrayIndex(i);
        Mark m;
        m.name = s.value("name").toString();
        m.lat = s.value("lat").toDouble();
        m.lon = s.value("lon").toDouble();
        if (std::isfinite(m.lat) && std::isfinite(m.lon) && std::fabs(m.lat) <= 90 && std::fabs(m.lon) <= 180) {
            _marks.append(m);
        }
    }
    s.endArray();
    s.endGroup();
}

QVariantList MarkBook::marks() const
{
    QVariantList list;
    for (const Mark &m : _marks) {
        list.append(QVariantMap { { "name", m.name }, { "lat", m.lat }, { "lon", m.lon } });
    }
    return list;
}

QString MarkBook::_nextName() const
{
    for (int n = 1;; ++n) {
        const QString name = tr("М%1").arg(n);
        bool used = false;
        for (const Mark &m : _marks) {
            used = used || m.name == name;
        }
        if (!used) {
            return name;
        }
    }
}

int MarkBook::add(double lat, double lon, const QString &name)
{
    if (_marks.size() >= kMax || !std::isfinite(lat) || !std::isfinite(lon) || std::fabs(lat) > 90 || std::fabs(lon) > 180) {
        return -1;
    }
    Mark m;
    m.name = name.trimmed().isEmpty() ? _nextName() : name.trimmed().left(20);
    m.lat = lat;
    m.lon = lon;
    _marks.append(m);
    _save();
    return static_cast<int>(_marks.size()) - 1;
}

void MarkBook::rename(int index, const QString &name)
{
    if (index < 0 || index >= _marks.size()) {
        return;
    }
    const QString t = name.trimmed().left(20);
    _marks[index].name = t.isEmpty() ? _nextName() : t;
    _save();
}

void MarkBook::remove(int index)
{
    if (index < 0 || index >= _marks.size()) {
        return;
    }
    _marks.removeAt(index);
    _save();
}

QVariantMap MarkBook::parseCoordinates(const QString &text) const
{
    // Decimal degrees as copied from maps: "48.4567, 35.0123", "48,4567 35,0123", "48.4567;35.0123"
    static const QRegularExpression num(QStringLiteral("-?\\d+(?:[.,]\\d+)?"));
    QList<double> values;
    QString t = text;
    // "48.1, 35.2": the comma after a number is a separator; a comma between digits is a decimal mark
    auto it = num.globalMatch(t);
    while (it.hasNext()) {
        values.append(it.next().captured(0).replace(QLatin1Char(','), QLatin1Char('.')).toDouble());
    }
    QVariantMap r;
    if (values.size() != 2) {
        r["ok"] = false;
        r["error"] = tr("Потрібно два числа: широта і довгота, напр. 48.45671, 35.01234");
        return r;
    }
    const double lat = values[0], lon = values[1];
    if (std::fabs(lat) > 90 || std::fabs(lon) > 180) {
        r["ok"] = false;
        r["error"] = tr("Широта від −90 до 90, довгота від −180 до 180");
        return r;
    }
    r["ok"] = true;
    r["lat"] = lat;
    r["lon"] = lon;
    return r;
}

void MarkBook::_save()
{
    if (GcsOptions::importDone()) {
        emit changed();
        return;                     // a settings file was loaded: do not overwrite it with the old copy
    }
    QSettings s;
    s.beginGroup(kGroup);
    s.remove("marks");
    s.beginWriteArray("marks", static_cast<int>(_marks.size()));
    for (int i = 0; i < _marks.size(); ++i) {
        s.setArrayIndex(i);
        s.setValue("name", _marks[i].name);
        s.setValue("lat", _marks[i].lat);
        s.setValue("lon", _marks[i].lon);
    }
    s.endArray();
    s.endGroup();
    emit changed();
}
