#pragma once

#include <QColor>
#include <QFont>
#include <QJsonObject>
#include <QPoint>
#include <QWidget>

class QAction;
class ColorCheckBox;
class QHBoxLayout;
class EditableLabel;

struct TodoItemTheme
{
    QColor formBackground = QColor(QStringLiteral("#f3eddc"));
    QColor formForeground = QColor(QStringLiteral("#2b241c"));
    QColor buttonBackground = QColor(QStringLiteral("#efbf59"));
    QColor buttonForeground = QColor(QStringLiteral("#1f1a16"));
    QColor checkboxBackground = QColor(QStringLiteral("#f3eddc"));
    QColor checkboxForeground = QColor(QStringLiteral("#2b241c"));
    QColor strikeThroughForeground = QColor(QStringLiteral("#7a3d2f"));
    qreal formFontSize = 12.5;
    qreal buttonFontSize = 11.5;
};

class TodoItemWidget : public QWidget
{
    Q_OBJECT

public:
    explicit TodoItemWidget(QWidget *parent = nullptr, bool isLabel = false);

    bool isLabel() const;
    bool isTextCentered() const;
    void setTextCentered(bool centered);

    QString text() const;
    void setText(const QString &text);

    bool isCompleted() const;
    void setCompleted(bool completed);

    void focusEditor();
    void setScaleFactor(qreal scaleFactor);
    void setTheme(const TodoItemTheme &theme);
    void setMoveAvailability(bool canMoveUp, bool canMoveDown);
    QJsonObject textFormat() const;
    void setTextFormat(const QJsonObject &format);

signals:
    void changed();
    void removeRequested(TodoItemWidget *item);
    void moveRequested(TodoItemWidget *item, int offset);
    void contextMenuRequested(TodoItemWidget *item, const QPoint &globalPosition);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void refreshStyleSheet();
    void updateVisualState();

    ColorCheckBox *m_checkBox;
    EditableLabel *m_textLabel;
    QAction *m_moveUpAction;
    QAction *m_moveDownAction;
    QAction *m_centerTextAction;
    QHBoxLayout *m_layout;
    TodoItemTheme m_theme;
    QFont m_customFont;
    QColor m_customTextColor;
    bool m_hasCustomFont = false;
    QPoint m_dragStart;
    bool m_isLabel;
    qreal m_scaleFactor = 1.0;
};
