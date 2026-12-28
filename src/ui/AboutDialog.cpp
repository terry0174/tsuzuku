#include "ui/AboutDialog.h"

#include <algorithm>

#include <QClipboard>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStringList>
#include <QUrl>
#include <QVBoxLayout>

#include "core/AppPaths.h"
#include "diagnostics/EnvironmentInfo.h"
#include "ui/SystemOpen.h"

namespace tsuzuku {

namespace {

// A file the packages put beside the executable, or in ../share/doc/tsuzuku;
// empty when there is none.
QString PackagedFile(const QString& app_dir, const QString& name)
{
    for (const QString& folder : {app_dir, app_dir + QStringLiteral("/../share/doc/tsuzuku")}) {
        const QString path = QDir::cleanPath(QDir(folder).filePath(name));
        if (QFileInfo(path).isFile()) {
            return path;
        }
    }
    return {};
}

}  // namespace

AboutDialog::AboutDialog(const EnvironmentInfo& environment, const AppPaths& paths, QWidget* parent)
    : AboutDialog(environment, paths, QCoreApplication::applicationDirPath(), parent)
{
}

AboutDialog::AboutDialog(const EnvironmentInfo& environment, const AppPaths& paths,
                         const QString& app_dir, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("About Tsuzuku"));

    auto* title = new QLabel(QStringLiteral("Tsuzuku %1").arg(environment.app_version), this);
    title->setObjectName(QStringLiteral("title"));
    QFont title_font = title->font();
    title_font.setPointSizeF(title_font.pointSizeF() * 1.5);
    title_font.setBold(true);
    title->setFont(title_font);

    auto* license = new QLabel(BuildLicenseText(app_dir), this);
    license->setObjectName(QStringLiteral("license"));
    license->setTextFormat(Qt::RichText);
    license->setWordWrap(true);
    // Tab goes to the links, Enter opens one (R3-U09, M31.5).
    license->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    // In the system's text editor, or a message when there is none (WSL).
    connect(license, &QLabel::linkActivated, this, &AboutDialog::OnLinkActivated);

    report_ = new QPlainTextEdit(BuildReport(environment, paths), this);
    report_->setObjectName(QStringLiteral("report"));
    report_->setReadOnly(true);
    report_->setLineWrapMode(QPlainTextEdit::NoWrap);
    report_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    auto* buttons = new QDialogButtonBox(this);
    QPushButton* copy = buttons->addButton(tr("&Copy"), QDialogButtonBox::ActionRole);
    copy->setObjectName(QStringLiteral("copyButton"));
    QPushButton* close = buttons->addButton(tr("Close"), QDialogButtonBox::RejectRole);
    close->setObjectName(QStringLiteral("closeButton"));
    close->setDefault(true);
    connect(copy, &QPushButton::clicked, this, &AboutDialog::OnCopy);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(title);
    layout->addWidget(license);
    layout->addWidget(report_, 1);
    layout->addWidget(buttons);
    // The license line, wrapped at the dialog's width, adds to its height:
    // at a large font the report keeps its room (M20). Measured in the fonts
    // of the theme, which polishing gives; at least what the layout needs.
    constexpr int kWidth = 640;
    constexpr int kHeight = 440;
    ensurePolished();
    const QMargins margins = layout->contentsMargins();
    const int license_height = license->heightForWidth(kWidth - margins.left() - margins.right());
    resize(kWidth, std::max(kHeight + layout->spacing() + license_height,
                            layout->totalHeightForWidth(kWidth)));
}

QString AboutDialog::GetReport() const
{
    return report_->toPlainText();
}

QString AboutDialog::BuildReport(const EnvironmentInfo& environment, const AppPaths& paths)
{
    QStringList lines{
        QStringLiteral("Tsuzuku %1").arg(environment.app_version),
        QStringLiteral("Qt %1").arg(environment.qt_version),
        environment.os,
        QString(),
    };
    for (const LibraryVersion& library : environment.libraries) {
        lines << QStringLiteral("%1 %2").arg(library.name, library.version);
    }
    lines << QString();
    lines << tr("AV1 decoder: %1")
                 .arg(environment.av1_decoder.isEmpty() ? tr("none") : environment.av1_decoder);
    lines << tr("Image formats read by Qt: %1")
                 .arg(environment.qt_image_formats.join(QStringLiteral(", ")));
    if (!environment.missing_filename_encodings.isEmpty()) {
        lines << tr("File name encodings not available: %1")
                     .arg(environment.missing_filename_encodings.join(QStringLiteral(", ")));
    }
    lines << QString();

    QString mode;
    if (paths.GetMode() == AppPaths::Mode::Portable) {
        mode = tr("portable");
    } else if (paths.GetPortableFallbackReason().isEmpty()) {
        mode = tr("standard");
    } else {
        mode = tr("standard (portable mode is off: %1)").arg(paths.GetPortableFallbackReason());
    }
    lines << tr("Mode: %1").arg(mode);
    lines << tr("Settings file: %1").arg(QDir::toNativeSeparators(paths.GetSettingsFile()));
    lines << tr("Data folder: %1").arg(QDir::toNativeSeparators(paths.GetDataDir()));
    lines << tr("Cache folder: %1").arg(QDir::toNativeSeparators(paths.GetCacheDir()));
    lines << tr("Log folder: %1").arg(QDir::toNativeSeparators(paths.GetLogDir()));
    // The program's folder may be in it too, in the reason portable mode is
    // off.
    return HideHome(lines.join(QLatin1Char('\n')), QDir::homePath());
}

QString AboutDialog::HideHome(const QString& text, const QString& home)
{
    const QString native = QDir::toNativeSeparators(QDir::cleanPath(home));
    if (home.isEmpty() || QDir(home).isRoot()) {
        return text;  // every path would be in it
    }
#ifdef Q_OS_WIN
    const QString variable = QStringLiteral("%USERPROFILE%");
    constexpr Qt::CaseSensitivity kCase = Qt::CaseInsensitive;
#else
    const QString variable = QStringLiteral("~");
    constexpr Qt::CaseSensitivity kCase = Qt::CaseSensitive;
#endif
    // The folder itself or one in it, a path on its own: not the folder Ann2
    // beside the home folder Ann, nor /home/ann in /mnt/home/ann.
    const auto ends = [&text](qsizetype at) {
        return at == text.size() || text.at(at) == QDir::separator() || text.at(at) == u'\n' ||
               text.at(at) == u'\r';
    };
    const auto starts = [&text](qsizetype at) {
        return at == 0 || !(text.at(at - 1).isLetterOrNumber() || text.at(at - 1) == u'/' ||
                            text.at(at - 1) == u'\\');
    };
    QString result;
    qsizetype from = 0;
    for (qsizetype at = text.indexOf(native, 0, kCase); at >= 0;
         at = text.indexOf(native, at + 1, kCase)) {
        if (at < from || !starts(at) || !ends(at + native.size())) {
            continue;
        }
        result += QStringView(text).sliced(from, at - from);
        result += variable;
        from = at + native.size();
    }
    result += QStringView(text).sliced(from);
    return result;
}

QString AboutDialog::BuildLicenseText(const QString& app_dir)
{
    // The URL escaped too: an encoded URL keeps & as it is, and the label's
    // parser would read a folder named like an entity ("a&amp;b") as one
    // (M20 code review).
    const auto link = [](const QString& file, const QString& text) {
        return QStringLiteral("<a href=\"%1\">%2</a>")
            .arg(QUrl::fromLocalFile(file).toString(QUrl::FullyEncoded).toHtmlEscaped(),
                 text.toHtmlEscaped());
    };
    QStringList parts{tr("Licensed under the GNU GPL, version 3 or later").toHtmlEscaped()};
    const QString license = PackagedFile(app_dir, QStringLiteral("LICENSE.txt"));
    if (!license.isEmpty()) {
        parts << link(license, tr("License"));
    }
    const QString notices = PackagedFile(app_dir, QStringLiteral("THIRD-PARTY-NOTICES.txt"));
    if (!notices.isEmpty()) {
        parts << link(notices, tr("Third-party software"));
    }
    return parts.join(QStringLiteral(" \u00B7 "));
}

void AboutDialog::OnCopy()
{
    QGuiApplication::clipboard()->setText(GetReport());
}

void AboutDialog::OnLinkActivated(const QString& link)
{
    const QString file = QUrl(link).toLocalFile();
    const QString failure = QFileInfo(file).fileName() == QStringLiteral("LICENSE.txt")
                                ? tr("The license could not be opened.")
                                : tr("The third-party notices could not be opened.");
    SystemOpen::Open(this, file, failure);
}

}  // namespace tsuzuku
