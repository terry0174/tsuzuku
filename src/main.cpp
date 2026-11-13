// Temporary entry point until the main window exists (M1 work item 8): shows
// the environment report, which checks that every library is linked.

#include <QApplication>
#include <QLabel>

#include "diagnostics/EnvironmentInfo.h"

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    QLabel report(tsuzuku::EnvironmentInfo::Collect().ToText());
    report.setWindowTitle(QStringLiteral("Tsuzuku"));
    report.setMargin(16);
    report.setTextInteractionFlags(Qt::TextSelectableByMouse);
    report.show();
    return app.exec();
}
