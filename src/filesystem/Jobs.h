#pragma once

#include "filesystem/Archive.h"
#include "filesystem/FileOperations.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <atomic>
#include <functional>

class QProcess;
class QThread;

// A long-running file operation (copy, move, extract, compress) that runs in
// the background so the window never freezes. Jobs report progress, can be
// cancelled and delete themselves after finishing.
class Job : public QObject {
    Q_OBJECT

  public:
    explicit Job(QString title, QObject* parent = nullptr);

    [[nodiscard]] QString title() const;
    void setTitle(const QString& title);
    // 0-100, or -1 while the amount of work is unknown.
    [[nodiscard]] int percent() const noexcept;
    [[nodiscard]] QString detail() const;
    [[nodiscard]] bool isFinished() const noexcept;
    [[nodiscard]] bool succeeded() const noexcept;
    [[nodiscard]] bool wasCancelled() const noexcept;
    [[nodiscard]] QStringList errors() const;
    // Paths created by the job (to select them afterwards).
    [[nodiscard]] QStringList results() const;

    virtual void start() = 0;
    virtual void cancel() = 0;

  signals:
    void progressChanged();
    void finished();

  protected:
    void setProgress(int percent, const QString& detail);
    void
    finish(bool success, const QStringList& errors, const QStringList& results, bool cancelled);

  private:
    QString m_title;
    QString m_detail;
    QStringList m_errors;
    QStringList m_results;
    int m_percent = -1;
    bool m_finished = false;
    bool m_success = false;
    bool m_cancelled = false;
};

// Copies or moves files on a worker thread.
class TransferJob final : public Job {
    Q_OBJECT

  public:
    TransferJob(QList<FileOps::Item> items, FileOps::Mode mode, QObject* parent = nullptr);
    ~TransferJob() override;

    void start() override;
    void cancel() override;

  private:
    QList<FileOps::Item> m_items;
    FileOps::Mode m_mode;
    std::atomic_bool m_cancel{false};
    QThread* m_thread = nullptr;
    FileOps::Result m_result;
};

// Permanently deletes files on a worker thread.
class DeleteJob final : public Job {
    Q_OBJECT

  public:
    explicit DeleteJob(QStringList paths, QObject* parent = nullptr);
    ~DeleteJob() override;

    void start() override;
    void cancel() override;

  private:
    QStringList m_paths;
    QStringList m_errors;
    QThread* m_thread = nullptr;
};

// Extracts or creates an archive with an external tool (see Archive).
class ArchiveJob final : public Job {
    Q_OBJECT

  public:
    enum class Layout {
        // One top-level entry is placed directly in the destination; several
        // entries get a folder named after the archive (no "photos/photos").
        Smart,
        // Always create a folder named after the archive.
        Folder,
    };

    // Asked for a password on the GUI thread; return an empty string to cancel.
    using PasswordProvider = std::function<QString(const QString& archiveName, bool wrongPassword)>;

    static ArchiveJob* extract(const QString& archive,
                               const QString& destination,
                               Layout layout,
                               QObject* parent = nullptr);
    static ArchiveJob* compress(const QStringList& paths,
                                const QString& archive,
                                Archive::Format format,
                                const QString& password = {},
                                QObject* parent = nullptr);

    ~ArchiveJob() override;

    void setPasswordProvider(PasswordProvider provider);
    void start() override;
    void cancel() override;

  private:
    explicit ArchiveJob(QString title, QObject* parent);
    void runProcess();
    void processFinished(int exitCode, bool crashed);
    void finishExtraction();
    void fail(const QString& message);
    void cleanUp();

    bool m_extract = true;
    QString m_archive;     // archive to read, or final archive path to create
    QString m_destination; // extraction folder
    Layout m_layout = Layout::Smart;
    QStringList m_sources;
    Archive::Format m_format = Archive::Format::Zip;
    QString m_password;
    PasswordProvider m_passwordProvider;

    QString m_staging; // hidden folder (extract) or file (compress) being written
    Archive::Command m_command;
    QProcess* m_process = nullptr;
    QString m_output;
    bool m_cancelRequested = false;
};

// Runs jobs and tells the window about them.
class JobManager final : public QObject {
    Q_OBJECT

  public:
    static JobManager& instance();

    // Takes ownership and starts the job immediately.
    void start(Job* job);
    [[nodiscard]] QList<Job*> activeJobs() const;
    void cancelAll();
    // For tests: processes events until every job has finished.
    bool waitForIdle(int timeoutMs = 30000);

  signals:
    void jobStarted(Job* job);
    void jobProgress(Job* job);
    void jobFinished(Job* job);

  private:
    JobManager() = default;
    QList<QPointer<Job>> m_jobs;
};
