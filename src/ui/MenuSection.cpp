#include "ui/MenuSection.h"

#include <QApplication>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QWidget>

#include <algorithm>

#include "ui/Appearance.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// As the theme's menu items (Theme.cpp: QMenu::item, QMenu::indicator), grown
// with the font as theirs (Appearance.cpp: FontRules()): the padding above
// and below the text, and left of it, after which the check marks' box.
constexpr int kItemPaddingVertical = 4;
constexpr int kItemPaddingLeft = 28;
constexpr int kItemPaddingRight = 20;
constexpr int kCheckMarkWidth = 14;
// Between the title and the line on either side of it.
constexpr int kGap = 6;

class SectionTitle : public QWidget {
public:
    SectionTitle(const QString& title, MenuSection::Look look, QWidget* parent)
        : QWidget(parent), title_(title), look_(look)
    {
        setObjectName(QStringLiteral("menuSectionTitle"));
        setAccessibleName(title);
        // A separator to the mouse as well: the menu has its events.
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

    QSize sizeHint() const override
    {
        ensurePolished();  // the style sheet's font
        const qreal scale = Scale();
        const QFontMetrics metrics(TitleFont());
        return {TextLeft(scale) + metrics.horizontalAdvance(title_) + qRound(kGap * scale) +
                    qRound(kItemPaddingRight * scale),
                metrics.height() + 2 * qRound(kItemPaddingVertical * scale)};
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        const ThemeColors& colors = CurrentTheme();
        const qreal scale = Scale();
        const int text_left = TextLeft(scale);
        QPainter painter(this);
        if (look_ == MenuSection::Look::Section) {
            const int gap = qRound(kGap * scale);
            const int after = text_left + fontMetrics().horizontalAdvance(title_) + gap;
            const int line = height() / 2;
            // 1 pixel, as the theme's separators (QMenu::separator).
            painter.fillRect(QRect(0, line, std::max(text_left - gap, 0), 1),
                             colors.menu_separator);
            painter.fillRect(QRect(after, line, std::max(width() - after, 0), 1),
                             colors.menu_separator);
            painter.setPen(colors.text_secondary);
        } else {
            painter.setFont(TitleFont());
            painter.setPen(colors.text);
        }
        painter.drawText(QRect(text_left, 0, std::max(width() - text_left, 0), height()),
                         Qt::AlignLeft | Qt::AlignVCenter, title_);
    }

private:
    // FontRules()'s: how much larger the font is than the system's.
    qreal Scale() const
    {
        const qreal system = QApplication::font().pointSizeF();
        return system > 0 ? std::max(1.0, font().pointSizeF() / system) : 1.0;
    }

    // Where the items have their text, rounded as the style sheet's paddings.
    static int TextLeft(qreal scale)
    {
        return qRound(kItemPaddingLeft * scale) + qRound(kCheckMarkWidth * scale);
    }

    // The menu's (the style sheet's), bold for a title.
    QFont TitleFont() const
    {
        QFont title = font();
        title.setBold(look_ == MenuSection::Look::Title);
        return title;
    }

    QString title_;
    MenuSection::Look look_;
};

}  // namespace

MenuSection::MenuSection(const QString& title, QObject* parent, Look look)
    : QWidgetAction(parent), look_(look)
{
    setText(title);
    setSeparator(true);
}

QWidget* MenuSection::createWidget(QWidget* parent)
{
    auto* title = new SectionTitle(text(), look_, parent);
    if (!isVisible()) {
        title->hide();
    }
    return title;
}

bool MenuSection::event(QEvent* event)
{
    if (event->type() == QEvent::ActionChanged && !isVisible()) {
        for (QWidget* title : createdWidgets()) {
            title->hide();
        }
    }
    return QWidgetAction::event(event);
}

}  // namespace tsuzuku
