#include "NotebookWindow.h"
#include "MainWindow.h"

#include <QCloseEvent>
#include <QFileInfo>
#include <QMenu>
#include <QSettings>
#include <QTabBar>
#include <QTabWidget>

NotebookWindow::NotebookWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_tabs(new QTabWidget(this))
{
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
    });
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
    auto *note = new MainWindow(m_tabs);
    note->setWindowFlags(Qt::Widget);
    if (!target.isEmpty()) {
        note->loadTarget(target);
    }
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
    connect(note, &MainWindow::closeNoteRequested, this, [this, note]() { closeNote(m_tabs->indexOf(note)); });
    m_tabs->setTabToolTip(index, note->currentFile());
    m_tabs->setCurrentIndex(index);
    setWindowTitle(note->windowTitle());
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

void NotebookWindow::restoreSession()
{
    QSettings settings;
    const QStringList files = settings.value(QStringLiteral("notes/openFiles")).toStringList();
    for (const QString &file : files) {
        if (QFileInfo(file).isFile()) {
            addNote(file);
        }
    }
    if (!m_tabs->count()) {
        addNote();
    }
    const int active = settings.value(QStringLiteral("notes/activeTab"), 0).toInt();
    m_tabs->setCurrentIndex(qBound(0, active, m_tabs->count() - 1));
}

void NotebookWindow::saveSession() const
{
    QStringList files;
    int active = 0;
    for (int index = 0; index < m_tabs->count(); ++index) {
        auto *note = qobject_cast<MainWindow *>(m_tabs->widget(index));
        if (!note->currentFile().isEmpty()) {
            if (index == m_tabs->currentIndex()) {
                active = files.size();
            }
            files.append(note->currentFile());
        }
    }
    QSettings settings;
    settings.setValue(QStringLiteral("notes/openFiles"), files);
    settings.setValue(QStringLiteral("notes/activeTab"), active);
    settings.sync();
}

void NotebookWindow::closeEvent(QCloseEvent *event)
{
    const int active = m_tabs->currentIndex();
    for (int index = 0; index < m_tabs->count(); ++index) {
        auto *note = qobject_cast<MainWindow *>(m_tabs->widget(index));
        m_tabs->setCurrentIndex(index);
        if (!note->prepareToClose()) {
            event->ignore();
            return;
        }
    }
    m_tabs->setCurrentIndex(active);
    saveSession();
    event->accept();
}
