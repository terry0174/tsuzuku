#pragma once

#include <QDialog>

class QPlainTextEdit;

namespace tsuzuku {

class AppPaths;
struct EnvironmentInfo;

// The About dialog: the version, the versions of Qt and the libraries, and
// where the data is stored. The Copy button puts the report on the clipboard
// for bug reports.
class AboutDialog : public QDialog {
    Q_OBJECT

public:
    AboutDialog(const EnvironmentInfo& environment, const AppPaths& paths,
                QWidget* parent = nullptr);

    // The report shown in the dialog and copied by the Copy button.
    QString GetReport() const;

private:
    static QString BuildReport(const EnvironmentInfo& environment, const AppPaths& paths);
    void OnCopy();

    QPlainTextEdit* report_ = nullptr;
};

}  // namespace tsuzuku
