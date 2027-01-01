#include "ui/SizeText.h"

#include <QCoreApplication>

#include <iterator>

namespace tsuzuku {

QString FileSizeText(qint64 bytes, const QLocale& locale)
{
    if (bytes < 1024) {
        return QCoreApplication::translate("SizeText", "%1 bytes").arg(locale.toString(bytes));
    }
    static constexpr QLatin1StringView kUnits[] = {
        QLatin1StringView("KB"), QLatin1StringView("MB"), QLatin1StringView("GB"),
        QLatin1StringView("TB"), QLatin1StringView("PB"), QLatin1StringView("EB")};
    double value = static_cast<double>(bytes) / 1024;
    std::size_t unit = 0;
    // From 1023.995 on it would read 1024.00: the next unit then.
    while (value >= 1023.995 && unit + 1 < std::size(kUnits)) {
        value /= 1024;
        ++unit;
    }
    return QStringLiteral("%1 %2").arg(locale.toString(value, 'f', 2), kUnits[unit]);
}

}  // namespace tsuzuku
