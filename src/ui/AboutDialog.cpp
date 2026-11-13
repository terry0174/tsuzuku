#include "ui/AboutDialog.h"

#include <QClipboard>
#include <QDialogButtonBox>
#include <QDir>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "core/AppPaths.h"
#include "diagnostics/EnvironmentInfo.h"

namespace tsuzuku {

AboutDialog::AboutDialog(const EnvironmentInfo& environment, const AppPaths& paths, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("About Tsuzuku"));
    resize(640, 440);

    auto* title = new QLabel(QStringLiteral("Tsuzuku %1").arg(environment.app_version), this);
    title->setObjectName(QStringLiteral("title"));
    QFont title_font = title->font();
    title_font.setPointSizeF(title_font.pointSizeF() * 1.5);
    title_font.setBold(true);
    title->setFont(title_font);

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
    layout->addWidget(report_, 1);
    layout->addWidget(buttons);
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
    return lines.join(QLatin1Char('\n'));
}

void AboutDialog::OnCopy()
{
    QGuiApplication::clipboard()->setText(GetReport());
}

}  // namespace tsuzuku
