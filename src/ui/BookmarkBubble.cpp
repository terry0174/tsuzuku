#include "ui/BookmarkBubble.h"

#include <QComboBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace tsuzuku {

namespace {

// How wide the name field is, in average characters.
constexpr int kNameChars = 32;
// How far a folder is indented per level, in spaces.
constexpr int kIndent = 4;

// The folders in folder, depth first, each indented as deep as it is.
void AddFolders(QComboBox* combo, const BookmarkStore::Item& folder, int depth)
{
    for (const BookmarkStore::Item& item : folder.children) {
        if (item.folder) {
            combo->addItem(QString(depth * kIndent, u' ') + item.name,
                           QVariant::fromValue(item.id));
            AddFolders(combo, item, depth + 1);
        }
    }
}

}  // namespace

BookmarkBubble::BookmarkBubble(BookmarkStore& store, BookmarkStore::Id id, bool added,
                               QWidget* parent)
    : QFrame(parent, Qt::Popup), store_(store), id_(id)
{
    setObjectName(QStringLiteral("bookmarkBubble"));
    setAttribute(Qt::WA_DeleteOnClose);
    setFrameShape(QFrame::StyledPanel);  // a border, as a menu has

    auto* title = new QLabel(added ? tr("Bookmark Added") : tr("Edit Bookmark"), this);
    title->setObjectName(QStringLiteral("bookmarkTitle"));
    // In the style sheet: the application's sets the fonts (ui.font_size).
    title->setStyleSheet(QStringLiteral("font-weight: bold;"));

    name_ = new QLineEdit(this);
    name_->setObjectName(QStringLiteral("bookmarkName"));
    name_->setMinimumWidth(fontMetrics().averageCharWidth() * kNameChars);
    folder_ = new QComboBox(this);
    folder_->setObjectName(QStringLiteral("bookmarkFolder"));
    folder_->addItem(tr("Bookmarks Bar"), QVariant::fromValue(BookmarkStore::kBar));
    AddFolders(folder_, store_.GetBar(), 1);
    if (const BookmarkStore::Item* item = store_.Find(id_)) {
        name_->setText(item->name);
        const BookmarkStore::Id in = store_.GetParent(id_).value_or(BookmarkStore::kBar);
        folder_->setCurrentIndex(std::max(0, folder_->findData(QVariant::fromValue(in))));
    }
    auto* form = new QFormLayout;
    form->addRow(tr("&Name:"), name_);
    form->addRow(tr("&Folder:"), folder_);

    auto* remove = new QPushButton(tr("&Remove"), this);
    remove->setObjectName(QStringLiteral("bookmarkRemove"));
    connect(remove, &QPushButton::clicked, this, [this] {
        done_ = true;
        store_.Remove(id_);
        close();
    });
    auto* done = new QPushButton(tr("&Done"), this);
    done->setObjectName(QStringLiteral("bookmarkDone"));
    connect(done, &QPushButton::clicked, this, [this] {
        Apply();
        close();
    });
    connect(name_, &QLineEdit::returnPressed, done, &QPushButton::click);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(remove);
    buttons->addWidget(done);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(title);
    layout->addLayout(form);
    layout->addLayout(buttons);
}

void BookmarkBubble::ShowAt(const QPoint& point, Qt::Corner corner)
{
    adjustSize();
    const bool right = corner == Qt::TopRightCorner || corner == Qt::BottomRightCorner;
    const bool bottom = corner == Qt::BottomLeftCorner || corner == Qt::BottomRightCorner;
    QPoint at(right ? point.x() - width() + 1 : point.x(),
              bottom ? point.y() - height() + 1 : point.y());
    // Kept on the screen of point (not of its other corners: past the edge,
    // or on the screen beside).
    const QScreen* screen = QGuiApplication::screenAt(point);
    if (screen == nullptr && parentWidget() != nullptr) {
        screen = parentWidget()->screen();
    }
    if (screen != nullptr) {
        const QRect area = screen->availableGeometry();
        at.setX(std::clamp(at.x(), area.left(), std::max(area.left(), area.right() - width() + 1)));
        at.setY(std::clamp(at.y(), area.top(), std::max(area.top(), area.bottom() - height() + 1)));
    }
    move(at);
    show();
    name_->setFocus(Qt::PopupFocusReason);
    name_->selectAll();
}

void BookmarkBubble::keyPressEvent(QKeyEvent* event)
{
    switch (event->key()) {
        case Qt::Key_Escape:
            done_ = true;  // as it was
            close();
            return;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            Apply();
            close();
            return;
        default:
            break;
    }
    QFrame::keyPressEvent(event);
}

void BookmarkBubble::mousePressEvent(QMouseEvent* event)
{
    // Outside, it closes (QWidget's, for a popup); there the click is not
    // passed on.
    if (!rect().contains(event->position().toPoint()) &&
        no_replay_.contains(event->globalPosition().toPoint())) {
        setAttribute(Qt::WA_NoMouseReplay);
    }
    QFrame::mousePressEvent(event);
}

void BookmarkBubble::hideEvent(QHideEvent* event)
{
    Apply();  // closed by a click elsewhere, as a popup is
    QFrame::hideEvent(event);
}

void BookmarkBubble::Apply()
{
    if (std::exchange(done_, true) || store_.Find(id_) == nullptr) {
        return;  // removed meanwhile
    }
    // Left empty: the name it had.
    const QString name = name_->text().trimmed();
    if (!name.isEmpty()) {
        store_.Rename(id_, name);
    }
    const auto folder = folder_->currentData().value<BookmarkStore::Id>();
    if (store_.GetParent(id_) != folder) {
        store_.Move(id_, folder, -1);
        // Chosen here: where the next bookmark goes (待確認問題 5).
        store_.SetLastFolder(folder);
    }
}

}  // namespace tsuzuku
