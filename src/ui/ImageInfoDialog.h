#pragma once

#include <QDialog>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>
#include <utility>

#include "image/PageLoader.h"
#include "vfs/VfsNode.h"

class QTextEdit;

namespace tsuzuku {

class ImageLoader;
class TaskScheduler;

// The image information (docs/milestones/M10-progress-diagnostics.md, 圖 2):
// a window beside the main one, about the image it is given, which the main
// window keeps as the current image (the current item of the thumbnail view,
// or the page in the preview mode). The image is read and decoded again in the
// background, whole, as the preview mode shows it at 100%, so that both modes
// show the same facts and times. The text can be selected; Copy puts it all on
// the clipboard.
class ImageInfoDialog : public QDialog {
    Q_OBJECT

public:
    // loader and scheduler load the images: they must outlive the dialog.
    ImageInfoDialog(const ImageLoader& loader, TaskScheduler& scheduler, QWidget* parent = nullptr);

    // The image to describe, an item as listed; none when the current item is
    // not an image. Loaded unless it is the file described already (the same
    // path, and the same size and date where both nodes have them): then
    // only what is listed about its file (size, date) is shown again.
    void SetImage(const std::optional<VfsNode>& image, bool may_download = true);

    // The image given is being loaded.
    bool IsLoading() const;

    // The path of the image described; none without one.
    std::optional<VfsPath> GetImagePath() const;
    // The image described is a file only in the cloud, not read (SetImage()'s
    // may_download false): asked for again, it is read.
    bool IsLeftInTheCloud() const { return in_the_cloud_; }

    // What is shown, a line for each item, as Copy puts it on the clipboard.
    QString GetText() const;

signals:
    // What the image given is like, or why it could not be loaded, is shown.
    void ImageShown();
    // The dialog was shown or hidden.
    void ShownChanged(bool shown);

protected:
    void showEvent(QShowEvent* event) override;
    // Closed: the loading stops, and the image is loaded again when shown.
    // Hidden by the system (minimized), nothing changes.
    void hideEvent(QHideEvent* event) override;
    // The theme changed: the names in its colour (AP-04, M31.5). A font
    // changed while hidden: sized by it again (R3-U05, M31.5).
    void changeEvent(QEvent* event) override;

private:
    using Row = std::pair<QString, QString>;  // the item and its value

    void OnLoaded(const LoadedPage& page);
    // The size in lines of the font, within the screen (R3-U05, M31.5).
    void FitToFont();
    // Shows the rows of the file, then those of the image (or a note).
    void ShowRows();
    void OnCopy();

    PageLoader loader_;
    std::optional<VfsNode> image_;
    bool loaded_ = false;  // image_'s facts are known (or why they are not)
    // image_ only in the cloud, not read (SetImage()'s may_download false).
    bool in_the_cloud_ = false;
    QList<Row> facts_;      // what loading the image told, or why it failed
    QStringList warnings_;  // the decoder's, in English
    QList<Row> rows_;       // shown: the file's, then facts_ (or "Loading…")
    QTextEdit* info_ = nullptr;
};

}  // namespace tsuzuku
