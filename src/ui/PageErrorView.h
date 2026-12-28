#pragma once

#include <QColor>
#include <QWidget>

#include "diagnostics/LoadError.h"
#include "vfs/VfsError.h"

class QLabel;

namespace tsuzuku {

// The error placeholder of a page that cannot be shown (docs/milestones/
// M7-preview-mode.md, 圖 5; the reading mode's too, M14), and of a folder or
// archive that cannot be opened in the thumbnail view (docs/milestones/
// M17-rar-7z.md, M17-01): an icon, a title, and why it failed, its name, its
// path, its format and the library's message in text that can be selected and
// copied, each on a line of its own. The icon is the error icon only for what
// was not expected; what is not supported (M17-02) and what is larger than a
// limit have icons of their own (FailureIconName(), docs/milestones/
// M25-fixes-and-release.md, M25-02). Over a
// panel's viewport it is see-through: what is beside the text (its
// background, a click, a drag, the wheel) is the panel's; the text takes the
// clicks, to be selected. Named "errorView", its labels "errorIcon",
// "errorTitle", "errorReason", "errorName", "errorPath", "errorFormat" and
// "errorDetail", the last five in "errorDetails".
class PageErrorView : public QWidget {
    Q_OBJECT

public:
    explicit PageErrorView(QWidget* parent = nullptr);

    // Shows error, of a page: "This image cannot be shown". The icon is
    // drawn now, in the colours of the theme as it is.
    void SetError(const LoadError& error);
    // The error SetError() shows; a default one after SetListingError().
    const LoadError& GetError() const { return error_; }

    // Shows why the folder or archive at error.path cannot be listed under
    // title, e.g. "Cannot open this archive": ListingErrorText(), the name
    // and the path, then detail (the library's or system's message) when not
    // empty; no format.
    void SetListingError(const QString& title, const VfsError& error, const QString& detail);

    // The colour of the text: on a page background of its own (M27,
    // ColorsOfPages()), one that is clear on it; not valid, the theme's.
    // The icons keep theirs.
    void SetTextColor(const QColor& color);

protected:
    // A screen of another scale: the icon drawn at it.
    bool event(QEvent* event) override;

private:
    // The icon of icon_name_ at the scale of the screen.
    void ShowIcon();
    // The lines from reason on; empty ones hidden. Draws the icon, of
    // FailureIconName().
    void SetLines(const QString& icon, const QString& reason, const VfsPath& path,
                  const QString& format, const QString& detail);

    LoadError error_;
    QLabel* icon_ = nullptr;
    QString icon_name_;  // SetLines()'s
    QLabel* title_ = nullptr;
    QLabel* reason_ = nullptr;
    QLabel* name_ = nullptr;
    QLabel* path_ = nullptr;
    QLabel* format_ = nullptr;
    QLabel* detail_ = nullptr;
    QWidget* details_ = nullptr;  // the labels after the title (M16)
};

}  // namespace tsuzuku
