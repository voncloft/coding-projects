#include "EditableLabel.h"
#include "MainWindow.h"
#include "NotebookWindow.h"
#include "TodoItemWidget.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QContextMenuEvent>
#include <QFile>
#include <QFileDialog>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QMenu>
#include <QPushButton>
#include <QProcess>
#include <QStandardPaths>
#include <QStatusBar>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTabWidget>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

class TodoListTest : public QObject
{
    Q_OBJECT

    static QByteArray readFile(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return file.readAll();
    }

    static QJsonObject document(const QString &path)
    {
        return QJsonDocument::fromJson(readFile(path)).object();
    }

    static QString fixture(QTemporaryDir &directory, const QJsonArray &items)
    {
        const QString path = directory.filePath("note.json");
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return {};
        file.write(QJsonDocument(QJsonObject{{"title", "Schedule"}, {"items", items}}).toJson());
        return path;
    }

    static QList<TodoItemWidget *> rows(MainWindow &window)
    {
        QList<TodoItemWidget *> result;
        QLayout *layout = window.findChild<QWidget *>("itemsContainer")->layout();
        for (int i = 0; i < layout->count(); ++i) {
            if (auto *row = qobject_cast<TodoItemWidget *>(layout->itemAt(i)->widget()))
                result.append(row);
        }
        return result;
    }

    static QAction *action(QObject &window, const QString &text)
    {
        for (auto *candidate : window.findChildren<QAction *>()) {
            if (candidate->text() == text)
                return candidate;
        }
        return nullptr;
    }

    static void addLabel(MainWindow &window, const QString &text)
    {
        QTimer::singleShot(0, [&]() {
            auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->setTextValue(text);
            dialog->accept();
        });
        action(window, "Add Label")->trigger();
    }

private slots:
    void nativeDragMovesLabelsAndTasks()
    {
        if (QGuiApplication::platformName() != "xcb" || QStandardPaths::findExecutable("xdotool").isEmpty())
            QSKIP("Native mouse drag check requires X11 and xdotool.");
        QTemporaryDir directory;
        const QString path = fixture(directory, {
            QJsonObject{{"type", "label"}, {"text", "8AM"}},
            QJsonObject{{"text", "clean car"}, {"completed", true}},
            QJsonObject{{"text", "clean kitchen"}, {"completed", false}},
            QJsonObject{{"type", "label"}, {"text", "10AM"}}
        });
        MainWindow window;
        window.loadTarget(path);
        window.move(60, 60);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::qWait(150);
        auto *ten = rows(window)[3];
        auto *car = rows(window)[1];
        ten->setTextCentered(true);
        auto dragRow = [&](TodoItemWidget *row, const QPoint &destination) {
            auto *handle = row->findChild<EditableLabel *>("todoText");
            const QPoint start = handle->mapToGlobal(handle->rect().center());
            QProcess mouse;
            mouse.start("xdotool", {"mousemove", QString::number(start.x()), QString::number(start.y()),
                "mousedown", "1", "sleep", "0.1",
                "mousemove", QString::number(start.x() + 18), QString::number(start.y()), "sleep", "0.2",
                "mousemove", QString::number(destination.x()), QString::number(destination.y()), "sleep", "0.2",
                "mouseup", "1"});
            QTRY_COMPARE_WITH_TIMEOUT(mouse.state(), QProcess::NotRunning, 3000);
            QCOMPARE(mouse.exitCode(), 0);
            QTest::qWait(100);
        };
        auto *first = rows(window)[0];
        dragRow(ten, first->mapToGlobal(QPoint(20, 1)));
        QCOMPARE(rows(window)[0], ten);
        // Drag the checked task above both labels, then to the bottom again.
        dragRow(car, ten->mapToGlobal(QPoint(20, 1)));
        QCOMPARE(rows(window)[0], car);
        auto *last = rows(window).constLast();
        dragRow(car, last->mapToGlobal(QPoint(20, last->height() - 1)));
        QCOMPARE(rows(window).constLast(), car);
        QVERIFY(car->isCompleted());
        QVERIFY(ten->isTextCentered());
        QTimer::singleShot(0, []() {
            auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->setTextValue("clean car edited");
            dialog->accept();
        });
        QTest::mouseDClick(car->findChild<EditableLabel *>("todoText"), Qt::LeftButton);
        QCOMPARE(car->text(), QString("clean car edited"));
        QTRY_COMPARE_WITH_TIMEOUT(document(path)["items"].toArray()[0].toObject()["text"].toString(), QString("10AM"), 2000);
        const QString screenshot = qEnvironmentVariable("TODOLIST_TEST_SCREENSHOT");
        if (!screenshot.isEmpty())
            QVERIFY(window.grab().save(screenshot));
    }

    void legacyNotesAutosaveAndReopen()
    {
        QTemporaryDir directory;
        const QString path = fixture(directory, {QJsonObject{{"text", "clean car"}, {"completed", false}},
                                                 QJsonObject{{"text", "clean kitchen"}, {"completed", true}}});
        const QByteArray original = readFile(path);
        MainWindow window;
        window.loadTarget(path);
        window.show();
        QTest::qWait(650);
        QCOMPARE(readFile(path), original); // Loading alone must not rewrite a user's file.
        QCOMPARE(rows(window).size(), 2);
        QVERIFY(!rows(window)[0]->isLabel());
        rows(window)[0]->findChild<QCheckBox *>()->click();
        rows(window)[1]->setText("clean the kitchen");
        window.findChild<EditableLabel *>("titleLabel")->setValue("Morning");
        QTRY_COMPARE_WITH_TIMEOUT(document(path)["title"].toString(), QString("Morning"), 2000);
        const auto saved = document(path)["items"].toArray();
        QVERIFY(saved[0].toObject()["completed"].toBool());
        QCOMPARE(saved[1].toObject()["text"].toString(), QString("clean the kitchen"));
        QVERIFY(!window.windowTitle().contains(" *"));
        MainWindow reopened;
        reopened.loadTarget(path);
        QCOMPARE(rows(reopened)[1]->text(), QString("clean the kitchen"));
        QVERIFY(rows(reopened)[0]->isCompleted());
    }

    void labelsMoveIndependentlyAndPreserveChecks()
    {
        QTemporaryDir directory;
        const QString path = fixture(directory, {QJsonObject{{"text", "clean car"}, {"completed", true}},
                                                 QJsonObject{{"text", "clean kitchen"}, {"completed", false}}});
        MainWindow window;
        window.loadTarget(path);
        window.show();
        addLabel(window, "8AM");
        addLabel(window, "10AM");
        QCOMPARE(rows(window).size(), 4);
        auto *eight = rows(window)[2];
        auto *ten = rows(window)[3];
        QVERIFY(eight->isLabel());
        QVERIFY(eight->findChild<QCheckBox *>()->isHidden());
        QVERIFY(eight->findChild<EditableLabel *>("todoText")->font().bold());
        // Move a label to the top, then move a checked task below the other label.
        auto *handle = eight;
        action(*handle, "Move Up")->trigger();
        action(*handle, "Move Up")->trigger();
        QCOMPARE(rows(window)[0], eight);
        QVERIFY(!action(*handle, "Move Up")->isEnabled());
        auto *car = rows(window)[1];
        auto *carHandle = car;
        action(*carHandle, "Move Down")->trigger();
        action(*carHandle, "Move Down")->trigger();
        QCOMPARE(rows(window)[2], ten);
        QCOMPARE(rows(window)[3], car);
        QVERIFY(car->isCompleted());
        QVERIFY(!action(*carHandle, "Move Down")->isEnabled());
        QTRY_COMPARE_WITH_TIMEOUT(document(path)["items"].toArray()[0].toObject()["text"].toString(), QString("8AM"), 2000);
        const auto saved = document(path)["items"].toArray();
        QCOMPARE(saved[0].toObject()["type"].toString(), QString("label"));
        QCOMPARE(saved[2].toObject()["text"].toString(), QString("10AM"));
        QVERIFY(saved[3].toObject()["completed"].toBool());
        MainWindow reopened;
        reopened.loadTarget(path);
        QVERIFY(rows(reopened)[0]->isLabel());
        QCOMPARE(rows(reopened)[3]->text(), QString("clean car"));
        // Bulk cleanup must leave headings in place.
        action(window, "Remove Checked")->trigger();
        QCOMPARE(rows(window).size(), 3);
        QCOMPARE(rows(window)[0], eight);
        QCOMPARE(rows(window)[2], ten);
        QTRY_COMPARE_WITH_TIMEOUT(document(path)["items"].toArray().size(), 3, 2000);
    }

    void closeFlushesPendingSave()
    {
        QTemporaryDir directory;
        const QString path = fixture(directory, {QJsonObject{{"text", "task"}, {"completed", false}}});
        MainWindow window;
        window.loadTarget(path);
        window.show();
        rows(window)[0]->setCompleted(true);
        QVERIFY(window.close()); // No wait for the debounce timer.
        QVERIFY(document(path)["items"].toArray()[0].toObject()["completed"].toBool());
    }

    void labelAlignmentAutosavesAndReopens()
    {
        QTemporaryDir directory;
        const QString path = fixture(directory, {
            QJsonObject{{"type", "label"}, {"text", "8AM"}},
            QJsonObject{{"type", "label"}, {"text", "10AM"}},
            QJsonObject{{"text", "clean car"}, {"completed", false}}
        });
        MainWindow window;
        window.loadTarget(path);
        auto *label = rows(window)[0]->findChild<EditableLabel *>("todoText");
        QVERIFY(label->alignment().testFlag(Qt::AlignHCenter));
        auto *center = action(*rows(window)[0], "Center Text");
        center->trigger();
        QVERIFY(!rows(window)[0]->isTextCentered());
        QVERIFY(label->alignment().testFlag(Qt::AlignLeft));
        QVERIFY(rows(window)[1]->isTextCentered());
        QTRY_COMPARE_WITH_TIMEOUT(document(path)["items"].toArray()[0].toObject()["alignment"].toString(), QString("left"), 2000);
        MainWindow reopened;
        reopened.loadTarget(path);
        QVERIFY(!rows(reopened)[0]->isTextCentered());
        QVERIFY(rows(reopened)[0]->findChild<EditableLabel *>("todoText")->alignment().testFlag(Qt::AlignLeft));
        QVERIFY(rows(reopened)[1]->isTextCentered());
        center->trigger();
        QVERIFY(label->alignment().testFlag(Qt::AlignHCenter));
        QTRY_COMPARE_WITH_TIMEOUT(document(path)["items"].toArray()[0].toObject()["alignment"].toString(), QString("center"), 2000);
    }

    void mainWindowContextMenuAddsPlainLabel()
    {
        QTemporaryDir directory;
        const QString path = fixture(directory, {});
        MainWindow window;
        window.loadTarget(path);
        window.show();
        QWidget *surface = window.findChild<QWidget *>("noteFrame");
        QTimer::singleShot(0, []() {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            QVERIFY(menu->actions().size() >= 2);
            QCOMPARE(menu->actions()[1]->text(), QString("Add Checkbox"));
            QAction *add = menu->actions()[0];
            QCOMPARE(add->text(), QString("Add Label"));
            QTimer::singleShot(0, []() {
                auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                dialog->setTextValue("8AM");
                dialog->accept();
            });
            QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(add).center());
        });
        const QPoint point = surface->rect().center();
        QContextMenuEvent event(QContextMenuEvent::Mouse, point, surface->mapToGlobal(point));
        QApplication::sendEvent(surface, &event);
        QCOMPARE(rows(window).size(), 1);
        QVERIFY(rows(window)[0]->isLabel());
        QCOMPARE(rows(window)[0]->text(), QString("8AM"));
        QVERIFY(rows(window)[0]->findChild<QCheckBox *>()->isHidden());
        QTRY_COMPARE_WITH_TIMEOUT(document(path)["items"].toArray().size(), 1, 2000);
        QCOMPARE(document(path)["items"].toArray()[0].toObject()["type"].toString(), QString("label"));
    }

    void saveFailureKeepsChangesAndPreviousFile()
    {
        QTemporaryDir directory;
        QDir(directory.path()).mkdir("available");
        const QString path = directory.filePath("available/note.json");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        const QByteArray original = R"({"title":"Fail safely","items":[{"text":"task","completed":false}]})";
        QCOMPARE(file.write(original), original.size());
        file.close();
        MainWindow window;
        window.loadTarget(path);
        window.show();
        QVERIFY(QDir(directory.path()).rename("available", "unavailable"));
        rows(window)[0]->setCompleted(true);
        QTRY_VERIFY_WITH_TIMEOUT(window.statusBar()->currentMessage().startsWith("Save failed:"), 2000);
        QVERIFY(window.windowTitle().contains(" *"));
        QCOMPARE(readFile(directory.filePath("unavailable/note.json")), original);
        QTimer::singleShot(0, []() {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->button(QMessageBox::Cancel)->click();
        });
        QVERIFY(!window.close());
        QVERIFY(window.isVisible());
        QVERIFY(QDir(directory.path()).rename("unavailable", "available"));
        action(window, "&Save")->trigger();
        QVERIFY(document(path)["items"].toArray()[0].toObject()["completed"].toBool());
        QVERIFY(!window.windowTitle().contains(" *"));
    }

    void newNoteSavesOnceThenAutosaves()
    {
        QTemporaryDir directory;
        const QString path = directory.filePath("new-note.json");
        MainWindow window;
        window.show();
        rows(window)[0]->setText("first task");
        QVERIFY(window.statusBar()->currentMessage().contains("separate file"));
        QTimer::singleShot(0, [path]() {
            auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->selectFile(path);
            QMetaObject::invokeMethod(dialog, "accept");
        });
        action(window, "&Save")->trigger();
        QVERIFY(QFile::exists(path));
        addLabel(window, "10AM");
        QTRY_COMPARE_WITH_TIMEOUT(document(path)["items"].toArray().size(), 2, 2000);
        QVERIFY(window.statusBar()->currentMessage().startsWith("Autosave on"));
    }

    void emptyNoteStaysEmptyAfterReopen()
    {
        QTemporaryDir directory;
        const QString path = fixture(directory, {});
        MainWindow window;
        window.loadTarget(path);
        QCOMPARE(rows(window).size(), 0);
        addLabel(window, "8AM");
        QTRY_COMPARE_WITH_TIMEOUT(document(path)["items"].toArray().size(), 1, 2000);
        action(*rows(window)[0], "Remove Label")->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(document(path)["items"].toArray().size(), 0, 2000);
        MainWindow reopened;
        reopened.loadTarget(path);
        QCOMPARE(rows(reopened).size(), 0);
    }

    void formattingScalesAndPersistsWithoutButtons()
    {
        QTemporaryDir directory;
        const QString path = fixture(directory, {QJsonObject{{"type", "label"}, {"text", "8AM"}}});
        NotebookWindow notebook;
        notebook.addNote(path);
        notebook.show();
        auto *window = qobject_cast<MainWindow *>(notebook.findChild<QTabWidget *>()->currentWidget());
        auto *row = rows(*window)[0];
        auto *label = row->findChild<EditableLabel *>("todoText");
        QVERIFY(window->findChildren<QPushButton *>().isEmpty());
        QVERIFY(row->isTextCentered());
        QTest::qWait(50);
        const qreal smallSize = label->font().pointSizeF();
        notebook.resize(1000, 900);
        QTRY_VERIFY(label->font().pointSizeF() > smallSize);
        QVERIFY(label->alignment().testFlag(Qt::AlignHCenter));
        QFont custom("Sans Serif", 20);
        custom.setBold(true);
        custom.setItalic(true);
        row->setTextFormat({{"font", custom.toString()}, {"color", "#123456"}});
        QTRY_COMPARE_WITH_TIMEOUT(document(path)["items"].toArray()[0].toObject()["format"].toObject()["color"].toString(), QString("#123456"), 2000);
        MainWindow reopened;
        reopened.loadTarget(path);
        auto *reopenedLabel = rows(reopened)[0]->findChild<EditableLabel *>("todoText");
        QCOMPARE(reopenedLabel->palette().color(QPalette::WindowText), QColor("#123456"));
        QVERIFY(reopenedLabel->font().italic());
        QVERIFY(reopenedLabel->font().bold());
        QCOMPARE(rows(reopened)[0]->textFormat()["font"].toString(), custom.toString());
    }

    void contextInsertionUsesClickedRowAndScrollPosition()
    {
        QTemporaryDir directory;
        QJsonArray initial;
        for (int i = 0; i < 24; ++i)
            initial.append(QJsonObject{{"text", QString("task %1").arg(i)}, {"completed", false}});
        const QString path = fixture(directory, initial);
        NotebookWindow notebook;
        notebook.addNote(path);
        notebook.resize(560, 350);
        notebook.show();
        auto *window = qobject_cast<MainWindow *>(notebook.findChild<QTabWidget *>()->currentWidget());
        auto *scroll = window->findChild<QScrollArea *>("itemsScrollArea");
        QTest::qWait(50);
        QVERIFY(scroll->verticalScrollBar()->maximum() > 0);
        for (int kind = 0; kind < 2; ++kind) {
            auto *target = rows(*window)[15];
            scroll->ensureWidgetVisible(target);
            QTest::qWait(30);
            const QString text = kind == 0 ? "10AM" : "new task";
            QTimer::singleShot(0, [kind, text]() {
                auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
                QVERIFY(menu);
                QAction *add = menu->actions()[kind];
                QCOMPARE(add->text(), kind == 0 ? QString("Add Label") : QString("Add Checkbox"));
                QTimer::singleShot(0, [text]() {
                    auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
                    QVERIFY(dialog);
                    dialog->setTextValue(text);
                    dialog->accept();
                });
                QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(add).center());
            });
            const QPoint point(10, 1);
            QContextMenuEvent event(QContextMenuEvent::Mouse, point, target->mapToGlobal(point));
            QApplication::sendEvent(target, &event);
            QCOMPARE(rows(*window)[15]->text(), text);
            QCOMPARE(rows(*window)[15]->isLabel(), kind == 0);
            QCOMPARE(rows(*window)[16], target);
        }
        QTRY_COMPARE_WITH_TIMEOUT(document(path)["items"].toArray().size(), 26, 2000);
    }

    void tabsSaveIndependentlyAndRestore()
    {
        QTemporaryDir firstDirectory;
        QTemporaryDir secondDirectory;
        const QString firstPath = fixture(firstDirectory, {QJsonObject{{"text", "first"}, {"completed", false}}});
        const QString secondPath = fixture(secondDirectory, {QJsonObject{{"text", "second"}, {"completed", false}}});
        NotebookWindow notebook;
        notebook.addNote(firstPath);
        notebook.addNote(secondPath);
        notebook.show();
        auto *tabs = notebook.findChild<QTabWidget *>();
        QCOMPARE(tabs->count(), 2);
        auto *first = qobject_cast<MainWindow *>(tabs->widget(0));
        auto *second = qobject_cast<MainWindow *>(tabs->widget(1));
        rows(*first)[0]->setText("changed first");
        rows(*second)[0]->setCompleted(true);
        tabs->setCurrentIndex(0);
        QVERIFY(notebook.close());
        QCOMPARE(document(firstPath)["items"].toArray()[0].toObject()["text"].toString(), QString("changed first"));
        QVERIFY(!document(firstPath)["items"].toArray()[0].toObject()["completed"].toBool());
        QVERIFY(document(secondPath)["items"].toArray()[0].toObject()["completed"].toBool());
        NotebookWindow restored;
        restored.restoreSession();
        auto *restoredTabs = restored.findChild<QTabWidget *>();
        QCOMPARE(restoredTabs->count(), 2);
        QCOMPARE(restoredTabs->currentIndex(), 0);
        QCOMPARE(qobject_cast<MainWindow *>(restoredTabs->widget(1))->currentFile(), secondPath);
        auto *restoredFirst = qobject_cast<MainWindow *>(restoredTabs->widget(0));
        QVERIFY(QMetaObject::invokeMethod(restoredFirst, "addNoteRequested"));
        QCOMPARE(restoredTabs->count(), 3);
        QVERIFY(qobject_cast<MainWindow *>(restoredTabs->currentWidget())->currentFile().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(restoredTabs->currentWidget(), "closeNoteRequested"));
        QCOMPARE(restoredTabs->count(), 2);
    }

    void fiveDraftNotesRestoreContentsOrderAndSelection()
    {
        NotebookWindow notebook;
        for (int index = 0; index < 5; ++index) {
            notebook.addNote();
            auto *note = qobject_cast<MainWindow *>(notebook.findChild<QTabWidget *>()->currentWidget());
            note->findChild<EditableLabel *>("titleLabel")->setValue(QString("Note %1").arg(index + 1));
            rows(*note)[0]->setText(QString("task %1").arg(index + 1));
            rows(*note)[0]->setCompleted(index % 2 == 0);
            addLabel(*note, QString("%1AM").arg(index + 7));
            rows(*note)[1]->setTextCentered(index != 2);
            rows(*note)[1]->setTextFormat({{"color", "#123456"}});
        }
        notebook.show();
        auto *tabs = notebook.findChild<QTabWidget *>();
        tabs->tabBar()->moveTab(4, 1);
        tabs->setCurrentIndex(3);
        const QString session = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath("session.json");
        QTRY_COMPARE_WITH_TIMEOUT(document(session)["tabs"].toArray().size(), 5, 2000);
        auto *first = qobject_cast<MainWindow *>(tabs->widget(0));
        rows(*first)[0]->setText("another edit while the note is already dirty");
        QTRY_COMPARE_WITH_TIMEOUT(document(session)["tabs"].toArray()[0].toObject()["document"].toObject()["items"].toArray()[0].toObject()["text"].toString(), QString("another edit while the note is already dirty"), 2000);
        QList<QJsonObject> expected;
        for (int index = 0; index < 5; ++index)
            expected.append(qobject_cast<MainWindow *>(tabs->widget(index))->documentState());
        QTimer::singleShot(0, []() {
            if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                dialog->button(QMessageBox::Cancel)->click();
        });
        QVERIFY(notebook.close());
        NotebookWindow restored;
        restored.restoreSession();
        auto *restoredTabs = restored.findChild<QTabWidget *>();
        QCOMPARE(restoredTabs->count(), 5);
        QCOMPARE(restoredTabs->currentIndex(), 3);
        for (int index = 0; index < 5; ++index) {
            auto *note = qobject_cast<MainWindow *>(restoredTabs->widget(index));
            QVERIFY(note->currentFile().isEmpty());
            QCOMPARE(note->documentState(), expected[index]);
        }
    }

    void openingMultipleFilesKeepsCurrentDraft()
    {
        QTemporaryDir directory;
        const QString first = directory.filePath("first.json");
        const QString second = directory.filePath("second.json");
        QVERIFY(QFile::rename(fixture(directory, {QJsonObject{{"text", "first file"}}}), first));
        QVERIFY(QFile::rename(fixture(directory, {QJsonObject{{"text", "second file"}}}), second));
        NotebookWindow notebook;
        notebook.addNote();
        notebook.show();
        auto *tabs = notebook.findChild<QTabWidget *>();
        auto *draft = qobject_cast<MainWindow *>(tabs->currentWidget());
        rows(*draft)[0]->setText("keep this unsaved draft");
        QTimer::singleShot(0, [&]() {
            auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->fileMode(), QFileDialog::ExistingFiles);
            dialog->setDirectory(directory.path());
            auto *names = dialog->findChild<QLineEdit *>("fileNameEdit");
            QVERIFY(names);
            names->setText(QStringLiteral("\"first.json\" \"second.json\""));
            QMetaObject::invokeMethod(dialog, "accept");
        });
        action(*draft, "&Open...")->trigger();
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(tabs->widget(0), draft);
        QCOMPARE(rows(*draft)[0]->text(), QString("keep this unsaved draft"));
        QCOMPARE(qobject_cast<MainWindow *>(tabs->widget(1))->currentFile(), first);
        QCOMPARE(qobject_cast<MainWindow *>(tabs->widget(2))->currentFile(), second);
        notebook.openNotes({first});
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(tabs->currentIndex(), 1);
    }

    void remembersSavedFolderForNewNotes()
    {
        QTemporaryDir directory;
        const QString path = directory.filePath("saved.json");
        MainWindow note;
        rows(note)[0]->setText("saved here");
        QTimer::singleShot(0, [path]() {
            auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->selectFile(path);
            QMetaObject::invokeMethod(dialog, "accept");
        });
        action(note, "&Save")->trigger();
        QCOMPARE(QSettings().value("files/lastSaveDirectory").toString(), directory.path());
        MainWindow newNote;
        for (const QString &name : {QString("&Open..."), QString("Save &As...")}) {
            QTimer::singleShot(0, [&]() {
                auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                QCOMPARE(dialog->directory().absolutePath(), directory.path());
                dialog->reject();
            });
            action(newNote, name)->trigger();
        }
        QTemporaryDir anotherDirectory;
        const QString otherPath = fixture(anotherDirectory, {QJsonObject{{"text", "other file"}}});
        MainWindow other;
        other.loadTarget(otherPath);
        rows(other)[0]->setCompleted(true);
        QTRY_VERIFY_WITH_TIMEOUT(document(otherPath)["items"].toArray()[0].toObject()["completed"].toBool(), 2000);
        QCOMPARE(QSettings().value("files/lastSaveDirectory").toString(), directory.path());
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir profile;
    qputenv("XDG_CONFIG_HOME", profile.filePath("config").toUtf8());
    qputenv("XDG_DATA_HOME", profile.filePath("data").toUtf8());
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    app.setOrganizationName("TodoListTests");
    app.setApplicationName("TodoListTests");
    TodoListTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "TodoListTest.moc"
