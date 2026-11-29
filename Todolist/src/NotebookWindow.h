#pragma once

#include <QMainWindow>
#include <QStringList>

class MainWindow;
class QTabWidget;
class QTimer;

class NotebookWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit NotebookWindow(QWidget *parent = nullptr);
    void addNote(const QString &target = {});
    void restoreSession(bool createEmptyNote = true);
    void openNotes(const QStringList &paths);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void closeNote(int index);
    void attachNote(MainWindow *note);
    void scheduleSessionSave();
    bool saveSession(QString *error = nullptr) const;

    QTabWidget *m_tabs;
    QTimer *m_sessionTimer;
    bool m_restoring = false;
};
