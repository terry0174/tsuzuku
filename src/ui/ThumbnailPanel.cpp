#include "ui/ThumbnailPanel.h"

#include <QApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QMouseEvent>
#include <QStackedLayout>
#include <QVBoxLayout>

#include <algorithm>

#include "ui/ThumbnailDelegate.h"
#include "ui/ThumbnailModel.h"

namespace tsuzuku {

namespace {

// "Loading…" appears only for listings that take longer than this, so that
// quick ones do not flash it.
constexpr int kLoadingDelayMs = 300;

}  // namespace

ThumbnailPanel::ThumbnailPanel(ContentNavigator& navigator, int thumbnail_size, QWidget* parent)
    : QWidget(parent), navigator_(navigator), thumbnail_size_(thumbnail_size)
{
    model_ = new ThumbnailModel(this);
    delegate_ = new ThumbnailDelegate(this);

    list_ = new QListView(this);
    list_->setObjectName(QStringLiteral("thumbnailList"));
    list_->setViewMode(QListView::IconMode);
    list_->setFlow(QListView::LeftToRight);
    list_->setWrapping(true);
    list_->setResizeMode(QListView::Adjust);
    list_->setMovement(QListView::Static);
    list_->setUniformItemSizes(true);  // the layout does not ask every item for its size
    list_->setSpacing(0);
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    list_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list_->setItemDelegate(delegate_);
    list_->setModel(model_);
    list_->installEventFilter(this);
    list_->viewport()->installEventFilter(this);

    message_page_ = new QWidget(this);
    message_ = new QLabel(message_page_);
    message_->setObjectName(QStringLiteral("messageLabel"));
    message_->setAlignment(Qt::AlignCenter);
    message_->setWordWrap(true);
    detail_ = new QLabel(message_page_);
    detail_->setObjectName(QStringLiteral("detailLabel"));
    detail_->setAlignment(Qt::AlignCenter);
    detail_->setWordWrap(true);
    detail_->setTextFormat(Qt::PlainText);
    detail_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* message_layout = new QVBoxLayout(message_page_);
    message_layout->addStretch();
    message_layout->addWidget(message_);
    message_layout->addWidget(detail_);
    message_layout->addStretch();

    pages_ = new QStackedLayout(this);
    pages_->addWidget(list_);
    pages_->addWidget(message_page_);

    loading_delay_.setSingleShot(true);
    loading_delay_.setInterval(kLoadingDelayMs);
    connect(&loading_delay_, &QTimer::timeout, this, &ThumbnailPanel::OnLoadingDelayElapsed);
    connect(&navigator_, &ContentNavigator::LocationChanged, this,
            &ThumbnailPanel::OnLocationChanged);
    connect(&navigator_, &ContentNavigator::ItemsReady, this, &ThumbnailPanel::OnItemsReady);
    connect(list_, &QAbstractItemView::doubleClicked, this, &ThumbnailPanel::ActivateCurrent);
    connect(list_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            &ThumbnailPanel::SelectedNodeChanged);

    UpdateCellSize();
}

void ThumbnailPanel::SetThumbnailSize(int size)
{
    thumbnail_size_ = size;
    UpdateCellSize();
}

QSize ThumbnailPanel::GetCellSize() const
{
    return list_->gridSize();
}

void ThumbnailPanel::ShowWelcome()
{
    loading_delay_.stop();
    model_->SetNodes({});
    ShowMessage(tr("Drop a folder or image here, or open one from the File menu"));
    emit SelectedNodeChanged();
}

const VfsNode* ThumbnailPanel::GetSelectedNode() const
{
    const QModelIndexList selected = list_->selectionModel()->selectedIndexes();
    return selected.isEmpty() ? nullptr : model_->GetNode(selected.first().row());
}

void ThumbnailPanel::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::FontChange) {
        UpdateCellSize();
    }
    QWidget::changeEvent(event);
}

bool ThumbnailPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == list_->viewport() && event->type() == QEvent::MouseButtonPress) {
        // The side buttons of the mouse move back and forward, as in a browser.
        const auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::XButton1) {
            navigator_.GoBack();
            return true;
        }
        if (mouse->button() == Qt::XButton2) {
            navigator_.GoForward();
            return true;
        }
    }
    if (watched == list_ && event->type() == QEvent::KeyPress) {
        // Handled here rather than by QListView, which on macOS starts editing
        // on Return instead of activating the item.
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        if (enter && (key->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier) {
            ActivateCurrent();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ThumbnailPanel::OnLocationChanged()
{
    if (navigator_.GetLocation().host.isEmpty()) {
        ShowWelcome();  // the navigator was cleared
        return;
    }
    model_->SetNodes({});
    ShowList();
    loading_delay_.start();
    emit SelectedNodeChanged();
}

void ThumbnailPanel::OnItemsReady()
{
    loading_delay_.stop();
    if (const std::optional<VfsError> error = navigator_.GetError()) {
        model_->SetNodes({});
        QString reason;
        switch (error->kind) {
            case VfsError::Kind::NotFound:
                reason = tr("Not found");
                break;
            case VfsError::Kind::AccessDenied:
                reason = tr("Access denied");
                break;
            case VfsError::Kind::NotAFolder:
                reason = tr("Not a folder");
                break;
            case VfsError::Kind::Unsupported:
                reason = tr("Not supported yet");
                break;
            case VfsError::Kind::Other:
                reason = tr("Cannot read");
                break;
        }
        QString detail = tr("%1: %2").arg(reason, error->path.ToDisplayString());
        if (error->kind == VfsError::Kind::Other && !error->detail.isEmpty()) {
            detail += u'\n' + error->detail;
        }
        ShowMessage(tr("Cannot open this folder"), detail);
        emit SelectedNodeChanged();
        return;
    }

    const QList<VfsNode> items = navigator_.GetItems();
    model_->SetNodes(items);
    if (items.isEmpty()) {
        ShowMessage(tr("This folder is empty"));
        emit SelectedNodeChanged();
        return;
    }
    ShowList();
    int row = 0;
    if (const std::optional<VfsPath> selection = navigator_.GetSelection()) {
        row = std::max(model_->FindRow(*selection), 0);
    }
    const QModelIndex index = model_->index(row);
    list_->setCurrentIndex(index);
    list_->scrollTo(index, QAbstractItemView::PositionAtCenter);
}

void ThumbnailPanel::OnLoadingDelayElapsed()
{
    if (navigator_.IsListing()) {
        ShowMessage(tr("Loading…"), navigator_.GetLocation().ToDisplayString());
    }
}

void ThumbnailPanel::ShowList()
{
    const bool had_focus = message_page_->isAncestorOf(QApplication::focusWidget());
    pages_->setCurrentWidget(list_);
    if (had_focus || QApplication::focusWidget() == nullptr) {
        list_->setFocus();
    }
}

void ThumbnailPanel::ShowMessage(const QString& message, const QString& detail)
{
    message_->setText(message);
    detail_->setText(detail);
    detail_->setVisible(!detail.isEmpty());
    pages_->setCurrentWidget(message_page_);
}

void ThumbnailPanel::UpdateCellSize()
{
    const ThumbnailDelegate::Layout layout =
        ThumbnailDelegate::ComputeLayout(thumbnail_size_, fontMetrics());
    delegate_->SetThumbnailSize(thumbnail_size_);
    list_->setIconSize(layout.icon);
    list_->setGridSize(layout.cell);
}

void ThumbnailPanel::ActivateCurrent()
{
    if (const VfsNode* node = model_->GetNode(list_->currentIndex().row())) {
        emit ItemActivated(*node);
    }
}

}  // namespace tsuzuku
