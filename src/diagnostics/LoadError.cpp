#include "diagnostics/LoadError.h"

#include <QStringList>

namespace tsuzuku {

namespace {

QString StageName(LoadError::Stage stage)
{
    switch (stage) {
        case LoadError::Stage::Read:
            return QStringLiteral("Read");
        case LoadError::Stage::Decode:
            return QStringLiteral("Decode");
        case LoadError::Stage::Scale:
            return QStringLiteral("Scale");
    }
    return QStringLiteral("Load");
}

QString ReasonName(LoadError::Reason reason)
{
    switch (reason) {
        case LoadError::Reason::ReadFailed:
            return QStringLiteral("read failed");
        case LoadError::Reason::UnknownFormat:
            return QStringLiteral("unknown format");
        case LoadError::Reason::UnsupportedFormat:
            return QStringLiteral("unsupported format");
        case LoadError::Reason::TooLarge:
            return QStringLiteral("too large");
        case LoadError::Reason::Corrupt:
            return QStringLiteral("corrupt");
        case LoadError::Reason::OutOfMemory:
            return QStringLiteral("out of memory");
        case LoadError::Reason::Other:
            break;
    }
    return QStringLiteral("other");
}

}  // namespace

QString LoadError::ToLogString() const
{
    QString line = QStringLiteral("%1 failed (%2): %3")
                       .arg(StageName(stage), ReasonName(reason), path.ToDisplayString());
    QStringList source;
    if (!detected_format.isEmpty()) {
        source << detected_format;
    }
    if (!decoder.isEmpty()) {
        source << decoder;
    }
    if (!source.isEmpty()) {
        line += QStringLiteral(" [%1]").arg(source.join(QStringLiteral(", ")));
    }
    if (read_error) {
        line += QStringLiteral(" - ") + read_error->ToLogString();
    }
    if (!message.isEmpty()) {
        line += QLatin1Char(' ') + message;
    }
    return line;
}

}  // namespace tsuzuku
