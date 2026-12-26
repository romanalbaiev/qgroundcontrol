#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>

#include "MAVLinkLib.h"

class Vehicle;
class BatteryBook;

/// FR-22.1: flight optimality indicator + per-motor outputs ("ОБЕРТИ").
///
/// Load       = output of the most loaded motor (SERVO_OUTPUT_RAW), or RPM / max RPM when ESC telemetry exists.
/// Efficiency = actual g/W (estimated thrust / electrical power) relative to the motor+prop passport g/W
///              at the same per-motor thrust. Thrust ≈ mass / (cos roll · cos pitch),
///              mass = dry mass + installed pack (BatteryBook).
/// Zones: green  load ≤ loadGreen  and eff ≥ effGreen
///        yellow load ≤ loadYellow and eff ≥ effYellow
///        red    otherwise
/// All limits are settings kept in QSettings; they are proposals until checked on the bench.
class FlightEfficiency : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool         available       READ available      NOTIFY updated)
    Q_PROPERTY(int          zone            READ zone           NOTIFY updated)   ///< -1 unknown, 0 green, 1 yellow, 2 red
    Q_PROPERTY(double       load            READ load           NOTIFY updated)   ///< 0..100 %
    Q_PROPERTY(double       efficiency      READ efficiency     NOTIFY updated)   ///< % of passport g/W, NaN if unknown
    Q_PROPERTY(double       power           READ power          NOTIFY updated)   ///< W, NaN if no current sensor
    Q_PROPERTY(QVariantList motorOutputs    READ motorOutputs   NOTIFY updated)   ///< % per motor
    Q_PROPERTY(QVariantList motorRpm        READ motorRpm       NOTIFY updated)   ///< rpm per motor (empty without ESC telemetry)
    Q_PROPERTY(QString      reason          READ reason         NOTIFY updated)

    Q_PROPERTY(double  massG        READ massG        WRITE setMassG        NOTIFY settingsChanged)   ///< drone without battery, g
    Q_PROPERTY(double  totalMassG   READ totalMassG   NOTIFY settingsChanged)   ///< + installed pack, g (0 = unknown)
    Q_PROPERTY(int     motorCount   READ motorCount   WRITE setMotorCount   NOTIFY settingsChanged)
    Q_PROPERTY(double  maxRpm       READ maxRpm       WRITE setMaxRpm       NOTIFY settingsChanged)
    Q_PROPERTY(double  loadGreen    READ loadGreen    WRITE setLoadGreen    NOTIFY settingsChanged)
    Q_PROPERTY(double  loadYellow   READ loadYellow   WRITE setLoadYellow   NOTIFY settingsChanged)
    Q_PROPERTY(double  effGreen     READ effGreen     WRITE setEffGreen     NOTIFY settingsChanged)
    Q_PROPERTY(double  effYellow    READ effYellow    WRITE setEffYellow    NOTIFY settingsChanged)
    Q_PROPERTY(QString passport     READ passport     WRITE setPassport     NOTIFY settingsChanged) ///< active prop: "thrust_g:g_per_W; ..." per motor
    Q_PROPERTY(int         propIndex READ propIndex  WRITE setPropIndex   NOTIFY settingsChanged) ///< active prop entry, 0..kPropCount-1
    Q_PROPERTY(QStringList propNames READ propNames  NOTIFY settingsChanged)  ///< display names of the entries ("Пропелер N" when empty)
    Q_PROPERTY(QString     propName  READ propName   WRITE setPropName    NOTIFY settingsChanged) ///< name of the active entry

public:
    explicit FlightEfficiency(QObject *parent = nullptr);

    bool available() const { return _available; }
    int zone() const { return _zone; }
    double load() const { return _load; }
    double efficiency() const { return _eff; }
    double power() const { return _power; }
    QVariantList motorOutputs() const { return _outputs; }
    QVariantList motorRpm() const { return _rpm; }
    QString reason() const { return _reason; }

    double massG() const { return _massG; }
    double totalMassG() const;
    void setBatteryBook(BatteryBook *book);
    int motorCount() const { return _motorCount; }
    double maxRpm() const { return _props[_propIndex].maxRpm; }
    double loadGreen() const { return _loadGreen; }
    double loadYellow() const { return _loadYellow; }
    double effGreen() const { return _effGreen; }
    double effYellow() const { return _effYellow; }
    QString passport() const { return _props[_propIndex].passport; }
    int propIndex() const { return _propIndex; }
    QStringList propNames() const;
    QString propName() const { return _props[_propIndex].name; }

    void setMassG(double v);
    void setMotorCount(int v);
    void setMaxRpm(double v);
    void setLoadGreen(double v);
    void setLoadYellow(double v);
    void setEffGreen(double v);
    void setEffYellow(double v);
    void setPassport(const QString &v);
    void setPropIndex(int v);
    void setPropName(const QString &v);

    static constexpr int kPropCount = 3;

    /// Passport g/W at a per-motor thrust (linear interpolation, clamped). NaN if no passport.
    double passportGpw(double thrustPerMotorG) const;

    void handleMessage(Vehicle *vehicle, const mavlink_message_t &message);

signals:
    void updated();
    void settingsChanged();

private slots:
    void _recompute();

private:
    void _save();
    void _parsePassport();

    bool _available = false;
    int _zone = -1;
    double _load = 0;
    double _eff = qQNaN();
    double _power = qQNaN();
    QVariantList _outputs;
    QVariantList _rpm;
    QString _reason;

    double _roll = 0;
    double _pitch = 0;
    double _voltage = qQNaN();
    double _current = qQNaN();
    QList<double> _outPct;
    QList<double> _rpmRaw;
    QElapsedTimer _lastOutputs;
    QElapsedTimer _lastRpm;
    QTimer _timer;

    double _massG = 0;
    BatteryBook *_book = nullptr;
    int _motorCount = 4;
    double _loadGreen = 60;
    double _loadYellow = 80;
    double _effGreen = 90;
    double _effYellow = 75;
    struct Prop {
        QString name;
        QString passport;   ///< "thrust_g:g_per_W; ..." per motor, empty = no passport (efficiency not shown)
        double  maxRpm = 0;
    };
    Prop _props[kPropCount];
    int _propIndex = 0;
    QList<QPair<double, double>> _passportPts;   ///< parsed passport of the active entry
};
