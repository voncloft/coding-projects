#include "NotebookWindow.h"
#include "MainWindow.h"

#include <QCloseEvent>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMessageBox>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>

namespace {
QString sessionFilePath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("session.json"));
}
}

NotebookWindow::NotebookWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_tabs(new QTabWidget(this))
    , m_sessionTimer(new QTimer(this))
{
    m_sessionTimer->setSingleShot(true);
    m_sessionTimer->setInterval(500);
    connect(m_sessionTimer, &QTimer::timeout, this, [this]() { saveSession(); });
    resize(560, 500);
    setMinimumSize(460, 240);
    m_tabs->setObjectName(QStringLiteral("noteTabs"));
    m_tabs->setDocumentMode(true);
    m_tabs->setMovable(true);
    setCentralWidget(m_tabs);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (auto *note = qobject_cast<MainWindow *>(m_tabs->widget(index))) {
            setWindowTitle(note->windowTitle());
        }
        scheduleSessionSave();
    });
    connect(m_tabs->tabBar(), &QTabBar::tabMoved, this, [this]() { scheduleSessionSave(); });
    connect(m_tabs->tabBar(), &QTabBar::tabBarDoubleClicked, this, [this](int index) {
        if (auto *note = qobject_cast<MainWindow *>(m_tabs->widget(index))) {
            note->editTitle();
        }
    });
    m_tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabs->tabBar(), &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        const int index = m_tabs->tabBar()->tabAt(position);
        QMenu menu(this);
        menu.addAction(tr("Add Note"), this, [this]() { addNote(); });
        if (index >= 0) {
            menu.addAction(tr("Edit Note Title..."), this, [this, index]() {
                qobject_cast<MainWindow *>(m_tabs->widget(index))->editTitle();
            });
            menu.addAction(tr("Close Note"), this, [this, index]() { closeNote(index); });
        }
        menu.exec(m_tabs->tabBar()->mapToGlobal(position));
    });
}

void NotebookWindow::addNote(const QString &target)
{
    const QUrl url = QUrl::fromUserInput(target);
    const QFileInfo info(url.isLocalFile() ? url.toLocalFile() : target);
    if (!target.isEmpty() && info.isFile()) {
        for (int index = 0; index < m_tabs->count(); ++index) {
            auto *existing = qobject_cast<MainWindow *>(m_tabs->widget(index));
            if (!existing->currentFile().isEmpty()
                && QFileInfo(existing->currentFile()).canonicalFilePath() == info.canonicalFilePath()) {
                m_tabs->setCurrentIndex(index);
                return;
            }
        }
    }
    auto *note = new MainWindow(m_tabs);
    note->setWindowFlags(Qt::Widget);
    if (!target.isEmpty() && !note->loadTarget(target)) {
        delete note;
        return;
    }
    attachNote(note);
}

void NotebookWindow::openNotes(const QStringList &paths)
{
    for (const QString &path : paths) {
        addNote(path);
    }
    if (!m_tabs->count()) {
        addNote();
    }
}

void NotebookWindow::attachNote(MainWindow *note)
{
    const int index = m_tabs->addTab(note, note->noteTitle());
    connect(note, &QWidget::windowTitleChanged, this, [this, note](const QString &title) {
        const int tab = m_tabs->indexOf(note);
        if (tab >= 0) {
            m_tabs->setTabText(tab, note->noteTitle());
            m_tabs->setTabToolTip(tab, note->currentFile());
        }
        if (m_tabs->currentWidget() == note) {
            setWindowTitle(title);
        }
    });
    connect(note, &MainWindow::addNoteRequested, this, [this]() { addNote(); });
    connect(note, &MainWindow::openNotesRequested, this, &NotebookWindow::openNotes);
    connect(note, &MainWindow::documentChanged, this, &NotebookWindow::scheduleSessionSave);
    connect(note, &MainWindow::closeNoteRequested, this, [this, note]() { closeNote(m_tabs->indexOf(note)); });
    m_tabs->setTabToolTip(index, note->currentFile());
    m_tabs->setCurrentIndex(index);
    setWindowTitle(note->windowTitle());
    scheduleSessionSave();
}

void NotebookWindow::closeNote(int index)
{
    auto *note = qobject_cast<MainWindow *>(m_tabs->widget(index));
    if (!note || !note->prepareToClose()) {
        return;
    }
    m_tabs->removeTab(index);
    note->deleteLater();
    if (!m_tabs->count()) {
        addNote();
    }
    saveSession();
}

void NotebookWindow::restoreSession(bool createEmptyNote)
{
    m_restoring = true;
    m_sessionTimer->stop();
    QSettings settings;
    int active = settings.value(QStringLiteral("notes/activeTab"), 0).toInt();
    QFile session(sessionFilePath());
    if (session.open(QIODevice::ReadOnly)) {
        const QJsonObject root = QJsonDocument::fromJson(session.readAll()).object();
        if (root.value(QStringLiteral("version")).toInt() == 1) {
            active = root.value(QStringLiteral("activeTab")).toInt();
            for (const QJsonValue &value : root.value(QStringLiteral("tabs")).toArray()) {
                const QJsonObject entry = value.toObject();
                if (!entry.value(QStringLiteral("document")).isObject()) {
                    continue;
                }
                const QString file = entry.value(QStringLiteral("file")).toString();
                const bool fileExists = !file.isEmpty() && QFileInfo(file).isFile();
                const bool dirty = entry.value(QStringLiteral("dirty")).toBool();
                auto *note = new MainWindow(m_tabs);
                note->setWindowFlags(Qt::Widget);
                // Clean saved notes can reflect external edits. Drafts and pending
                // edits come from the session snapshot, including missing files.
                if (dirty || !fileExists || !note->loadTarget(file)) {
                    note->restoreDocument(entry.value(QStringLiteral("document")).toObject(),
                                          fileExists ? file : QString(), dirty || !fileExists);
                }
                attachNote(note);
            }
        }
    }
    if (!m_tabs->count()) {
        const QStringList files = settings.value(QStringLiteral("notes/openFiles")).toStringList();
        for (const QString &file : files) {
            if (QFileInfo(file).isFile()) {
                addNote(file);
            }
        }
    }
    if (!m_tabs->count() && createEmptyNote) {
        addNote();
    }
    if (m_tabs->count()) {
        m_tabs->setCurrentIndex(qBound(0, active, m_tabs->count() - 1));
    }
    m_restoring = false;
    scheduleSessionSave();
}

void NotebookWindow::scheduleSessionSave()
{
    if (!m_restoring) {
        m_sessionTimer->start();
    }
}

bool NotebookWindow::saveSession(QString *error) const
{
    if (!m_tabs->count()) {
        return true;
    }
    QJsonArray snapshots;
    QStringList files;
    int active = 0;
    for (int index = 0; index < m_tabs->count(); ++index) {
        auto *note = qobject_cast<MainWindow *>(m_tabs->widget(index));
        snapshots.append(QJsonObject{
            {QStringLiteral("file"), note->currentFile()},
            {QStringLiteral("document"), note->documentState()},
            {QStringLiteral("dirty"), note->hasUnsavedChanges()}
        });
        if (!note->currentFile().isEmpty()) {
            if (index == m_tabs->currentIndex()) {
                active = files.size();
            }
            files.append(note->currentFile());
        }
    }
    const QString path = sessionFilePath();
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        if (error) *error = tr("Could not create the notes storage folder.");
        return false;
    }
    QSaveFile session(path);
    const QByteArray contents = QJsonDocument(QJsonObject{
        {QStringLiteral("version"), 1},
        {QStringLiteral("activeTab"), m_tabs->currentIndex()},
        {QStringLiteral("tabs"), snapshots}
    }).toJson(QJsonDocument::Compact);
    if (!session.open(QIODevice::WriteOnly) || session.write(contents) != contents.size() || !session.commit()) {
        if (error) *error = session.errorString();
        return false;
    }
    for (int index = 0; index < m_tabs->count(); ++index) {
        qobject_cast<MainWindow *>(m_tabs->widget(index))->sessionSaved();
    }
    QSettings settings;
    settings.setValue(QStringLiteral("notes/openFiles"), files);
    settings.setValue(QStringLiteral("notes/activeTab"), active);
    settings.sync();
    return true;
}

void NotebookWindow::closeEvent(QCloseEvent *event)
{
    m_sessionTimer->stop();
    for (int index = 0; index < m_tabs->count(); ++index) {
        auto *note = qobject_cast<MainWindow *>(m_tabs->widget(index));
        note->flushPendingSave();
    }
    QString error;
    m_sessionTimer->stop();
    if (!saveSession(&error)) {
        QMessageBox::critical(this, tr("Could Not Save Open Notes"),
                              tr("Your notes could not be remembered for the next launch.\n%1").arg(error));
        event->ignore();
        return;
    }
    event->accept();
}
