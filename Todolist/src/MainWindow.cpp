#include "EditableLabel.h"
#include "MainWindow.h"
#include "TodoItemWidget.h"

#include <QAction>
#include <QColorDialog>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QMenuBar>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QScreen>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QShowEvent>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QResizeEvent>
#include <QtMath>

namespace {

QString sanitizedFileName(QString text)
{
    text = text.trimmed();
    if (text.isEmpty()) {
        return QStringLiteral("Todo List");
    }

    text.replace(QRegularExpression(QStringLiteral(R"([\\/:*?"<>|]+)")), QStringLiteral("_"));
    return text.left(64);
}

QString targetToLocalPath(const QString &target)
{
    const QUrl url = QUrl::fromUserInput(target);
    if (url.isValid() && url.isLocalFile()) {
        return url.toLocalFile();
    }

    return target;
}

QString colorHex(const QColor &color)
{
    return color.name(QColor::HexRgb);
}

QString normalizedJsonSavePath(QString path)
{
    if (path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
        return path;
    }

    return path + QStringLiteral(".json");
}

QColor readableButtonText(const QColor &background)
{
    return background.lightnessF() > 0.6 ? QColor(QStringLiteral("#1f1a16"))
                                         : QColor(QStringLiteral("#fffdf7"));
}

QString cssColor(const QColor &color)
{
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(color.alpha());
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_noteFrame(nullptr)
    , m_titleLabel(nullptr)
    , m_itemsScrollArea(nullptr)
    , m_itemsWidget(nullptr)
    , m_noteLayout(nullptr)
    , m_itemsLayout(nullptr)
    , m_dropIndicator(nullptr)
    , m_autosaveTimer(new QTimer(this))
{
    m_autosaveTimer->setSingleShot(true);
    m_autosaveTimer->setInterval(500);
    connect(m_autosaveTimer, &QTimer::timeout, this, &MainWindow::autosave);
    setupUi();
    setupMenus();
    loadDefaultTheme();
    newList(false);
}

bool MainWindow::loadTarget(const QString &target)
{
    const QString localPath = targetToLocalPath(target);
    if (localPath.isEmpty()) {
        return false;
    }

    const QFileInfo info(localPath);
    if (info.exists() && info.isFile()) {
        return loadFromFile(info.absoluteFilePath());
    }

    if (info.exists() && info.isDir()) {
        m_suggestedDirectory = info.absoluteFilePath();
        updateStatusMessage(tr("New note. Separate files will save in %1").arg(m_suggestedDirectory));
        return true;
    }
    return false;
}

QString MainWindow::currentFile() const
{
    return m_currentFile;
}

QString MainWindow::noteTitle() const
{
    return displayTitle() + (m_dirty && !m_currentFile.isEmpty() ? QStringLiteral(" *") : QString());
}

bool MainWindow::prepareToClose()
{
    return maybeSave();
}

void MainWindow::editTitle()
{
    m_titleLabel->beginEditing();
}

bool MainWindow::hasUnsavedChanges() const
{
    return m_dirty;
}

void MainWindow::flushPendingSave()
{
    m_autosaveTimer->stop();
    autosave();
}

void MainWindow::sessionSaved()
{
    if (m_currentFile.isEmpty()) {
        updateStatusMessage(tr("Saved automatically with your open notes. Save As creates a separate file."));
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!maybeSave()) {
        event->ignore();
        return;
    }

    event->accept();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_itemsWidget && watched != m_itemsScrollArea->viewport()) {
        return QMainWindow::eventFilter(watched, event);
    }
    if (event->type() == QEvent::DragLeave) {
        m_dropIndicator->hide();
        return true;
    }
    if (event->type() != QEvent::DragEnter && event->type() != QEvent::DragMove
        && event->type() != QEvent::Drop) {
        return QMainWindow::eventFilter(watched, event);
    }

    auto *dropEvent = static_cast<QDropEvent *>(event);
    auto *item = qobject_cast<TodoItemWidget *>(dropEvent->source());
    if (!m_items.contains(item) || !dropEvent->mimeData()->hasFormat("application/x-von-todo-row")) {
        m_dropIndicator->hide();
        dropEvent->ignore();
        return true;
    }

    auto *surface = static_cast<QWidget *>(watched);
    const QPoint globalPosition = surface->mapToGlobal(dropEvent->position().toPoint());
    const int insertion = insertionIndexAt(globalPosition);
    dropEvent->setDropAction(Qt::MoveAction);
    dropEvent->accept();

    if (event->type() == QEvent::Drop) {
        m_dropIndicator->hide();
        const int source = m_items.indexOf(item);
        moveItem(item, insertion > source ? insertion - 1 : insertion);
    } else {
        const int y = insertion < m_items.size()
            ? m_items[insertion]->geometry().top() - 3
            : m_items.constLast()->geometry().bottom() + 1;
        m_dropIndicator->setGeometry(0, qMax(0, y), m_itemsWidget->width(), 3);
        m_dropIndicator->show();
        m_dropIndicator->raise();

        // Keep long notes scrollable while a row is dragged near the viewport edge.
        const QPoint viewportPosition = m_itemsScrollArea->viewport()->mapFromGlobal(globalPosition);
        auto *scrollBar = m_itemsScrollArea->verticalScrollBar();
        if (viewportPosition.y() < 28) {
            scrollBar->setValue(scrollBar->value() - 16);
        } else if (viewportPosition.y() > m_itemsScrollArea->viewport()->height() - 28) {
            scrollBar->setValue(scrollBar->value() + 16);
        }
    }
    return true;
}

int MainWindow::insertionIndexAt(const QPoint &globalPosition) const
{
    const int y = m_itemsWidget->mapFromGlobal(globalPosition).y();
    int insertion = 0;
    while (insertion < m_items.size() && y >= m_items[insertion]->geometry().center().y()) {
        ++insertion;
    }
    return insertion;
}

void MainWindow::showRowContextMenu(const QPoint &globalPosition, TodoItemWidget *item)
{
    const int insertion = insertionIndexAt(globalPosition);
    QMenu menu(this);
    auto *labelAction = menu.addAction(tr("Add Label"));
    auto *checkboxAction = menu.addAction(tr("Add Checkbox"));
    if (item) {
        menu.addSeparator();
        menu.addActions(item->actions());
    }
    menu.addSeparator();
    menu.addAction(tr("Color Scheme and Fonts..."), this, &MainWindow::openFormatDialog);
    menu.addAction(tr("Add Note"), this, &MainWindow::addNoteRequested);
    menu.addAction(tr("Close Note"), this, &MainWindow::closeNoteRequested);
    auto *listMenu = menu.addMenu(tr("List"));
    for (QAction *action : menuBar()->actions()) {
        if (QMenu *submenu = action->menu()) {
            listMenu->addActions(submenu->actions());
            listMenu->addSeparator();
        }
    }
    QAction *selected = menu.exec(globalPosition);
    if (selected == labelAction || selected == checkboxAction) {
        addItem({}, false, true, selected == labelAction, insertion);
    }
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    applyScale();

    if (m_pendingResizeToFitItems) {
        QTimer::singleShot(0, this, &MainWindow::resizeWindowToFitItems);
    }
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);

    if (m_pendingResizeToFitItems) {
        QTimer::singleShot(0, this, &MainWindow::resizeWindowToFitItems);
    }
}

void MainWindow::setupUi()
{
    resize(560, 460);
    setMinimumWidth(460);
    setMinimumHeight(220);

    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("deskSurface"));
    auto *rootLayout = new QVBoxLayout(central);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    m_noteFrame = new QFrame(central);
    m_noteFrame->setObjectName(QStringLiteral("noteFrame"));
    m_noteFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    m_noteLayout = new QVBoxLayout(m_noteFrame);
    m_noteLayout->setContentsMargins(18, 18, 18, 18);
    m_noteLayout->setSpacing(14);

    m_titleLabel = new EditableLabel(tr("Editable Title"), m_noteFrame);
    m_titleLabel->setObjectName(QStringLiteral("titleLabel"));
    m_titleLabel->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
    m_titleLabel->setEditDialogTitle(tr("Edit Title"));
    m_titleLabel->setEditFieldLabel(tr("List title:"));
    m_titleLabel->setToolTip(tr("Double-click to edit the title"));

    m_itemsScrollArea = new QScrollArea(m_noteFrame);
    m_itemsScrollArea->setObjectName(QStringLiteral("itemsScrollArea"));
    m_itemsScrollArea->setWidgetResizable(true);
    m_itemsScrollArea->setSizeAdjustPolicy(QAbstractScrollArea::AdjustToContents);
    m_itemsScrollArea->setFrameShape(QFrame::NoFrame);
    m_itemsScrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_itemsScrollArea->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    m_itemsWidget = new QWidget(m_itemsScrollArea);
    m_itemsWidget->setObjectName(QStringLiteral("itemsContainer"));
    m_itemsWidget->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    m_itemsLayout = new QVBoxLayout(m_itemsWidget);
    m_itemsLayout->setContentsMargins(0, 4, 0, 4);
    m_itemsLayout->setSpacing(10);
    m_itemsLayout->addStretch();

    m_dropIndicator = new QFrame(m_itemsWidget);
    m_dropIndicator->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_dropIndicator->hide();
    m_itemsWidget->setAcceptDrops(true);
    m_itemsWidget->installEventFilter(this);
    m_itemsScrollArea->viewport()->setAcceptDrops(true);
    m_itemsScrollArea->viewport()->installEventFilter(this);

    m_itemsScrollArea->setWidget(m_itemsWidget);

    m_noteLayout->addWidget(m_titleLabel);
    m_noteLayout->addWidget(m_itemsScrollArea, 1);

    rootLayout->addWidget(m_noteFrame, 1);

    setCentralWidget(central);
    statusBar();
    statusBar()->setSizeGripEnabled(false);

    connect(m_titleLabel, &EditableLabel::valueChanged, this, [this]() {
        markDirty();
        updateWindowTitle();
    });

    applyTheme();
    applyScale();
}

void MainWindow::setupMenus()
{
    auto *fileMenu = menuBar()->addMenu(tr("&File"));

    auto *newAction = fileMenu->addAction(tr("&New"));
    newAction->setShortcut(QKeySequence::New);
    connect(newAction, &QAction::triggered, this, [this]() {
        newList(true);
    });

    auto *openAction = fileMenu->addAction(tr("&Open..."));
    openAction->setShortcut(QKeySequence::Open);
    connect(openAction, &QAction::triggered, this, &MainWindow::openList);

    auto *saveAction = fileMenu->addAction(tr("&Save"));
    saveAction->setShortcut(QKeySequence::Save);
    connect(saveAction, &QAction::triggered, this, &MainWindow::save);

    auto *saveAsAction = fileMenu->addAction(tr("Save &As..."));
    saveAsAction->setShortcut(QKeySequence::SaveAs);
    connect(saveAsAction, &QAction::triggered, this, &MainWindow::saveAs);

    fileMenu->addSeparator();

    auto *quitAction = fileMenu->addAction(tr("&Quit"));
    quitAction->setShortcut(QKeySequence::Quit);
    connect(quitAction, &QAction::triggered, this, [this]() { window()->close(); });

    auto *editMenu = menuBar()->addMenu(tr("&Edit"));

    auto *addAction = editMenu->addAction(tr("Add Checkbox"));
    addAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+A")));
    connect(addAction, &QAction::triggered, this, [this]() {
        addItem({}, false, true);
    });

    auto *addLabelAction = editMenu->addAction(tr("Add Label"));
    addLabelAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+L")));
    connect(addLabelAction, &QAction::triggered, this, [this]() {
        addItem({}, false, true, true);
    });
    for (QWidget *surface : {static_cast<QWidget *>(this), static_cast<QWidget *>(m_noteFrame), m_itemsWidget}) {
        surface->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(surface, &QWidget::customContextMenuRequested, this, [this, surface](const QPoint &position) {
            showRowContextMenu(surface->mapToGlobal(position));
        });
    }

    auto *uncheckAction = editMenu->addAction(tr("Uncheck All"));
    connect(uncheckAction, &QAction::triggered, this, &MainWindow::uncheckAll);

    auto *removeCheckedAction = editMenu->addAction(tr("Remove Checked"));
    connect(removeCheckedAction, &QAction::triggered, this, &MainWindow::removeChecked);

    auto *formatAction = editMenu->addAction(tr("Format Appearance..."));
    formatAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+F")));
    connect(formatAction, &QAction::triggered, this, &MainWindow::openFormatDialog);
    // Keep keyboard shortcuts available while all visible controls live in the context menu.
    addActions(fileMenu->actions());
    addActions(editMenu->actions());
    menuBar()->hide();
}

void MainWindow::applyScale()
{
    if (!centralWidget() || !m_noteLayout || !m_titleLabel) {
        return;
    }

    const qreal widthScale = static_cast<qreal>(centralWidget()->width()) / 560.0;
    const qreal heightScale = static_cast<qreal>(centralWidget()->height()) / 680.0;
    const qreal scale = qBound<qreal>(0.85, qMin(widthScale, heightScale), 1.9);

    m_noteLayout->setContentsMargins(qRound(18 * scale), qRound(18 * scale), qRound(18 * scale), qRound(18 * scale));
    m_noteLayout->setSpacing(qRound(14 * scale));
    m_itemsLayout->setContentsMargins(0, qRound(4 * scale), 0, qRound(4 * scale));
    m_itemsLayout->setSpacing(qRound(10 * scale));

    QFont titleFont = m_titleLabel->font();
    titleFont.setPointSizeF((m_theme.formFontSize + 2.5) * scale);
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);


    QFont statusFont = statusBar()->font();
    statusFont.setPointSizeF(10 * scale);
    statusBar()->setFont(statusFont);

    for (TodoItemWidget *item : m_items) {
        item->setScaleFactor(scale);
    }
}

void MainWindow::resizeWindowToFitItems()
{
    if (!isWindow()) {
        m_pendingResizeToFitItems = false;
        return;
    }
    if (!centralWidget() || !m_itemsScrollArea || !m_itemsLayout || m_items.isEmpty()) {
        return;
    }

    if (!isVisible()) {
        m_pendingResizeToFitItems = true;
        return;
    }

    ensurePolished();
    if (auto *layout = centralWidget()->layout()) {
        layout->activate();
    }
    m_noteLayout->activate();
    m_itemsLayout->activate();

    const int contentHeight = qMax(m_itemsWidget->minimumSizeHint().height(),
                                   m_itemsWidget->sizeHint().height());
    const int viewportHeight = m_itemsScrollArea->viewport()->height();
    if (contentHeight <= 0 || viewportHeight <= 0) {
        m_pendingResizeToFitItems = true;
        return;
    }

    int targetHeight = height() + contentHeight - viewportHeight;
    targetHeight = qMax(minimumHeight(), targetHeight);
    int maxHeight = targetHeight;

    if (QScreen *windowScreen = screen() ? screen() : QGuiApplication::primaryScreen()) {
        const QRect availableGeometry = windowScreen->availableGeometry();
        maxHeight = isVisible()
            ? qMax(minimumHeight(), availableGeometry.bottom() - frameGeometry().top() + 1)
            : availableGeometry.height();
        targetHeight = qMin(targetHeight, maxHeight);
    }

    if (targetHeight != height()) {
        m_pendingResizeToFitItems = true;
        resize(width(), targetHeight);
        return;
    }

    if (m_itemsScrollArea->verticalScrollBar()->maximum() > 0 && height() < maxHeight) {
        m_pendingResizeToFitItems = true;
        QTimer::singleShot(0, this, &MainWindow::resizeWindowToFitItems);
        return;
    }

    m_pendingResizeToFitItems = false;
}

void MainWindow::applyTheme()
{
    QColor fadedText = m_theme.formForeground;
    fadedText.setAlpha(150);

    setStyleSheet(QString(
        "#deskSurface {"
        "  background: %1;"
        "}"
        "#noteFrame {"
        "  background: transparent;"
        "  border: none;"
        "  border-radius: 0px;"
        "}"
        "#itemsScrollArea, #itemsContainer {"
        "  background: transparent;"
        "  border: none;"
        "}"
        "#titleLabel {"
        "  color: %2;"
        "  border: none;"
        "  background: transparent;"
        "  padding: 2px 10px 8px 10px;"
        "}"
        "#titleLabel[placeholderVisible=\"true\"] {"
        "  color: %3;"
        "  font-style: italic;"
        "}"
    ).arg(m_theme.formBackground.name(),
          m_theme.formForeground.name(),
          cssColor(fadedText)));

    m_dropIndicator->setStyleSheet(QStringLiteral("background: %1; border: none;").arg(m_theme.formForeground.name()));

    TodoItemTheme itemTheme;
    itemTheme.formBackground = m_theme.formBackground;
    itemTheme.formForeground = m_theme.formForeground;
    itemTheme.buttonBackground = m_theme.buttonBackground;
    itemTheme.buttonForeground = m_theme.buttonForeground;
    itemTheme.checkboxBackground = m_theme.checkboxBackground;
    itemTheme.checkboxForeground = m_theme.checkboxForeground;
    itemTheme.strikeThroughForeground = m_theme.strikeThroughForeground;
    itemTheme.formFontSize = m_theme.formFontSize;
    itemTheme.buttonFontSize = m_theme.buttonFontSize;

    for (TodoItemWidget *item : m_items) {
        item->setTheme(itemTheme);
    }
}

void MainWindow::openFormatDialog()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Color Scheme and Fonts"));

    auto *layout = new QVBoxLayout(&dialog);
    auto *formLayout = new QFormLayout();
    formLayout->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    formLayout->setFormAlignment(Qt::AlignTop);
    formLayout->setSpacing(10);
    layout->addLayout(formLayout);

    auto addColorControl = [&](const QString &label, const QString &role, QColor &color) {
        auto *button = new QPushButton(&dialog);
        button->setProperty("themeRole", role);
        updateColorButton(button, color);
        formLayout->addRow(label, button);
        connect(button, &QPushButton::clicked, &dialog, [this, &dialog, button, &color]() {
            const QColor chosen = QColorDialog::getColor(color, &dialog, tr("Choose Color"));
            if (!chosen.isValid() || chosen == color) {
                return;
            }

            color = chosen;
            updateColorButton(button, color);
            applyTheme();
            markDirty();
        });
    };

    addColorControl(tr("Form Background"), QStringLiteral("formBackground"), m_theme.formBackground);
    addColorControl(tr("Form Foreground"), QStringLiteral("formForeground"), m_theme.formForeground);
    addColorControl(tr("Checkbox Background"), QStringLiteral("checkboxBackground"), m_theme.checkboxBackground);
    addColorControl(tr("Checkbox Foreground"), QStringLiteral("checkboxForeground"), m_theme.checkboxForeground);
    addColorControl(tr("Strike-Through Foreground"), QStringLiteral("strikeThroughForeground"), m_theme.strikeThroughForeground);

    auto *formFontSizeSpin = new QDoubleSpinBox(&dialog);
    formFontSizeSpin->setRange(8.0, 32.0);
    formFontSizeSpin->setDecimals(1);
    formFontSizeSpin->setSingleStep(0.5);
    formFontSizeSpin->setValue(m_theme.formFontSize);
    formLayout->addRow(tr("Form Font Size"), formFontSizeSpin);
    connect(formFontSizeSpin, &QDoubleSpinBox::valueChanged, &dialog, [this](double value) {
        m_theme.formFontSize = value;
        applyTheme();
        applyScale();
        markDirty();
    });

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto *saveDefaultButton = buttons->addButton(tr("Set As Default"), QDialogButtonBox::ActionRole);
    connect(saveDefaultButton, &QPushButton::clicked, &dialog, [this]() {
        saveCurrentThemeAsDefault();
    });

    auto *clearDefaultButton = buttons->addButton(tr("Clear Saved Default"), QDialogButtonBox::ActionRole);
    connect(clearDefaultButton, &QPushButton::clicked, &dialog, [this]() {
        clearSavedDefaultTheme();
    });

    auto *resetButton = buttons->addButton(tr("Reset Built-In Appearance"), QDialogButtonBox::ResetRole);
    connect(resetButton, &QPushButton::clicked, &dialog, [this, &dialog, formFontSizeSpin]() {
        m_theme = NoteTheme{};
        applyTheme();
        applyScale();
        markDirty();
        const auto colorButtons = dialog.findChildren<QPushButton *>();
        for (QPushButton *button : colorButtons) {
            const QString role = button->property("themeRole").toString();
            if (role == QStringLiteral("buttonBackground")) {
                updateColorButton(button, m_theme.buttonBackground);
            } else if (role == QStringLiteral("buttonForeground")) {
                updateColorButton(button, m_theme.buttonForeground);
            } else if (role == QStringLiteral("formBackground")) {
                updateColorButton(button, m_theme.formBackground);
            } else if (role == QStringLiteral("formForeground")) {
                updateColorButton(button, m_theme.formForeground);
            } else if (role == QStringLiteral("checkboxBackground")) {
                updateColorButton(button, m_theme.checkboxBackground);
            } else if (role == QStringLiteral("checkboxForeground")) {
                updateColorButton(button, m_theme.checkboxForeground);
            } else if (role == QStringLiteral("strikeThroughForeground")) {
                updateColorButton(button, m_theme.strikeThroughForeground);
            }
        }
        formFontSizeSpin->setValue(m_theme.formFontSize);
    });
    layout->addWidget(buttons);

    dialog.exec();
}

void MainWindow::loadDefaultTheme()
{
    QSettings settings;
    const QByteArray savedTheme = settings.value(QStringLiteral("appearance/defaultTheme")).toByteArray();
    if (savedTheme.isEmpty()) {
        m_theme = NoteTheme{};
        applyTheme();
        return;
    }

    const QJsonDocument document = QJsonDocument::fromJson(savedTheme);
    if (!document.isObject()) {
        m_theme = NoteTheme{};
        applyTheme();
        return;
    }

    const NoteTheme builtInTheme;
    const QJsonObject themeObject = document.object();
    auto readColor = [&](const char *key, const QColor &fallback) {
        const QString value = themeObject.value(QLatin1String(key)).toString();
        const QColor parsed(value);
        return parsed.isValid() ? parsed : fallback;
    };
    auto readSize = [&](const char *key, qreal fallback) {
        const QJsonValue value = themeObject.value(QLatin1String(key));
        return value.isDouble() ? value.toDouble(fallback) : fallback;
    };

    const QColor legacyButtonBackground = readColor("buttonBackground",
                                                    readColor("addButtonColor",
                                                              readColor("formatButtonColor",
                                                                        readColor("removeButtonColor", builtInTheme.buttonBackground))));
    m_theme.formBackground = readColor("formBackground",
                                       readColor("backgroundColor",
                                                 readColor("workspaceBackground",
                                                           readColor("noteBackground", builtInTheme.formBackground))));
    m_theme.formForeground = readColor("formForeground",
                                       readColor("primaryText",
                                                 readColor("noteBorder", builtInTheme.formForeground)));
    m_theme.buttonBackground = legacyButtonBackground;
    m_theme.buttonForeground = readColor("buttonForeground", readableButtonText(legacyButtonBackground));
    m_theme.checkboxBackground = readColor("checkboxBackground",
                                           readColor("checkboxFillColor",
                                                     readColor("formBackground", builtInTheme.checkboxBackground)));
    m_theme.checkboxForeground = readColor("checkboxForeground",
                                           readColor("checkboxMarkColor",
                                                     readColor("buttonForeground", builtInTheme.checkboxForeground)));
    m_theme.strikeThroughForeground = readColor("strikeThroughForeground",
                                                m_theme.checkboxForeground);
    m_theme.formFontSize = readSize("formFontSize", builtInTheme.formFontSize);
    m_theme.buttonFontSize = readSize("buttonFontSize", builtInTheme.buttonFontSize);
    applyTheme();
}

void MainWindow::saveCurrentThemeAsDefault() const
{
    QSettings settings;
    settings.setValue(QStringLiteral("appearance/defaultTheme"),
                      QJsonDocument(themeToJson()).toJson(QJsonDocument::Compact));
    settings.sync();
}

void MainWindow::clearSavedDefaultTheme() const
{
    QSettings settings;
    settings.remove(QStringLiteral("appearance/defaultTheme"));
    settings.sync();
}

void MainWindow::updateColorButton(QPushButton *button, const QColor &color) const
{
    button->setText(colorHex(color).toUpper());
    button->setStyleSheet(QString(
        "QPushButton {"
        "  min-width: 120px;"
        "  padding: 6px 10px;"
        "  background: %1;"
        "  color: %2;"
        "  border: 2px solid %3;"
        "  border-radius: 3px;"
        "}"
    ).arg(color.name(),
          readableButtonText(color).name(),
          m_theme.formForeground.name()));
}

QJsonObject MainWindow::themeToJson() const
{
    QJsonObject themeObject;
    themeObject.insert(QStringLiteral("buttonBackground"), colorHex(m_theme.buttonBackground));
    themeObject.insert(QStringLiteral("buttonForeground"), colorHex(m_theme.buttonForeground));
    themeObject.insert(QStringLiteral("formBackground"), colorHex(m_theme.formBackground));
    themeObject.insert(QStringLiteral("formForeground"), colorHex(m_theme.formForeground));
    themeObject.insert(QStringLiteral("checkboxBackground"), colorHex(m_theme.checkboxBackground));
    themeObject.insert(QStringLiteral("checkboxForeground"), colorHex(m_theme.checkboxForeground));
    themeObject.insert(QStringLiteral("strikeThroughForeground"), colorHex(m_theme.strikeThroughForeground));
    themeObject.insert(QStringLiteral("formFontSize"), m_theme.formFontSize);
    themeObject.insert(QStringLiteral("buttonFontSize"), m_theme.buttonFontSize);
    return themeObject;
}

void MainWindow::loadThemeFromJson(const QJsonObject &themeObject)
{
    if (themeObject.isEmpty()) {
        loadDefaultTheme();
        return;
    }

    auto readColor = [&](const char *key, const QColor &fallback) {
        const QString value = themeObject.value(QLatin1String(key)).toString();
        const QColor parsed(value);
        return parsed.isValid() ? parsed : fallback;
    };
    auto readSize = [&](const char *key, qreal fallback) {
        const QJsonValue value = themeObject.value(QLatin1String(key));
        return value.isDouble() ? value.toDouble(fallback) : fallback;
    };

    const NoteTheme builtInTheme;
    const QColor legacyButtonBackground = readColor("buttonBackground",
                                                    readColor("addButtonColor",
                                                              readColor("formatButtonColor",
                                                                        readColor("removeButtonColor", builtInTheme.buttonBackground))));
    m_theme.formBackground = readColor("formBackground",
                                       readColor("backgroundColor",
                                                 readColor("workspaceBackground",
                                                           readColor("noteBackground", builtInTheme.formBackground))));
    m_theme.formForeground = readColor("formForeground",
                                       readColor("primaryText",
                                                 readColor("noteBorder", builtInTheme.formForeground)));
    m_theme.buttonBackground = legacyButtonBackground;
    m_theme.buttonForeground = readColor("buttonForeground", readableButtonText(legacyButtonBackground));
    m_theme.checkboxBackground = readColor("checkboxBackground",
                                           readColor("checkboxFillColor",
                                                     readColor("formBackground", builtInTheme.checkboxBackground)));
    m_theme.checkboxForeground = readColor("checkboxForeground",
                                           readColor("checkboxMarkColor",
                                                     readColor("buttonForeground", builtInTheme.checkboxForeground)));
    m_theme.strikeThroughForeground = readColor("strikeThroughForeground",
                                                m_theme.checkboxForeground);
    m_theme.formFontSize = readSize("formFontSize", builtInTheme.formFontSize);
    m_theme.buttonFontSize = readSize("buttonFontSize", builtInTheme.buttonFontSize);
    applyTheme();
}

void MainWindow::addItem(const QString &text, bool completed, bool focusEditor, bool isLabel, int insertion)
{
    auto *item = new TodoItemWidget(m_itemsWidget, isLabel);
    item->setText(text);
    item->setCompleted(completed);

    connect(item, &TodoItemWidget::changed, this, &MainWindow::markDirty);
    connect(item, &TodoItemWidget::removeRequested, this, &MainWindow::removeItem);
    connect(item, &TodoItemWidget::moveRequested, this, [this](TodoItemWidget *row, int offset) {
        moveItem(row, m_items.indexOf(row) + offset);
    });
    connect(item, &TodoItemWidget::contextMenuRequested, this, [this](TodoItemWidget *row, const QPoint &position) {
        showRowContextMenu(position, row);
    });

    const int index = insertion < 0 ? m_items.size() : qBound(0, insertion, int(m_items.size()));
    m_items.insert(index, item);
    m_itemsLayout->insertWidget(index, item);
    updateMoveActions();
    applyTheme();
    applyScale();

    markDirty();
    if (focusEditor) {
        item->focusEditor();
    }
}

void MainWindow::moveItem(TodoItemWidget *item, int destination)
{
    const int source = m_items.indexOf(item);
    if (source < 0 || destination < 0 || destination >= m_items.size() || source == destination) {
        return;
    }
    m_items.move(source, destination);
    m_itemsLayout->removeWidget(item);
    m_itemsLayout->insertWidget(destination, item);
    updateMoveActions();
    m_itemsScrollArea->ensureWidgetVisible(item);
    markDirty();
}

void MainWindow::updateMoveActions()
{
    for (int index = 0; index < m_items.size(); ++index) {
        m_items[index]->setMoveAvailability(index > 0, index + 1 < m_items.size());
    }
}

void MainWindow::removeItem(TodoItemWidget *item)
{
    const int index = m_items.indexOf(item);
    if (index < 0) {
        return;
    }

    m_items.removeAt(index);
    m_itemsLayout->removeWidget(item);
    item->deleteLater();
    updateMoveActions();
    applyScale();
    markDirty();
}

void MainWindow::clearItems()
{
    while (!m_items.isEmpty()) {
        TodoItemWidget *item = m_items.takeLast();
        m_itemsLayout->removeWidget(item);
        item->deleteLater();
    }

    applyScale();
}

void MainWindow::updateWindowTitle()
{
    const QString baseName = displayTitle();
    const QString dirtySuffix = m_dirty && !m_currentFile.isEmpty() ? QStringLiteral(" *") : QString();
    setWindowTitle(QStringLiteral("%1%2 - Todo List").arg(baseName, dirtySuffix));
}

void MainWindow::updateStatusMessage(const QString &message)
{
    if (!message.isEmpty()) {
        statusBar()->showMessage(message);
        return;
    }

    if (m_currentFile.isEmpty()) {
        statusBar()->showMessage(tr("This note stays in the app. Save As creates a separate file."));
        return;
    }

    statusBar()->showMessage(tr("Autosave on · Saved to %1").arg(m_currentFile));
}

void MainWindow::markDirty()
{
    setDirty(true);
    emit documentChanged();
    if (!m_currentFile.isEmpty()) {
        updateStatusMessage(tr("Saving…"));
        m_autosaveTimer->start();
    }
}

void MainWindow::autosave()
{
    if (m_dirty && !m_currentFile.isEmpty()) {
        saveToFile(m_currentFile, false);
    }
}

void MainWindow::setDirty(bool dirty)
{
    if (!dirty) {
        m_autosaveTimer->stop();
    }
    if (m_dirty == dirty) {
        if (!dirty) {
            updateWindowTitle();
        }
        return;
    }

    m_dirty = dirty;
    updateWindowTitle();
    if (!m_dirty) {
        updateStatusMessage();
    }
}

bool MainWindow::maybeSave()
{
    m_autosaveTimer->stop();
    if (!m_dirty) {
        return true;
    }

    if (!m_currentFile.isEmpty() && saveToFile(m_currentFile, false)) {
        return true;
    }

    const QMessageBox::StandardButton result = QMessageBox::warning(
        this,
        tr("Unsaved Changes"),
        tr("This todo list has unsaved changes. Save before continuing?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
        QMessageBox::Save);

    if (result == QMessageBox::Cancel) {
        return false;
    }

    if (result == QMessageBox::Discard) {
        return true;
    }

    return save();
}

bool MainWindow::save()
{
    if (m_currentFile.isEmpty()) {
        return saveAs();
    }

    const bool saved = saveToFile(m_currentFile);
    if (saved) {
        QSettings settings;
        settings.setValue(QStringLiteral("files/lastSaveDirectory"), QFileInfo(m_currentFile).absolutePath());
        settings.sync();
    }
    return saved;
}

bool MainWindow::saveAs()
{
    const QString filePath = QFileDialog::getSaveFileName(
        this,
        tr("Save Todo List"),
        defaultSavePath(),
        tr("JSON Files (*.json);;All Files (*)"));

    if (filePath.isEmpty()) {
        return false;
    }

    const bool saved = saveToFile(normalizedJsonSavePath(filePath));
    if (saved) {
        QSettings settings;
        settings.setValue(QStringLiteral("files/lastSaveDirectory"), QFileInfo(m_currentFile).absolutePath());
        settings.sync();
    }
    return saved;
}

QJsonObject MainWindow::documentState() const
{
    QJsonArray itemsArray;

    for (const TodoItemWidget *item : m_items) {
        QJsonObject entry;
        entry.insert(QStringLiteral("text"), item->text());
        entry.insert(QStringLiteral("type"), item->isLabel() ? QStringLiteral("label") : QStringLiteral("checkbox"));
        if (!item->textFormat().isEmpty()) {
            entry.insert(QStringLiteral("format"), item->textFormat());
        }
        if (item->isLabel()) {
            entry.insert(QStringLiteral("alignment"), item->isTextCentered() ? QStringLiteral("center") : QStringLiteral("left"));
        } else {
            entry.insert(QStringLiteral("completed"), item->isCompleted());
        }
        itemsArray.append(entry);
    }

    QJsonObject root;
    root.insert(QStringLiteral("title"), m_titleLabel->value());
    root.insert(QStringLiteral("items"), itemsArray);
    root.insert(QStringLiteral("theme"), themeToJson());
    return root;
}

bool MainWindow::saveToFile(const QString &path, bool showErrors)
{
    QSaveFile file(path);
    auto reportFailure = [&]() {
        updateStatusMessage(tr("Save failed: %1. Right-click → List → Save or Save As to retry.").arg(file.errorString()));
        if (showErrors) {
            QMessageBox::critical(this, tr("Save Failed"), tr("Could not write %1\n%2").arg(path, file.errorString()));
        }
        return false;
    };
    if (!file.open(QIODevice::WriteOnly)) {
        return reportFailure();
    }

    const QByteArray contents = QJsonDocument(documentState()).toJson(QJsonDocument::Indented);
    if (file.write(contents) != contents.size()) {
        return reportFailure();
    }
    if (!file.commit()) {
        return reportFailure();
    }

    m_currentFile = QFileInfo(path).absoluteFilePath();
    setDirty(false);
    updateStatusMessage();
    emit documentChanged();
    return true;
}

bool MainWindow::loadFromFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::critical(this, tr("Open Failed"), tr("Could not open %1").arg(path));
        return false;
    }

    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    file.close();

    if (!document.isObject()) {
        QMessageBox::critical(this, tr("Invalid File"), tr("%1 is not a valid todo list file.").arg(path));
        return false;
    }

    restoreDocument(document.object(), QFileInfo(path).absoluteFilePath(), false);
    return true;
}

void MainWindow::restoreDocument(const QJsonObject &root, const QString &filePath, bool dirty)
{
    m_autosaveTimer->stop();
    m_currentFile.clear();
    loadThemeFromJson(root.value(QStringLiteral("theme")).toObject());
    clearItems();
    {
        const QSignalBlocker blocker(m_titleLabel);
        m_titleLabel->setValue(root.value(QStringLiteral("title")).toString());
    }

    const QJsonArray itemsArray = root.value(QStringLiteral("items")).toArray();
    for (const QJsonValue &value : itemsArray) {
        const QJsonObject item = value.toObject();
        addItem(item.value(QStringLiteral("text")).toString(),
                item.value(QStringLiteral("completed")).toBool(),
                false,
                item.value(QStringLiteral("type")).toString() == QStringLiteral("label"));
        m_items.constLast()->setTextCentered(item.value(QStringLiteral("alignment")).toString(QStringLiteral("center")) != QStringLiteral("left"));
        m_items.constLast()->setTextFormat(item.value(QStringLiteral("format")).toObject());
    }

    m_currentFile = filePath;
    setDirty(dirty);
    updateStatusMessage();
    if (dirty && !m_currentFile.isEmpty()) {
        m_autosaveTimer->start();
    }
    m_pendingResizeToFitItems = true;
    QTimer::singleShot(0, this, &MainWindow::resizeWindowToFitItems);
    emit documentChanged();
}

void MainWindow::newList(bool promptToSave)
{
    if (promptToSave && !maybeSave()) {
        return;
    }

    clearItems();
    {
        const QSignalBlocker blocker(m_titleLabel);
        m_titleLabel->setValue({});
    }
    applyTheme();
    m_currentFile.clear();
    addItem({}, false, false);
    setDirty(false);
    updateStatusMessage();
}

void MainWindow::openList()
{
    const QStringList filePaths = QFileDialog::getOpenFileNames(
        this,
        tr("Open Notes"),
        defaultDirectory(),
        tr("JSON Files (*.json *.todo.json);;All Files (*)"));

    if (!filePaths.isEmpty()) {
        emit openNotesRequested(filePaths);
    }
}

void MainWindow::uncheckAll()
{
    bool changed = false;
    for (TodoItemWidget *item : m_items) {
        if (!item->isCompleted()) {
            continue;
        }

        item->setCompleted(false);
        changed = true;
    }

    if (changed) {
        markDirty();
    }
}

void MainWindow::removeChecked()
{
    QVector<TodoItemWidget *> completedItems;
    for (TodoItemWidget *item : m_items) {
        if (item->isCompleted()) {
            completedItems.append(item);
        }
    }

    for (TodoItemWidget *item : completedItems) {
        removeItem(item);
    }
}

QString MainWindow::displayTitle() const
{
    const QString title = m_titleLabel->value().trimmed();
    if (!title.isEmpty()) {
        return title;
    }

    if (!m_currentFile.isEmpty()) {
        QString fileName = QFileInfo(m_currentFile).fileName();
        if (fileName.endsWith(QStringLiteral(".todo.json"))) {
            fileName.chop(10);
            return fileName;
        }

        return QFileInfo(m_currentFile).completeBaseName();
    }

    return QStringLiteral("Todo List");
}

QString MainWindow::defaultDirectory() const
{
    if (m_currentFile.isEmpty() && !m_suggestedDirectory.isEmpty() && QFileInfo(m_suggestedDirectory).isDir()) {
        return m_suggestedDirectory;
    }
    QSettings settings;
    const QString lastSaved = settings.value(QStringLiteral("files/lastSaveDirectory")).toString();
    if (!lastSaved.isEmpty() && QFileInfo(lastSaved).isDir()) {
        return lastSaved;
    }
    if (!m_currentFile.isEmpty()) {
        return QFileInfo(m_currentFile).absolutePath();
    }

    if (!m_suggestedDirectory.isEmpty()) {
        return m_suggestedDirectory;
    }

    const QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    if (!desktop.isEmpty()) {
        return desktop;
    }

    return QDir::homePath();
}

QString MainWindow::defaultSavePath() const
{
    const QString baseDirectory = defaultDirectory();
    const QString fileName = sanitizedFileName(m_titleLabel->value());
    return QDir(baseDirectory).filePath(fileName + QStringLiteral(".json"));
}
