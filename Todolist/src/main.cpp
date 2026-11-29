#include "NotebookWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Todo List"));
    app.setOrganizationName(QStringLiteral("von"));
    app.setDesktopFileName(QStringLiteral("com.von.TodoList"));
    const QIcon appIcon(QStringLiteral(":/todolist-icon.svg"));
    app.setWindowIcon(appIcon.isNull() ? QIcon::fromTheme(QStringLiteral("com.von.TodoList")) : appIcon);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("A simple Qt6 todo list window with dynamic checkboxes."));
    parser.addHelpOption();
    parser.addPositionalArgument(QStringLiteral("targets"),
                                 QStringLiteral("Optional files or directories to open in separate tabs."),
                                 QStringLiteral("[targets...]"));
    parser.process(app);

    NotebookWindow window;
    const QStringList args = parser.positionalArguments();
    window.restoreSession(args.isEmpty());
    if (!args.isEmpty()) {
        window.openNotes(args);
    }

    window.show();
    return app.exec();
}
