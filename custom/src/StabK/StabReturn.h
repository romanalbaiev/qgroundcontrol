#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QTimer>

#include "MAVLinkLib.h"

class Vehicle;
class FcParams;

/// Return on radio loss, the app side (queue item 20, claude/povernennia-protokol-ta-vymohy-gcs.md):
/// stabret.lua / stabland.lua on the FC do the flying; the app shows their state and edits two of
/// their parameters.
///
/// - RET_ST (NAMED_VALUE_FLOAT, component 1, every 5 s): units = home (0 none, 1 rough, 2 fixed),
///   tens = SF switch (1 return, 0 land), hundreds = phase (1 RTL, 2 by compass, 3 hovering).
/// - STATUSTEXT of the scripts: one toast each, with a level; "Пульт є: клацни режим" stays on
///   screen until the phase is back to 0.
/// - RET_ALT and SLND_ALT_MAX: read once after connecting (FcParams, at most 3 tries), written only
///   disarmed, one PARAM_SET with up to 3 tries, confirmed by PARAM_VALUE. Never cyclic (ELRS).
/// The app sends nothing during a return.
class StabReturn : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool    seen        READ seen        NOTIFY changed)   ///< RET_ST came at least once on this connection
    Q_PROPERTY(bool    fresh       READ fresh       NOTIFY changed)   ///< RET_ST in the last 15 s
    Q_PROPERTY(int     ageSec      READ ageSec      NOTIFY changed)
    Q_PROPERTY(int     home        READ home        NOTIFY changed)   ///< 0 / 1 / 2, -1 unknown
    Q_PROPERTY(int     sf          READ sf          NOTIFY changed)   ///< 1 return, 0 land, -1 unknown
    Q_PROPERTY(int     phase       READ phase       NOTIFY changed)   ///< 0 none, 1 RTL, 2 by compass, 3 hovering
    Q_PROPERTY(QString homeText    READ homeText    NOTIFY changed)
    Q_PROPERTY(int     homeLevel   READ homeLevel   NOTIFY changed)   ///< 0 plain, 1 yellow, 2 green, -1 stale
    Q_PROPERTY(QString sfText      READ sfText      NOTIFY changed)
    Q_PROPERTY(int     sfLevel     READ sfLevel     NOTIFY changed)   ///< 0 plain, 1 yellow, -1 stale
    Q_PROPERTY(QString phaseText   READ phaseText   NOTIFY changed)
    Q_PROPERTY(QString stickyText  READ stickyText  NOTIFY changed)
    Q_PROPERTY(bool    scriptMissing READ scriptMissing NOTIFY changed)   ///< no RET_ALT on the FC

    Q_PROPERTY(double  retAlt      READ retAlt      NOTIFY changed)   ///< NaN unknown
    Q_PROPERTY(double  slndAltMax  READ slndAltMax  NOTIFY changed)   ///< NaN unknown
    Q_PROPERTY(bool    slndMissing READ slndMissing NOTIFY changed)
    Q_PROPERTY(double  landAltLimit READ landAltLimit NOTIFY changed) ///< SLND_ALT_MAX or 3 m
    Q_PROPERTY(QString writeName   READ writeName   NOTIFY changed)
    Q_PROPERTY(int     writeState  READ writeState  NOTIFY changed)   ///< 0 idle, 1 writing, 2 failed, 3 done
    Q_PROPERTY(QString writeText   READ writeText   NOTIFY changed)
    Q_PROPERTY(bool    canWrite    READ canWrite    NOTIFY changed)
    Q_PROPERTY(bool    armed       READ armed       NOTIFY changed)

public:
    static constexpr int kStaleMs = 15000;
    static constexpr int kRetryMs = 1500;
    static constexpr int kMaxTries = 3;
    static constexpr double kDefaultLandAlt = 3.0;

    explicit StabReturn(FcParams *params, QObject *parent = nullptr);

    bool seen() const { return _seen; }
    bool fresh() const;
    int ageSec() const;
    int home() const { return _seen ? _home : -1; }
    int sf() const { return _seen ? _sf : -1; }
    int phase() const { return _seen ? _phase : 0; }
    QString homeText() const;
    int homeLevel() const;
    QString sfText() const;
    int sfLevel() const;
    QString phaseText() const;
    QString stickyText() const { return _sticky; }
    bool scriptMissing() const;

    double retAlt() const;
    double slndAltMax() const;
    bool slndMissing() const;
    double landAltLimit() const;
    QString writeName() const { return _writeName; }
    int writeState() const { return _writeState; }
    QString writeText() const { return _writeText; }
    bool canWrite() const { return _vehicle && !_armed && _writeState != 1; }
    bool armed() const { return _armed; }

    /// RET_ALT or SLND_ALT_MAX
    Q_INVOKABLE void write(const QString &name, double value);

    void setVehicle(Vehicle *vehicle);
    void handleMessage(Vehicle *vehicle, const mavlink_message_t &message);

    /// -1 not a stabret text, 0 plain, 1 yellow, 2 red (table in the requirements, section 3)
    static int textLevel(const QString &text);

signals:
    void changed();
    void message(const QString &text, int level);

private:
    void _send();
    void _onParams();
    void _onText(const QString &text);

    FcParams *_params = nullptr;
    Vehicle *_vehicle = nullptr;
    bool _armed = false;

    bool _seen = false;
    int _home = 0;
    int _sf = 0;
    int _phase = 0;
    QElapsedTimer _sinceSt;
    QString _sticky;
    QString _lastText;
    QElapsedTimer _textAge;

    QString _writeName;
    double _writeValue = 0;
    int _writeState = 0;
    int _tries = 0;
    QString _writeText;
    QTimer _retry;
    QTimer _ticker;
    bool _askedEarly = false;       ///< RET_ALT / SLND_ALT_MAX asked right after connecting
    bool _noAnswer = false;
    QElapsedTimer _askAge;         ///< ... and 10 s later still not there: the scripts are not on the FC
};
