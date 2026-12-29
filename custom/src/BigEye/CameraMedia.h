#pragma once

#include <QtCore/QAbstractListModel>
#include <QtCore/QDateTime>
#include <QtCore/QFutureWatcher>
#include <QtCore/QList>
#include <QtCore/QString>

/// The stills and recordings sitting on the camera's own card, read over the network.
///
/// The camera shares its card: ArduPilot's own page for these gimbals documents the two folders
/// (camera/DCIM/snap for stills, camera/DCIM/record for video) and says Windows needs SMB 1.0
/// turned on to reach them. Nothing here is Topotek-specific - the share is an ordinary network
/// folder, so the files are listed and copied with plain file calls and no extra library.
///
/// Listing a share that is not answering blocks for as long as the operating system's own
/// timeout, which is tens of seconds, so every listing and every copy runs off the interface
/// thread and reports back when it is done.
///
/// Not verified on hardware yet. The ASV290G610-V on the bench may not share its card at all,
/// in which case the panel says the card is not reachable and nothing else happens.
class CameraMedia : public QAbstractListModel
{
    Q_OBJECT

    /// \\192.168.144.108\camera\DCIM, or whatever the settings hold.
    Q_PROPERTY(QString root READ root WRITE setRoot NOTIFY rootChanged)

    /// Where copies land. Pictures/BigEye by default.
    Q_PROPERTY(QString saveDir READ saveDir WRITE setSaveDir NOTIFY saveDirChanged)

    /// True while a listing or a copy is running.
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

    /// True once a listing has found the share. False before the first listing and after one
    /// that could not reach it.
    Q_PROPERTY(bool reachable READ reachable NOTIFY reachableChanged)

    /// What went wrong with the last listing or copy, for the panel to show. Empty when fine.
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

    /// How many files the last listing found.
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

    /// 0 .. 1 while a copy runs.
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        PathRole,
        SizeRole,
        SizeTextRole,
        ModifiedRole,
        IsVideoRole,
        HaveLocalRole,
    };

    explicit CameraMedia(QObject *parent = nullptr);
    ~CameraMedia() override;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString root() const { return _root; }
    void setRoot(const QString &root);
    QString saveDir() const { return _saveDir; }
    void setSaveDir(const QString &dir);
    bool busy() const { return _busy; }
    bool reachable() const { return _reachable; }
    QString error() const { return _error; }
    double progress() const { return _progress; }

    /// Read the two folders again. Does nothing while busy.
    Q_INVOKABLE void refresh();

    /// Copy one listed file into saveDir.
    Q_INVOKABLE void download(int row);

    /// Copy every listed file that is not already here.
    Q_INVOKABLE void downloadAll();

    /// Stop a copy that is running. A part-written file is removed.
    Q_INVOKABLE void cancel();

    /// Open saveDir in the system's file browser.
    Q_INVOKABLE void openSaveDir() const;

signals:
    void rootChanged();
    void saveDirChanged();
    void busyChanged();
    void reachableChanged();
    void errorChanged();
    void countChanged();
    void progressChanged();

    /// One file finished copying, with where it landed.
    void downloaded(const QString &localPath);

private slots:
    void _listDone();
    void _copyDone();

private:
    struct Entry {
        QString name;
        QString path;
        qint64 size = 0;
        QDateTime modified;
        bool isVideo = false;
    };

    struct Listing {
        QList<Entry> entries;
        bool reachable = false;
        QString error;
        QString usedRoot;       ///< the spelling that answered, when it was not the one asked for
    };

    static Listing _list(const QString &root);
    void _setBusy(bool busy);
    void _setError(const QString &error);
    void _setProgress(double progress);
    void _startNextCopy();
    QString _localPathFor(const Entry &entry) const;

    QList<Entry> _entries;
    QList<int> _queue;                  // rows still to copy
    int _total = 0;                     // how many this run started with, for the progress
    QString _root;
    QString _saveDir;
    QString _error;
    bool _busy = false;
    bool _reachable = false;
    bool _cancelled = false;
    double _progress = 0.0;

    QFutureWatcher<Listing> *_listWatcher = nullptr;
    QFutureWatcher<QString> *_copyWatcher = nullptr;
};
