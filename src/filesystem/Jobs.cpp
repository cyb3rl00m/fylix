#include "Jobs.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QThread>
#include <cerrno>
#include <cstdio>
#include <cstring>

// --- Job ---------------------------------------------------------------------

Job::Job(QString title, QObject* parent) : QObject(parent), m_title(std::move(title)) {}

QString Job::title() const {
    return m_title;
}

void Job::setTitle(const QString& title) {
    m_title = title;
}

int Job::percent() const noexcept {
    return m_percent;
}

QString Job::detail() const {
    return m_detail;
}

bool Job::isFinished() const noexcept {
    return m_finished;
}

bool Job::succeeded() const noexcept {
    return m_success;
}

bool Job::wasCancelled() const noexcept {
    return m_cancelled;
}

QStringList Job::errors() const {
    return m_errors;
}

QStringList Job::results() const {
    return m_results;
}

void Job::setProgress(int percent, const QString& detail) {
    if (percent == m_percent && detail == m_detail) {
        return;
    }
    m_percent = percent;
    m_detail = detail;
    emit progressChanged();
}

void Job::finish(bool success,
                 const QStringList& errors,
                 const QStringList& results,
                 bool cancelled) {
    if (m_finished) {
        return;
    }
    m_finished = true;
    m_success = success && !cancelled;
    m_errors = errors;
    m_results = results;
    m_cancelled = cancelled;
    m_percent = 100;
    emit finished();
}

// --- TransferJob -------------------------------------------------------------

TransferJob::TransferJob(QList<FileOps::Item> items, FileOps::Mode mode, QObject* parent)
    : Job(QString(), parent), m_items(std::move(items)), m_mode(mode) {}

TransferJob::~TransferJob() {
    if (m_thread != nullptr) {
        m_cancel = true;
        m_thread->wait();
        delete m_thread;
    }
}

void TransferJob::start() {
    m_thread = QThread::create([this]() {
        m_result =
            FileOps::transfer(m_items, m_mode, m_cancel, [this](const FileOps::Progress& progress) {
                const int percent =
                    progress.totalBytes > 0
                        ? static_cast<int>(qBound(qint64(0),
                                                  progress.doneBytes * 100 / progress.totalBytes,
                                                  qint64(100)))
                        : -1;
                const QLocale locale;
                const QString detail =
                    progress.totalBytes > 0
                        ? QStringLiteral("%1 of %2")
                              .arg(locale.formattedDataSize(progress.doneBytes, 1),
                                   locale.formattedDataSize(progress.totalBytes, 1))
                        : progress.currentName;
                QMetaObject::invokeMethod(
                    this,
                    [this, percent, detail]() { setProgress(percent, detail); },
                    Qt::QueuedConnection);
            });
    });
    connect(m_thread, &QThread::finished, this, [this]() {
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
        finish(m_result.errors.isEmpty(), m_result.errors, m_result.created, m_result.cancelled);
    });
    m_thread->start();
}

void TransferJob::cancel() {
    m_cancel = true;
}

// --- DeleteJob ---------------------------------------------------------------

DeleteJob::DeleteJob(QStringList paths, QObject* parent)
    : Job(QString(), parent), m_paths(std::move(paths)) {}

DeleteJob::~DeleteJob() {
    if (m_thread != nullptr) {
        m_thread->wait();
        delete m_thread;
    }
}

void DeleteJob::start() {
    m_thread = QThread::create([this]() { m_errors = FileOps::removePermanently(m_paths); });
    connect(m_thread, &QThread::finished, this, [this]() {
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
        finish(m_errors.isEmpty(), m_errors, {}, false);
    });
    m_thread->start();
}

void DeleteJob::cancel() {
    // Deleting is quick and stopping halfway helps nobody.
}

// --- ArchiveJob --------------------------------------------------------------

namespace {
bool removeTree(const QString& path) {
    if (path.isEmpty()) {
        return true;
    }
    const QFileInfo info(path);
    if (info.isDir() && !info.isSymLink()) {
        return QDir(path).removeRecursively();
    }
    return !info.exists() && !info.isSymLink() ? true : QFile::remove(path);
}

bool renamePath(const QString& from, const QString& to) {
    return ::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0;
}

QString lastLines(const QString& output) {
    QStringList lines;
    const QStringList all = output.split(QLatin1Char('\n'));
    for (const QString& rawLine : all) {
        // Progress output uses backspaces and carriage returns.
        QString line = rawLine;
        line.remove(QLatin1Char('\b'));
        line = line.section(QLatin1Char('\r'), -1).trimmed();
        static const QRegularExpression percentOnly(QStringLiteral("^\\d+%.*$"));
        if (!line.isEmpty() && !percentOnly.match(line).hasMatch()) {
            lines.append(line);
        }
    }
    return lines.mid(qMax<qsizetype>(0, lines.size() - 4)).join(QLatin1Char('\n'));
}
} // namespace

ArchiveJob::ArchiveJob(QString title, QObject* parent) : Job(std::move(title), parent) {}

ArchiveJob* ArchiveJob::extract(const QString& archive,
                                const QString& destination,
                                Layout layout,
                                QObject* parent) {
    auto* job = new ArchiveJob(
        QStringLiteral("Extracting \"%1\"").arg(QFileInfo(archive).fileName()), parent);
    job->m_extract = true;
    job->m_archive = QFileInfo(archive).absoluteFilePath();
    job->m_destination = QDir::cleanPath(destination);
    job->m_layout = layout;
    return job;
}

ArchiveJob* ArchiveJob::compress(const QStringList& paths,
                                 const QString& archive,
                                 Archive::Format format,
                                 const QString& password,
                                 QObject* parent) {
    auto* job = new ArchiveJob(
        QStringLiteral("Compressing to \"%1\"").arg(QFileInfo(archive).fileName()), parent);
    job->m_extract = false;
    job->m_archive = QFileInfo(archive).absoluteFilePath();
    job->m_sources = paths;
    job->m_format = format;
    job->m_password = password;
    return job;
}

ArchiveJob::~ArchiveJob() {
    if (m_process != nullptr) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(3000);
    }
    if (!isFinished()) {
        cleanUp();
    }
}

void ArchiveJob::setPasswordProvider(PasswordProvider provider) {
    m_passwordProvider = std::move(provider);
}

void ArchiveJob::start() {
    if (m_extract) {
        if (!QFileInfo(m_archive).isFile()) {
            fail(QStringLiteral("The archive no longer exists."));
            return;
        }
        if (!Archive::extractCommand(m_archive, m_destination).isValid()) {
            fail(Archive::missingToolHint(m_archive));
            return;
        }
        QTemporaryDir staging(m_destination + QStringLiteral("/.fylix-extract-XXXXXX"));
        if (!staging.isValid()) {
            fail(QStringLiteral("Fylix cannot write to \"%1\": %2")
                     .arg(m_destination, staging.errorString()));
            return;
        }
        staging.setAutoRemove(false);
        m_staging = staging.path();
    } else {
        if (m_sources.isEmpty()) {
            fail(QStringLiteral("Nothing to compress."));
            return;
        }
        const QFileInfo target(m_archive);
        m_staging = target.absolutePath() +
                    QStringLiteral("/.fylix-%1-%2")
                        .arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0'))
                        .arg(target.fileName());
    }
    runProcess();
}

void ArchiveJob::runProcess() {
    if (m_extract) {
        m_command = Archive::extractCommand(m_archive, m_staging, m_password);
    } else {
        QStringList names;
        const QString directory = QFileInfo(m_sources.constFirst()).absolutePath();
        for (const QString& source : m_sources) {
            names.append(QFileInfo(source).fileName());
        }
        m_command = Archive::compressCommand(directory, names, m_staging, m_format, m_password);
    }

    if (!m_command.isValid()) {
        fail(m_extract ? Archive::missingToolHint(m_archive)
                       : QStringLiteral("No tool for %1 archives is installed.")
                             .arg(Archive::label(m_format)));
        return;
    }

    m_output.clear();
    setProgress(-1, QString());

    if (m_process != nullptr) {
        m_process->deleteLater();
    }
    m_process = new QProcess(this);
    m_process->setProgram(m_command.program);
    m_process->setArguments(m_command.arguments);
    if (!m_command.workingDirectory.isEmpty()) {
        m_process->setWorkingDirectory(m_command.workingDirectory);
    }
    // Tools must never wait for keyboard input, and English UTF-8 messages
    // keep password detection reliable without mangling file names.
    m_process->setStandardInputFile(QProcess::nullDevice());
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("LANGUAGE"), QStringLiteral("en"));
    m_process->setProcessEnvironment(environment);

    if (!m_command.standardOutputFile.isEmpty()) {
        m_process->setStandardOutputFile(m_command.standardOutputFile);
    } else {
        m_process->setProcessChannelMode(QProcess::MergedChannels);
    }

    const bool merged = m_command.standardOutputFile.isEmpty();
    const auto readOutput = [this, merged]() {
        const QString chunk = merged ? QString::fromUtf8(m_process->readAllStandardOutput())
                                     : QString::fromUtf8(m_process->readAllStandardError());
        if (m_output.size() < 256 * 1024) {
            m_output += chunk;
        }
        static const QRegularExpression percentPattern(QStringLiteral("(\\d{1,3})%"));
        int percent = -1;
        auto matches = percentPattern.globalMatch(chunk);
        while (matches.hasNext()) {
            percent = matches.next().captured(1).toInt();
        }
        if (percent >= 0 && percent <= 100) {
            setProgress(percent, detail());
        }
    };
    connect(m_process,
            merged ? &QProcess::readyReadStandardOutput : &QProcess::readyReadStandardError,
            this,
            readOutput);
    connect(m_process,
            &QProcess::finished,
            this,
            [this, readOutput](int exitCode, QProcess::ExitStatus status) {
                readOutput();
                processFinished(exitCode, status == QProcess::CrashExit);
            });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            fail(
                QStringLiteral("Could not start %1.").arg(QFileInfo(m_command.program).fileName()));
        }
    });

    m_process->start();
}

void ArchiveJob::processFinished(int exitCode, bool crashed) {
    if (m_cancelRequested) {
        cleanUp();
        finish(false, {}, {}, true);
        return;
    }

    const bool ok = !crashed && m_command.successCodes.contains(exitCode);

    if (!ok && m_extract && Archive::outputAsksForPassword(m_output) && m_passwordProvider) {
        // Start again from an empty folder with the password the user gives.
        QDir(m_staging).removeRecursively();
        QDir().mkpath(m_staging);
        const QString password =
            m_passwordProvider(QFileInfo(m_archive).fileName(), !m_password.isEmpty());
        if (password.isEmpty() || m_cancelRequested) {
            cleanUp();
            finish(false, {}, {}, true);
            return;
        }
        m_password = password;
        runProcess();
        return;
    }

    if (!ok) {
        QString message = lastLines(m_output);
        if (Archive::outputAsksForPassword(m_output)) {
            message =
                QStringLiteral("The archive is encrypted and the password is wrong or missing.");
        } else if (message.isEmpty()) {
            message = QStringLiteral("%1 stopped with exit code %2.")
                          .arg(QFileInfo(m_command.program).fileName())
                          .arg(exitCode);
        }
        fail(message);
        return;
    }

    if (m_extract) {
        finishExtraction();
        return;
    }

    const QFileInfo target(m_archive);
    const QString finalPath = target.absolutePath() + QLatin1Char('/') +
                              FileOps::uniqueName(target.absolutePath(), target.fileName());
    if (!renamePath(m_staging, finalPath)) {
        fail(QStringLiteral("Could not save \"%1\": %2")
                 .arg(QFileInfo(finalPath).fileName(),
                      QString::fromLocal8Bit(std::strerror(errno))));
        return;
    }
    m_staging.clear();
    finish(true, {}, {finalPath}, false);
}

void ArchiveJob::finishExtraction() {
    const QStringList entries = QDir(m_staging).entryList(QDir::AllEntries | QDir::NoDotAndDotDot |
                                                          QDir::Hidden | QDir::System);
    if (entries.isEmpty()) {
        fail(QStringLiteral("The archive is empty or could not be read."));
        return;
    }

    const QString base = Archive::baseName(m_archive);
    const bool singleEntry = entries.size() == 1;
    const bool hoist = singleEntry && (m_layout == Layout::Smart || entries.constFirst() == base);

    QString result;
    if (hoist) {
        const QString name = FileOps::uniqueName(m_destination, entries.constFirst());
        result = m_destination + QLatin1Char('/') + name;
        if (!renamePath(m_staging + QLatin1Char('/') + entries.constFirst(), result)) {
            fail(QString::fromLocal8Bit(std::strerror(errno)));
            return;
        }
        QDir().rmdir(m_staging);
    } else {
        result = m_destination + QLatin1Char('/') + FileOps::uniqueName(m_destination, base);
        if (!renamePath(m_staging, result)) {
            fail(QString::fromLocal8Bit(std::strerror(errno)));
            return;
        }
        QFile::setPermissions(result,
                              QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                  QFileDevice::ExeOwner | QFileDevice::ReadGroup |
                                  QFileDevice::ExeGroup | QFileDevice::ReadOther |
                                  QFileDevice::ExeOther);
    }
    m_staging.clear();
    finish(true, {}, {result}, false);
}

void ArchiveJob::fail(const QString& message) {
    cleanUp();
    finish(false, {message}, {}, false);
}

void ArchiveJob::cleanUp() {
    if (!m_staging.isEmpty()) {
        removeTree(m_staging);
        m_staging.clear();
    }
}

void ArchiveJob::cancel() {
    m_cancelRequested = true;
    if (m_process != nullptr && m_process->state() != QProcess::NotRunning) {
        m_process->kill();
    } else if (!isFinished()) {
        cleanUp();
        finish(false, {}, {}, true);
    }
}

// --- JobManager --------------------------------------------------------------

JobManager& JobManager::instance() {
    static auto* manager = new JobManager;
    return *manager;
}

void JobManager::start(Job* job) {
    job->setParent(this);
    m_jobs.append(job);
    connect(job, &Job::progressChanged, this, [this, job]() { emit jobProgress(job); });
    connect(job, &Job::finished, this, [this, job]() {
        m_jobs.removeAll(job);
        emit jobFinished(job);
        job->deleteLater();
    });
    emit jobStarted(job);
    job->start();
}

QList<Job*> JobManager::activeJobs() const {
    QList<Job*> jobs;
    for (const QPointer<Job>& job : m_jobs) {
        if (job != nullptr && !job->isFinished()) {
            jobs.append(job);
        }
    }
    return jobs;
}

void JobManager::cancelAll() {
    for (Job* job : activeJobs()) {
        job->cancel();
    }
}

bool JobManager::waitForIdle(int timeoutMs) {
    QDeadlineTimer deadline(timeoutMs);
    while (!activeJobs().isEmpty() && !deadline.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(1);
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    return activeJobs().isEmpty();
}
