#pragma once

#include <QDialog>

class QPlainTextEdit;

namespace tsuzuku {

class AppPaths;
struct EnvironmentInfo;

// The About dialog: the version, the license, the versions of Qt and the
// libraries, and where the data is stored. The Copy button puts the report on
// the clipboard for bug reports.
class AboutDialog : public QDialog {
    Q_OBJECT

public:
    // The license and the third-party notices are looked for beside the
    // program's executable.
    AboutDialog(const EnvironmentInfo& environment, const AppPaths& paths,
                QWidget* parent = nullptr);
    // app_dir: the folder of the executable, where the packages put the
    // license files (docs/milestones/M20-packaging-release.md).
    AboutDialog(const EnvironmentInfo& environment, const AppPaths& paths, const QString& app_dir,
                QWidget* parent = nullptr);

    // The report shown in the dialog and copied by the Copy button.
    QString GetReport() const;

    // text with the folders in home written from %USERPROFILE% (Windows) or
    // ~ (the others), as the report has them (R3-U09, M31.5): copied into a
    // report of a problem, the full path had the user's name.
    static QString HideHome(const QString& text, const QString& home);

private:
    static QString BuildReport(const EnvironmentInfo& environment, const AppPaths& paths);
    // The program's license, with links to LICENSE.txt and
    // THIRD-PARTY-NOTICES.txt where the packages put them: beside the
    // executable (Windows), or in ../share/doc/tsuzuku (the Linux AppImage).
    // A build that was not packaged has neither: no links.
    static QString BuildLicenseText(const QString& app_dir);
    void OnCopy();
    // A link of the license line: its file opened with the system's program,
    // or a message that says it could not be, and where it is (M20-R4).
    void OnLinkActivated(const QString& link);

    QPlainTextEdit* report_ = nullptr;
};

}  // namespace tsuzuku
