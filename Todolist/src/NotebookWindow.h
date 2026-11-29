#pragma once

#include <QMainWindow>

class MainWindow;
class QTabWidget;

class NotebookWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit NotebookWindow(QWidget *parent = nullptr);
    void addNote(const QString &target = {});
    void restoreSession();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void closeNote(int index);
    void saveSession() const;

    QTabWidget *m_tabs;
};
