#pragma once

#include <QWidgetAction>

namespace tsuzuku {

// A titled separator of a menu, "-- Title -----" (docs/milestones/
// M27-display-and-switching.md, 圖 4): the title in line with the items' text
// (in a menu with check marks), in the secondary text colour, the theme's
// separator on either side of it. QMenu::addSection() would do it, but the
// theme's style sheet draws a menu's separators itself, as a line only.
// A separator still: the keys pass over it, the mouse is the menu's there.
class MenuSection : public QWidgetAction {
    Q_OBJECT

public:
    // A section, or the title of the menu over its sections: bold in the
    // items' colour, without the lines (docs/milestones/M28-layout.md, 圖 2).
    enum class Look { Section, Title };

    MenuSection(const QString& title, QObject* parent, Look look = Look::Section);

protected:
    // The title of each menu the section is added to.
    QWidget* createWidget(QWidget* parent) override;
    // Hidden (a mode's items, M28), its titles too: QMenu shows those of the
    // actions it lays out only, leaving a hidden one's where it was drawn.
    bool event(QEvent* event) override;

private:
    Look look_;
};

}  // namespace tsuzuku
