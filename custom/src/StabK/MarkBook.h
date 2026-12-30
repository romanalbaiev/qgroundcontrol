#pragma once

#include <QtCore/QObject>
#include <QtCore/QVariantList>

/// The pilot's own points on the ground (Roman 30.12): added by tapping the map or by typing
/// coordinates, shown on the map and over the video with their distance. They live only in the
/// app (QSettings group "StabK/Marks", part of the settings file): nothing is sent to the drone,
/// so they cost nothing on the ELRS link and do not change what the FC flies.
class MarkBook : public QObject
{
    Q_OBJECT

    /// [{name, lat, lon}]
    Q_PROPERTY(QVariantList marks READ marks NOTIFY changed)
    Q_PROPERTY(int          count READ count NOTIFY changed)
    Q_PROPERTY(int          maxCount READ maxCount CONSTANT)

public:
    explicit MarkBook(QObject *parent = nullptr);

    QVariantList marks() const;
    int count() const { return static_cast<int>(_marks.size()); }
    int maxCount() const { return kMax; }

    /// Adds a mark; an empty name becomes the next free «М<n>». Returns its index, -1 if refused.
    Q_INVOKABLE int add(double lat, double lon, const QString &name = QString());
    Q_INVOKABLE void rename(int index, const QString &name);
    Q_INVOKABLE void remove(int index);
    /// "48.12345, 35.12345" or two numbers in any of the usual separators -> {ok, lat, lon, error}
    Q_INVOKABLE QVariantMap parseCoordinates(const QString &text) const;

signals:
    void changed();

private:
    struct Mark {
        QString name;
        double lat = 0;
        double lon = 0;
    };

    static constexpr int kMax = 50;

    QString _nextName() const;
    void _save();

    QList<Mark> _marks;
};
