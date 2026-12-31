#include "ui/WelcomeView.h"
#include "ui/PlainText.h"

#include <QAbstractButton>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QShowEvent>
#include <QVBoxLayout>

#include <algorithm>

#include "ui/Appearance.h"
#include "ui/Icons.h"
#include "ui/OverlayScrollBar.h"
#include "ui/ReadingHistoryText.h"
#include "ui/Theme.h"
#include "vfs/VfsNode.h"

namespace tsuzuku {

// A book of the welcome screen's list: its icon, its name, the page read to
// and when, drawn as a row of a list (the hover's background, the focus's
// frame). A click, Enter or Space chooses it.
class WelcomeBook : public QAbstractButton {
public:
    WelcomeBook(const ReadingHistory::Entry& entry, QWidget* parent)
        : QAbstractButton(parent),
          location_(entry.location),
          name_(entry.location.GetName()),
          page_(HistoryPageText(entry)),
          time_(HistoryTimeText(entry.updated, QDateTime::currentDateTime()))
    {
        setObjectName(QStringLiteral("welcomeBook"));
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        const bool archive = KindFromFileName(entry.location.GetName()) == NodeKind::Archive;
        icon_ = ThemedIcon(archive ? QStringLiteral("archive") : QStringLiteral("folder"));
        // Its name as the button's text with "&" doubled: not a key (code
        // review). Drawn as it is; a screen reader reads it so.
        setText(QString(name_).replace(u'&', QStringLiteral("&&")));
        setAccessibleName(name_);
        setAccessibleDescription(time_.isEmpty() ? page_ : page_ + QStringLiteral(", ") + time_);
        setToolTip(PlainToolTip(entry.location.ToDisplayString()));
    }

    const VfsPath& GetLocation() const { return location_; }
    const QString& GetPageText() const { return page_; }
    const QString& GetTimeText() const { return time_; }

    // The page's and the time's widths, the same in each row: they line up.
    void SetColumns(int page_width, int time_width)
    {
        page_width_ = page_width;
        time_width_ = time_width;
        updateGeometry();
        update();
    }

    QSize sizeHint() const override
    {
        const QFontMetrics metrics = fontMetrics();
        return QSize(LeftOfName() + metrics.horizontalAdvance(name_) + kColumnGap + page_width_ +
                         kColumnGap + time_width_ + kPadding,
                     metrics.height() + 2 * kVertical);
    }

    QSize minimumSizeHint() const override
    {
        // The name shortened to nothing at the least.
        return QSize(LeftOfName() + 2 * kColumnGap + page_width_ + time_width_ + kPadding,
                     sizeHint().height());
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        const QRect area = rect();
        // As a row of a list: the hover's background, also under the focus.
        if (isDown() || underMouse() || hasFocus()) {
            painter.fillRect(area, CurrentTheme().list_hover);
        }
        if (hasFocus()) {
            painter.setPen(palette().color(QPalette::Highlight));
            painter.drawRect(area.adjusted(0, 0, -1, -1));
        }
        const QFontMetrics metrics = fontMetrics();
        const int side = ToolBarIconSide(font());
        icon_.paint(&painter, QRect(kPadding, (height() - side) / 2, side, side), Qt::AlignCenter,
                    isEnabled() ? QIcon::Normal : QIcon::Disabled);
        const QRect time(area.right() - kPadding - time_width_ + 1, 0, time_width_, height());
        const QRect page(time.left() - kColumnGap - page_width_, 0, page_width_, height());
        const int left = LeftOfName();
        const QRect name(left, 0, std::max(0, page.left() - kColumnGap - left), height());
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(name, Qt::AlignLeft | Qt::AlignVCenter,
                         metrics.elidedText(name_, Qt::ElideRight, name.width()));
        painter.setPen(palette().color(QPalette::PlaceholderText));  // the secondary text
        painter.drawText(page, Qt::AlignRight | Qt::AlignVCenter, page_);
        painter.drawText(time, Qt::AlignRight | Qt::AlignVCenter, time_);
    }

    void keyPressEvent(QKeyEvent* event) override
    {
        const bool enter = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
        if (enter && (event->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier) {
            click();
            return;
        }
        QAbstractButton::keyPressEvent(event);
    }

    void changeEvent(QEvent* event) override
    {
        if (event->type() == QEvent::FontChange) {
            updateGeometry();
        }
        QAbstractButton::changeEvent(event);
    }

private:
    static constexpr int kPadding = 6;     // left and right of the row
    static constexpr int kVertical = 7;    // above and below its line
    static constexpr int kGap = 8;         // between the icon and the name
    static constexpr int kColumnGap = 16;  // before the page, before the time

    int LeftOfName() const { return kPadding + ToolBarIconSide(font()) + kGap; }

    VfsPath location_;
    QIcon icon_;
    QString name_;
    QString page_;
    QString time_;
    int page_width_ = 0;
    int time_width_ = 0;
};

namespace {

// A button drawn as a link (the style sheet's welcomeLink).
QPushButton* MakeLink(const QString& name, const QString& text, QWidget* parent)
{
    auto* link = new QPushButton(text, parent);
    link->setObjectName(name);
    link->setProperty("welcomeLink", true);
    link->setCursor(Qt::PointingHandCursor);
    link->setAutoDefault(true);  // Enter presses it, as Space does
    link->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    return link;
}

// Text said beside, in the secondary colour (the style sheet's welcomeNote).
QLabel* MakeNote(const QString& name, const QString& text, QWidget* parent)
{
    auto* note = new QLabel(text, parent);
    note->setObjectName(name);
    note->setProperty("welcomeNote", true);
    return note;
}

}  // namespace

WelcomeView::WelcomeView(QWidget* parent) : QScrollArea(parent)
{
    setObjectName(QStringLiteral("welcomeView"));
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(true);
    // Scrolled as the thumbnails are: the bars over the content.
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    (new OverlayScrollBar(Qt::Vertical, viewport(), this))->Follow(verticalScrollBar());
    (new OverlayScrollBar(Qt::Horizontal, viewport(), this))->Follow(horizontalScrollBar());

    auto* page = new QWidget(this);
    page->setObjectName(QStringLiteral("welcomePage"));
    auto* outer = new QHBoxLayout(page);
    outer->addStretch(1);
    column_ = new QWidget(page);
    outer->addWidget(column_, 12);
    outer->addStretch(1);
    auto* layout = new QVBoxLayout(column_);
    layout->setSpacing(10);
    layout->addStretch(1);

    // The program's name.
    auto* title_row = new QHBoxLayout;
    logo_ = new QLabel(column_);
    logo_->setObjectName(QStringLiteral("welcomeLogo"));
    auto* title = new QLabel(QStringLiteral("Tsuzuku"), column_);
    // Half as large again with a font size set (the style sheet's title, as
    // the About dialog's); twice with the system's.
    title->setObjectName(QStringLiteral("title"));
    QFont title_font = title->font();
    title_font.setPointSizeF(title_font.pointSizeF() * 2.0);
    title_font.setBold(true);
    title->setFont(title_font);
    title_row->addStretch(1);
    title_row->addWidget(logo_);
    title_row->addWidget(title);
    title_row->addStretch(1);
    layout->addLayout(title_row);
    layout->addSpacing(8);

    // Opening (as the File menu's): Open Folder the primary button.
    auto* buttons = new QHBoxLayout;
    open_folder_ =
        new QPushButton(OnAccentThemedIcon(QStringLiteral("folder")), tr("Open Folder…"), column_);
    open_folder_->setObjectName(QStringLiteral("welcomeOpenFolder"));
    open_folder_->setDefault(true);  // drawn as the primary button; Enter presses it
    open_file_ = new QPushButton(ThemedIcon(QStringLiteral("image")), tr("Open File…"), column_);
    open_file_->setObjectName(QStringLiteral("welcomeOpenFile"));
    open_file_->setAutoDefault(true);  // Enter presses it
    connect(open_folder_, &QPushButton::clicked, this, &WelcomeView::OpenFolderRequested);
    connect(open_file_, &QPushButton::clicked, this, &WelcomeView::OpenFileRequested);
    buttons->addStretch(1);
    buttons->addWidget(open_folder_);
    buttons->addSpacing(12);
    buttons->addWidget(open_file_);
    buttons->addStretch(1);
    layout->addLayout(buttons);
    QLabel* hint = MakeNote(QStringLiteral("welcomeDropHint"),
                            tr("You can also drop a folder, an image or an archive here"), column_);
    hint->setAlignment(Qt::AlignHCenter);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addSpacing(18);

    // The newest books.
    auto* recent = new QLabel(tr("Recently Read"), column_);
    recent->setObjectName(QStringLiteral("welcomeRecent"));
    QFont bold = recent->font();
    bold.setBold(true);
    recent->setFont(bold);
    layout->addWidget(recent);
    auto* line = new QFrame(column_);
    line->setObjectName(QStringLiteral("welcomeLine"));
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Plain);
    layout->addWidget(line);
    books_layout_ = new QVBoxLayout;
    books_layout_->setSpacing(0);
    layout->addLayout(books_layout_);
    no_history_ =
        MakeNote(QStringLiteral("welcomeNoHistory"), tr("No reading history yet"), column_);
    layout->addWidget(no_history_);
    all_history_ = MakeLink(QStringLiteral("welcomeAllHistory"), QString(), column_);
    connect(all_history_, &QPushButton::clicked, this, &WelcomeView::AllHistoryRequested);
    layout->addWidget(all_history_, 0, Qt::AlignLeft);
    layout->addSpacing(18);

    // The links, in a row.
    auto* links = new QHBoxLayout;
    links->setSpacing(8);
    links->addStretch(1);
    QPushButton* guide = MakeLink(QStringLiteral("welcomeUserGuide"), tr("User Guide"), column_);
    QPushButton* keys =
        MakeLink(QStringLiteral("welcomeShortcuts"), tr("Keyboard Shortcuts"), column_);
    QPushButton* settings = MakeLink(QStringLiteral("welcomeSettings"), tr("Settings"), column_);
    connect(guide, &QPushButton::clicked, this, &WelcomeView::UserGuideRequested);
    connect(keys, &QPushButton::clicked, this, &WelcomeView::ShortcutsRequested);
    connect(settings, &QPushButton::clicked, this, &WelcomeView::SettingsRequested);
    for (QPushButton* link : {guide, keys, settings}) {
        if (link != guide) {
            links->addWidget(MakeNote(QStringLiteral("welcomeDot"), QStringLiteral("·"), column_));
        }
        links->addWidget(link);
    }
    links->addStretch(1);
    layout->addLayout(links);
    layout->addStretch(1);

    setWidget(page);
    // The view given the keys: Open Folder (Enter opens it).
    setFocusProxy(open_folder_);
    SetAllHistoryKey({});
    UpdateBooks();
}

void WelcomeView::SetEntries(const QList<ReadingHistory::Entry>& entries)
{
    entries_ = entries.mid(0, kRecentHistoryEntries);
    if (isVisible()) {
        UpdateBooks();
    } else {
        books_stale_ = true;  // listed as it shows
    }
}

void WelcomeView::SetAllHistoryKey(const QKeySequence& key)
{
    all_history_key_ = key;
    const QString text = tr("Reading History Manager…");
    all_history_->setText(key.isEmpty() ? text
                                        : tr("%1 (%2)", "a link and its key")
                                              .arg(text, key.toString(QKeySequence::NativeText)));
}

QList<VfsPath> WelcomeView::GetListedLocations() const
{
    QList<VfsPath> locations;
    for (const WelcomeBook* book : books_) {
        locations << book->GetLocation();
    }
    return locations;
}

bool WelcomeView::event(QEvent* event)
{
    // The focus in it (a key event goes up from the focus to its parents):
    // its own, as the button's or the book's key press.
    if (event->type() == QEvent::ShortcutOverride) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool press = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter ||
                           key->key() == Qt::Key_Space;
        if (press && (key->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier) {
            event->accept();
            return true;
        }
    }
    return QScrollArea::event(event);
}

void WelcomeView::changeEvent(QEvent* event)
{
    QScrollArea::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
        // Once every widget has its new font (the style sheet polishes them
        // one by one).
        QMetaObject::invokeMethod(this, &WelcomeView::UpdateWidths, Qt::QueuedConnection);
    }
}

void WelcomeView::showEvent(QShowEvent* event)
{
    QScrollArea::showEvent(event);
    if (!event->spontaneous() || books_stale_) {
        UpdateBooks();  // today's times as of now
    }
}

void WelcomeView::contextMenuEvent(QContextMenuEvent* event)
{
    event->accept();  // no menu: no location to act on
}

void WelcomeView::UpdateBooks()
{
    books_stale_ = false;
    // The focus on a book: on the one at its place again.
    qsizetype focused = -1;
    for (qsizetype i = 0; i < books_.size(); ++i) {
        if (books_.at(i)->hasFocus()) {
            focused = i;
        }
    }
    // Later: one of them may be the one whose click led here.
    for (WelcomeBook* book : std::as_const(books_)) {
        book->hide();
        books_layout_->removeWidget(book);
        book->deleteLater();
    }
    books_.clear();
    QWidget* before = open_file_;
    for (const ReadingHistory::Entry& entry : std::as_const(entries_)) {
        auto* book = new WelcomeBook(entry, column_);
        const VfsPath location = entry.location;
        connect(book, &QAbstractButton::clicked, this,
                [this, location] { emit EntryRequested(location); });
        books_layout_->addWidget(book);
        // Now, not later as a layout shows a new child of a shown widget:
        // the focus goes on to it below.
        book->show();
        books_ << book;
        // Tab goes down the list, between Open File and the links.
        setTabOrder(before, book);
        before = book;
    }
    setTabOrder(before, all_history_);
    no_history_->setVisible(entries_.isEmpty());
    all_history_->setVisible(!entries_.isEmpty());
    UpdateWidths();
    if (focused >= 0) {
        if (!books_.isEmpty()) {
            books_.at(std::min(focused, books_.size() - 1))->setFocus(Qt::OtherFocusReason);
        } else {
            open_folder_->setFocus(Qt::OtherFocusReason);
        }
    }
}

void WelcomeView::UpdateWidths()
{
    // As wide as so many characters of its font, the style sheet's.
    const QFontMetrics metrics = column_->fontMetrics();
    const int em = metrics.height();
    column_->setMinimumWidth(18 * em);
    column_->setMaximumWidth(34 * em);
    const int side = ToolBarIconSide(column_->font());
    for (QPushButton* button : {open_folder_, open_file_}) {
        button->setIconSize(QSize(side, side));
        // Wider than their text, as the mock-up's; room left between them at
        // 32 points.
        button->setMinimumWidth(metrics.horizontalAdvance(button->text()) + side + 2 * em);
    }
    logo_->setPixmap(AppIcon().pixmap(QSize(2 * em, 2 * em), devicePixelRatioF()));
    // The books' pages and times line up: as wide as the widest of them,
    // the time at least as wide as today's.
    int page_width = 0;
    const QDateTime now = QDateTime::currentDateTime();
    int time_width =
        metrics.horizontalAdvance(HistoryTimeText(QDateTime(now.date(), QTime(0, 0)), now));
    for (const WelcomeBook* book : std::as_const(books_)) {
        page_width =
            std::max(page_width, book->fontMetrics().horizontalAdvance(book->GetPageText()));
        time_width =
            std::max(time_width, book->fontMetrics().horizontalAdvance(book->GetTimeText()));
    }
    for (WelcomeBook* book : std::as_const(books_)) {
        book->SetColumns(page_width, time_width);
    }
}

}  // namespace tsuzuku
