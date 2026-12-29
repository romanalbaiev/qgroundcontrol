#include "CameraMedia.h"

#include "QGCLoggingCategory.h"

#include <QtConcurrent/QtConcurrentRun>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QLocale>
#include <QtCore/QSettings>
#include <QtCore/QStandardPaths>
#include <QtCore/QUrl>
#include <QtGui/QDesktopServices>

QGC_LOGGING_CATEGORY(CameraMediaLog, "BigEye.CameraMedia")

namespace {
constexpr const char *kSettingsRoot = "BigEye/Camera/mediaRoot";
constexpr const char *kSettingsSave = "BigEye/Camera/mediaSaveDir";
constexpr const char *kDefaultRoot = "\\\\192.168.144.108\\camera\\DCIM";

/// The folders the camera keeps its files in, as ArduPilot's page for these gimbals documents.
const QStringList &subFolders()
{
    static const QStringList folders{QStringLiteral("snap"), QStringLiteral("record")};
    return folders;
}

/// The host out of \\host\share\..., empty if the path is not of that shape.
QString hostOf(const QString &root)
{
    QString path = root;
    path.replace(QLatin1Char('/'), QLatin1Char('\\'));
    if (!path.startsWith(QLatin1String("\\\\"))) {
        return QString();
    }
    const QStringList parts = path.mid(2).split(QLatin1Char('\\'), Qt::SkipEmptyParts);
    return parts.isEmpty() ? QString() : parts.first();
}

/// Where a camera of this family might be sharing its card.
QStringList candidatesFor(const QString &host)
{
    const QString base = QStringLiteral("\\\\%1\\").arg(host);
    return {
        base + QStringLiteral("camera\\DCIM"),
        base + QStringLiteral("DCIM"),
        base + QStringLiteral("camera"),
        base + QStringLiteral("sdcard\\DCIM"),
        base + QStringLiteral("mmcblk0p1\\DCIM"),
        base + QStringLiteral("share\\DCIM"),
    };
}

bool looksLikeVideo(const QString &name)
{
    const QString suffix = QFileInfo(name).suffix().toLower();
    return suffix == QLatin1String("mp4") || suffix == QLatin1String("avi")
            || suffix == QLatin1String("mov") || suffix == QLatin1String("ts")
            || suffix == QLatin1String("mkv") || suffix == QLatin1String("h264")
            || suffix == QLatin1String("h265");
}
} // namespace

CameraMedia::CameraMedia(QObject *parent)
    : QAbstractListModel(parent)
    , _listWatcher(new QFutureWatcher<Listing>(this))
    , _copyWatcher(new QFutureWatcher<QString>(this))
{
    QSettings settings;
    _root = settings.value(kSettingsRoot, QString::fromLatin1(kDefaultRoot)).toString();
    _saveDir = settings.value(kSettingsSave).toString();
    if (_saveDir.isEmpty()) {
        const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
        _saveDir = QDir(pictures.isEmpty() ? QDir::homePath() : pictures)
                       .filePath(QStringLiteral("BigEye"));
    }

    (void) connect(_listWatcher, &QFutureWatcherBase::finished, this, &CameraMedia::_listDone);
    (void) connect(_copyWatcher, &QFutureWatcherBase::finished, this, &CameraMedia::_copyDone);
}

CameraMedia::~CameraMedia()
{
    _cancelled = true;
    if (_listWatcher->isRunning()) {
        _listWatcher->waitForFinished();
    }
    if (_copyWatcher->isRunning()) {
        _copyWatcher->waitForFinished();
    }
}

int CameraMedia::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : _entries.count();
}

QVariant CameraMedia::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || (index.row() < 0) || (index.row() >= _entries.count())) {
        return QVariant();
    }

    const Entry &entry = _entries.at(index.row());
    switch (role) {
    case NameRole:
        return entry.name;
    case PathRole:
        return entry.path;
    case SizeRole:
        return entry.size;
    case SizeTextRole:
        return QLocale().formattedDataSize(entry.size, 1, QLocale::DataSizeTraditionalFormat);
    case ModifiedRole:
        return entry.modified;
    case IsVideoRole:
        return entry.isVideo;
    case HaveLocalRole:
        return QFile::exists(_localPathFor(entry));
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> CameraMedia::roleNames() const
{
    return {
        {NameRole, "name"},
        {PathRole, "path"},
        {SizeRole, "size"},
        {SizeTextRole, "sizeText"},
        {ModifiedRole, "modified"},
        {IsVideoRole, "isVideo"},
        {HaveLocalRole, "haveLocal"},
    };
}

void CameraMedia::setRoot(const QString &root)
{
    if (root == _root) {
        return;
    }
    _root = root;
    QSettings().setValue(kSettingsRoot, _root);
    emit rootChanged();
}

void CameraMedia::setSaveDir(const QString &dir)
{
    if (dir == _saveDir) {
        return;
    }
    _saveDir = dir;
    QSettings().setValue(kSettingsSave, _saveDir);
    emit saveDirChanged();
}

void CameraMedia::refresh()
{
    if (_busy) {
        return;
    }
    if (_root.isEmpty()) {
        _setError(tr("Не задано мережеву теку камери"));
        return;
    }

    _setError(QString());
    _setBusy(true);
    _listWatcher->setFuture(QtConcurrent::run(&CameraMedia::_list, _root));
}

CameraMedia::Listing CameraMedia::_list(const QString &root)
{
    Listing listing;

    // The share itself has to answer before the folders mean anything: a camera that is off
    // gives the same empty listing as one with no files on its card, and the two need telling
    // apart in the panel.
    //
    // Which name the camera shares its card under is not documented anywhere we have, and the
    // first guess (camera\DCIM, from ArduPilot's page) was refused by this one, so the likely
    // spellings are tried in turn and the one that answers is reported back (29.12.2026).
    QDir rootDir(root);
    if (!rootDir.exists()) {
        const QString host = hostOf(root);
        bool found = false;
        if (!host.isEmpty()) {
            for (const QString &candidate : candidatesFor(host)) {
                if (candidate == root) {
                    continue;
                }
                const QDir dir(candidate);
                if (dir.exists()) {
                    rootDir = dir;
                    listing.usedRoot = candidate;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            listing.error = tr("Тека %1 недоступна. Спробувано також інші назви; "
                               "перевірте, чи ввімкнено підтримку SMB 1.0 у Windows, "
                               "або впишіть шлях самі.").arg(root);
            return listing;
        }
    }
    listing.reachable = true;

    for (const QString &folder : subFolders()) {
        const QDir dir(rootDir.filePath(folder));
        if (!dir.exists()) {
            continue;
        }
        const QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::Readable, QDir::Time);
        for (const QFileInfo &info : files) {
            Entry entry;
            entry.name = info.fileName();
            entry.path = info.absoluteFilePath();
            entry.size = info.size();
            entry.modified = info.lastModified();
            entry.isVideo = looksLikeVideo(info.fileName());
            listing.entries.append(entry);
        }
    }

    return listing;
}

void CameraMedia::_listDone()
{
    const Listing listing = _listWatcher->result();

    beginResetModel();
    _entries = listing.entries;
    endResetModel();

    if (listing.reachable != _reachable) {
        _reachable = listing.reachable;
        emit reachableChanged();
    }
    if (!listing.usedRoot.isEmpty() && (listing.usedRoot != _root)) {
        // Remember the spelling that answered, so the next run goes straight there.
        _root = listing.usedRoot;
        QSettings().setValue(kSettingsRoot, _root);
        emit rootChanged();
    }
    _setError(listing.error);
    _setBusy(false);
    emit countChanged();

    qCDebug(CameraMediaLog) << "listed" << _entries.count() << "files under" << _root
                            << "reachable" << _reachable;
}

void CameraMedia::download(int row)
{
    if ((row < 0) || (row >= _entries.count()) || _busy) {
        return;
    }
    _cancelled = false;
    _queue = {row};
    _total = 1;
    _setError(QString());
    _setBusy(true);
    _setProgress(0.0);
    _startNextCopy();
}

void CameraMedia::downloadAll()
{
    if (_busy) {
        return;
    }

    _queue.clear();
    for (int row = 0; row < _entries.count(); ++row) {
        if (!QFile::exists(_localPathFor(_entries.at(row)))) {
            _queue.append(row);
        }
    }
    if (_queue.isEmpty()) {
        return;
    }

    _cancelled = false;
    _total = _queue.count();
    _setError(QString());
    _setBusy(true);
    _setProgress(0.0);
    _startNextCopy();
}

void CameraMedia::cancel()
{
    _cancelled = true;
    _queue.clear();
}

QString CameraMedia::_localPathFor(const Entry &entry) const
{
    return QDir(_saveDir).filePath(entry.name);
}

void CameraMedia::_startNextCopy()
{
    if (_cancelled || _queue.isEmpty()) {
        _setBusy(false);
        _setProgress(0.0);
        return;
    }

    const int row = _queue.constFirst();
    const Entry entry = _entries.at(row);
    const QString target = _localPathFor(entry);
    const QString dir = _saveDir;

    _copyWatcher->setFuture(QtConcurrent::run([entry, target, dir]() -> QString {
        if (!QDir().mkpath(dir)) {
            return tr("!Не вдалося створити теку %1").arg(dir);
        }
        // A copy that was cut short must not be left looking like a finished file, so it is
        // written beside the target and only then put in place.
        const QString partial = target + QStringLiteral(".part");
        QFile::remove(partial);
        if (!QFile::copy(entry.path, partial)) {
            return tr("!Не вдалося скопіювати %1").arg(entry.name);
        }
        QFile::remove(target);
        if (!QFile::rename(partial, target)) {
            QFile::remove(partial);
            return tr("!Не вдалося зберегти %1").arg(entry.name);
        }
        return target;
    }));
}

void CameraMedia::_copyDone()
{
    const QString result = _copyWatcher->result();

    const int row = _queue.isEmpty() ? -1 : _queue.takeFirst();

    if (result.startsWith(QLatin1Char('!'))) {
        _setError(result.mid(1));
        _queue.clear();
        _setBusy(false);
        _setProgress(0.0);
        qCWarning(CameraMediaLog) << "copy failed:" << result.mid(1);
        return;
    }

    if (row >= 0) {
        const QModelIndex index = this->index(row, 0);
        emit dataChanged(index, index, {HaveLocalRole});
    }
    emit downloaded(result);

    if (_cancelled) {
        QFile::remove(result + QStringLiteral(".part"));
        _queue.clear();
    }
    if (_total > 0) {
        _setProgress(double(_total - _queue.count()) / double(_total));
    }
    _startNextCopy();
}

void CameraMedia::openSaveDir() const
{
    QDir().mkpath(_saveDir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(_saveDir));
}

void CameraMedia::_setBusy(bool busy)
{
    if (busy == _busy) {
        return;
    }
    _busy = busy;
    emit busyChanged();
}

void CameraMedia::_setError(const QString &error)
{
    if (error == _error) {
        return;
    }
    _error = error;
    emit errorChanged();
}

void CameraMedia::_setProgress(double progress)
{
    if (qFuzzyCompare(progress + 1.0, _progress + 1.0)) {
        return;
    }
    _progress = progress;
    emit progressChanged();
}
