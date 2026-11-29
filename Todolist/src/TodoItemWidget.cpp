#include "EditableLabel.h"
#include "TodoItemWidget.h"

#include <QCheckBox>
#include <QAction>
#include <QApplication>
#include <QDrag>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QColorDialog>
#include <QFontDialog>
#include <QMenu>
#include <QSizePolicy>
#include <QStyle>
#include <QtMath>

namespace {

QColor blendedColor(const QColor &foreground, const QColor &background, qreal amount)
{
    const qreal clamped = qBound<qreal>(0.0, amount, 1.0);
    return QColor::fromRgbF(
        foreground.redF() * (1.0 - clamped) + background.redF() * clamped,
        foreground.greenF() * (1.0 - clamped) + background.greenF() * clamped,
        foreground.blueF() * (1.0 - clamped) + background.blueF() * clamped,
        1.0);
}

} // namespace

class ColorCheckBox : public QCheckBox
{
public:
    explicit ColorCheckBox(QWidget *parent = nullptr)
        : QCheckBox(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setText(QString());
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    void setIndicatorColors(const QColor &background, const QColor &foreground)
    {
        m_background = background;
        m_foreground = foreground;
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const int side = qMin(width(), height()) - 4;
        QRectF boxRect((width() - side) / 2.0, (height() - side) / 2.0, side, side);

        painter.setPen(QPen(m_foreground, qMax(2.0, side / 8.0)));
        painter.setBrush(m_background);
        painter.drawRoundedRect(boxRect, 2.0, 2.0);

        if (isChecked()) {
            QPen pen(m_foreground, qMax(2.0, side / 7.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            painter.setPen(pen);

            const QPointF a(boxRect.left() + side * 0.20, boxRect.top() + side * 0.55);
            const QPointF b(boxRect.left() + side * 0.43, boxRect.top() + side * 0.78);
            const QPointF c(boxRect.left() + side * 0.80, boxRect.top() + side * 0.24);

            painter.drawLine(a, b);
            painter.drawLine(b, c);
        }
    }

private:
    QColor m_background = QColor(QStringLiteral("#f3eddc"));
    QColor m_foreground = QColor(QStringLiteral("#2b241c"));
};

TodoItemWidget::TodoItemWidget(QWidget *parent, bool isLabel)
    : QWidget(parent)
    , m_checkBox(new ColorCheckBox(this))
    , m_textLabel(new EditableLabel(tr("Text (editable by double clicking)"), this))
    , m_moveUpAction(new QAction(tr("Move Up"), this))
    , m_moveDownAction(new QAction(tr("Move Down"), this))
    , m_centerTextAction(new QAction(tr("Center Text"), this))
    , m_layout(new QHBoxLayout(this))
    , m_isLabel(isLabel)
{
    setObjectName(QStringLiteral("todoItem"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_layout->setContentsMargins(0, 4, 0, 4);
    m_layout->setSpacing(12);

    m_checkBox->setToolTip(tr("Mark this item complete"));
    m_checkBox->setFixedSize(24, 24);
    m_checkBox->setVisible(!m_isLabel);

    m_textLabel->setObjectName(QStringLiteral("todoText"));
    m_textLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_textLabel->setEditDialogTitle(tr("Edit Todo Item"));
    m_textLabel->setEditFieldLabel(tr("Task text:"));
    m_textLabel->setToolTip(tr("Double-click to edit. Hold and drag to move. Right-click for formatting and removal."));
    m_textLabel->setCursor(Qt::OpenHandCursor);
    m_textLabel->setFocusPolicy(Qt::StrongFocus);
    m_textLabel->installEventFilter(this);
    m_checkBox->installEventFilter(this);
    installEventFilter(this);
    m_textLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    if (m_isLabel) {
        m_textLabel->setPlaceholderText(tr("Time or section label (double-click to edit)"));
        m_textLabel->setEditDialogTitle(tr("Edit Label"));
        m_textLabel->setEditFieldLabel(tr("Label text:"));
        m_textLabel->setToolTip(tr("Drag to move this label. Right-click to edit, align, move, or remove it."));
        m_textLabel->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
        m_textLabel->setCursor(Qt::OpenHandCursor);
        m_textLabel->setFocusPolicy(Qt::StrongFocus);
        m_textLabel->installEventFilter(this);
    }

    m_moveUpAction->setShortcut(QKeySequence(QStringLiteral("Alt+Up")));
    m_moveDownAction->setShortcut(QKeySequence(QStringLiteral("Alt+Down")));
    for (QAction *action : {m_moveUpAction, m_moveDownAction}) {
        action->setShortcutContext(Qt::WidgetShortcut);
    }
    connect(m_moveUpAction, &QAction::triggered, this, [this]() { emit moveRequested(this, -1); });
    connect(m_moveDownAction, &QAction::triggered, this, [this]() { emit moveRequested(this, 1); });
    m_centerTextAction->setCheckable(true);
    m_centerTextAction->setChecked(m_isLabel);
    auto *editAction = new QAction(m_isLabel ? tr("Edit Label...") : tr("Edit Checkbox..."), this);
    auto *removeAction = new QAction(m_isLabel ? tr("Remove Label") : tr("Remove Checkbox"), this);
    auto *moveSeparator = new QAction(this);
    auto *removeSeparator = new QAction(this);
    moveSeparator->setSeparator(true);
    removeSeparator->setSeparator(true);
    connect(editAction, &QAction::triggered, m_textLabel, &EditableLabel::beginEditing);
    connect(removeAction, &QAction::triggered, this, [this]() { emit removeRequested(this); });
    QList<QAction *> contextActions{editAction};
    auto *formatMenu = new QMenu(tr("Format Text"), this);
    formatMenu->addAction(tr("Font..."), this, [this]() {
        QFont baseFont = m_textLabel->font();
        baseFont.setPointSizeF(baseFont.pointSizeF() / m_scaleFactor);
        bool accepted = false;
        const QFont chosen = QFontDialog::getFont(&accepted, baseFont, this, tr("Font Settings"));
        if (accepted) {
            m_customFont = chosen;
            m_hasCustomFont = true;
            setScaleFactor(m_scaleFactor);
            emit changed();
        }
    });
    formatMenu->addAction(tr("Text Color..."), this, [this]() {
        const QColor chosen = QColorDialog::getColor(m_customTextColor.isValid() ? m_customTextColor : m_theme.formForeground,
                                                     this, tr("Text Color"));
        if (chosen.isValid()) {
            m_customTextColor = chosen;
            updateVisualState();
            emit changed();
        }
    });
    formatMenu->addAction(tr("Use Note Formatting"), this, [this]() {
        setTextFormat({});
    });
    contextActions.append(formatMenu->menuAction());
    if (m_isLabel) {
        contextActions.append(m_centerTextAction);
        connect(m_centerTextAction, &QAction::toggled, this, [this](bool centered) {
            m_textLabel->setAlignment((centered ? Qt::AlignHCenter : Qt::AlignLeft) | Qt::AlignVCenter);
            emit changed();
        });
    }
    contextActions.append({moveSeparator, m_moveUpAction, m_moveDownAction, removeSeparator, removeAction});
    for (QWidget *surface : {static_cast<QWidget *>(this), static_cast<QWidget *>(m_textLabel), static_cast<QWidget *>(m_checkBox)}) {
        surface->setContextMenuPolicy(Qt::CustomContextMenu);
        surface->addActions(contextActions);
        connect(surface, &QWidget::customContextMenuRequested, this, [this, surface](const QPoint &position) {
            emit contextMenuRequested(this, surface->mapToGlobal(position));
        });
    }

    m_layout->addWidget(m_checkBox, 0, Qt::AlignVCenter);
    m_layout->addWidget(m_textLabel, 1, Qt::AlignVCenter);

    connect(m_checkBox, &QCheckBox::toggled, this, [this]() {
        updateVisualState();
        emit changed();
    });
    connect(m_textLabel, &EditableLabel::valueChanged, this, [this]() {
        updateVisualState();
        emit changed();
    });

    setScaleFactor(1.0);
    updateVisualState();
}

bool TodoItemWidget::isLabel() const
{
    return m_isLabel;
}

bool TodoItemWidget::isTextCentered() const
{
    return m_isLabel && m_centerTextAction->isChecked();
}

void TodoItemWidget::setTextCentered(bool centered)
{
    if (m_isLabel) {
        m_centerTextAction->setChecked(centered);
    }
}

void TodoItemWidget::setMoveAvailability(bool canMoveUp, bool canMoveDown)
{
    m_moveUpAction->setEnabled(canMoveUp);
    m_moveDownAction->setEnabled(canMoveDown);
}

QJsonObject TodoItemWidget::textFormat() const
{
    QJsonObject format;
    if (m_hasCustomFont) {
        format.insert(QStringLiteral("font"), m_customFont.toString());
    }
    if (m_customTextColor.isValid()) {
        format.insert(QStringLiteral("color"), m_customTextColor.name());
    }
    return format;
}

void TodoItemWidget::setTextFormat(const QJsonObject &format)
{
    m_hasCustomFont = format.contains(QStringLiteral("font"))
        && m_customFont.fromString(format.value(QStringLiteral("font")).toString())
        && m_customFont.pointSizeF() > 0;
    m_customTextColor = QColor(format.value(QStringLiteral("color")).toString());
    setScaleFactor(m_scaleFactor);
    emit changed();
}

bool TodoItemWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == this || watched == m_checkBox || watched == m_textLabel) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *mouseEvent = static_cast<QMouseEvent *>(event);
            if (mouseEvent->button() == Qt::LeftButton) {
                m_dragStart = mouseEvent->position().toPoint();
                if (watched != m_checkBox) {
                    // Keep the initial coordinates on the pressed surface; an ignored
                    // label press otherwise propagates to the row in different coordinates.
                    static_cast<QWidget *>(watched)->setFocus(Qt::MouseFocusReason);
                    return true;
                }
            }
        } else if (event->type() == QEvent::MouseMove) {
            auto *mouseEvent = static_cast<QMouseEvent *>(event);
            if ((mouseEvent->buttons() & Qt::LeftButton)
                && (mouseEvent->position().toPoint() - m_dragStart).manhattanLength() >= QApplication::startDragDistance()) {
                QDrag drag(this);
                auto *mimeData = new QMimeData;
                mimeData->setData("application/x-von-todo-row", QByteArrayLiteral("row"));
                drag.setMimeData(mimeData);
                drag.setPixmap(grab());
                drag.setHotSpot(static_cast<QWidget *>(watched)->mapTo(this, m_dragStart));
                m_checkBox->setDown(false);
                drag.exec(Qt::MoveAction);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

QString TodoItemWidget::text() const
{
    return m_textLabel->value();
}

void TodoItemWidget::setText(const QString &text)
{
    m_textLabel->setValue(text);
    updateVisualState();
}

bool TodoItemWidget::isCompleted() const
{
    return !m_isLabel && m_checkBox->isChecked();
}

void TodoItemWidget::setCompleted(bool completed)
{
    m_checkBox->setChecked(!m_isLabel && completed);
    updateVisualState();
}

void TodoItemWidget::focusEditor()
{
    m_textLabel->beginEditing();
}

void TodoItemWidget::setScaleFactor(qreal scaleFactor)
{
    m_scaleFactor = qBound<qreal>(0.85, scaleFactor, 2.1);

    m_layout->setContentsMargins(0, qRound(4 * m_scaleFactor), 0, qRound(4 * m_scaleFactor));
    m_layout->setSpacing(qRound(12 * m_scaleFactor));

    m_checkBox->setFixedSize(qRound(24 * m_scaleFactor), qRound(24 * m_scaleFactor));
    QFont textFont = m_hasCustomFont ? m_customFont : font();
    textFont.setPointSizeF((m_hasCustomFont ? m_customFont.pointSizeF()
                                         : m_theme.formFontSize + (m_isLabel ? 2.0 : 0.0)) * m_scaleFactor);
    if (!m_hasCustomFont) {
        textFont.setBold(m_isLabel);
    }
    m_textLabel->setFont(textFont);
    m_textLabel->setMinimumHeight(qRound(30 * m_scaleFactor));
    setMinimumHeight(qRound(44 * m_scaleFactor));

    refreshStyleSheet();
    updateVisualState();
}

void TodoItemWidget::setTheme(const TodoItemTheme &theme)
{
    m_theme = theme;
    refreshStyleSheet();
    updateVisualState();
}

void TodoItemWidget::refreshStyleSheet()
{
    m_checkBox->setIndicatorColors(m_theme.checkboxBackground, m_theme.checkboxForeground);
    setStyleSheet(QStringLiteral("#todoItem { background: transparent; border: none; }"
                                 "#todoText { background: transparent; border: none; margin: 0; }"));
}

void TodoItemWidget::updateVisualState()
{
    const bool completed = m_checkBox->isChecked();
    const bool placeholderVisible = m_textLabel->value().trimmed().isEmpty();

    QFont font = m_textLabel->font();
    font.setStrikeOut(false);
    font.setItalic(placeholderVisible || (m_hasCustomFont && m_customFont.italic()));
    m_textLabel->setFont(font);
    m_textLabel->setStrikeThroughEnabled(completed);
    m_textLabel->setStrikeThroughColor(m_theme.strikeThroughForeground);
    m_textLabel->setStrikeThroughThickness(qMax<qreal>(2.0, 2.2 * m_scaleFactor));

    QColor textColor;
    if (completed) {
        textColor = m_theme.strikeThroughForeground;
    } else if (placeholderVisible) {
        textColor = blendedColor(m_theme.formForeground, m_theme.formBackground, 0.45);
    } else {
        textColor = m_customTextColor.isValid() ? m_customTextColor : m_theme.formForeground;
    }

    QPalette palette = m_textLabel->palette();
    palette.setColor(QPalette::WindowText, textColor);
    palette.setColor(QPalette::Text, textColor);
    palette.setColor(QPalette::PlaceholderText, blendedColor(m_theme.formForeground, m_theme.formBackground, 0.45));
    m_textLabel->setPalette(palette);

    m_textLabel->setStyleSheet(QString(
        "#todoText {"
        "color: %1;"
        "background: transparent;"
        "border: none;"
        "margin: 0;"
        "}"
    ).arg(textColor.name()));

    m_textLabel->setProperty("completed", completed);
    m_textLabel->update();
}
