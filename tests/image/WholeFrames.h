#pragma once

#include <QByteArray>
#include <QList>
#include <QtEndian>

#include "TestImages.h"
#include "image/ImageLoader.h"

namespace tsuzuku::test {

inline QByteArray Le32(qsizetype value)
{
    const auto le = qToLittleEndian<quint32>(static_cast<quint32>(value));
    return QByteArray(reinterpret_cast<const char*>(&le), 4);
}

// The two whole opaque frames of webp/animated.webp (a pattern, then the
// pattern turned round), 500 ms each, over again until there are count:
// frames that can each be decoded on their own (docs/milestones/
// M12-animation.md, 同時解碼). Frame broken, if any, cannot be decoded: its
// image is cut after the header.
inline QByteArray WholeFrames(int count, int broken = -1)
{
    const QByteArray webp = ReadTestImage(QStringLiteral("webp/animated.webp"));
    QByteArray body("WEBP");
    QList<QByteArray> frames;
    for (qsizetype at = 12; at + 8 <= webp.size();) {
        const auto size = qFromLittleEndian<quint32>(webp.constData() + at + 4);
        const QByteArray chunk = webp.mid(at, 8 + size + size % 2);
        if (chunk.startsWith("ANMF")) {
            frames.append(chunk);
        } else {
            body += chunk;  // VP8X, ANIM
        }
        at += chunk.size();
    }
    for (int i = 0; i < count; ++i) {
        QByteArray frame = frames.at(i % frames.size());
        if (i == broken) {
            // Its 16 bytes (where, how long), then a VP8L chunk of the
            // signature, the header (size, alpha) and 2 bytes of the image.
            const QByteArray image = frame.mid(8 + 16 + 8, 7);
            const QByteArray payload = frame.mid(8, 16) + "VP8L" + Le32(7) + image + '\0';
            frame = "ANMF" + Le32(payload.size()) + payload;
        }
        body += frame;
    }
    return "RIFF" + Le32(body.size()) + body;
}

// webp/animated-one-frame.webp with an unknown chunk after its frame, past
// the start that the header's read reads (ImageLoader::kHeaderReadSize): from
// its start an animation, by its header's flag; loaded, of one frame (docs/
// milestones/M24-core-fixes.md, 3.6).
inline QByteArray LargeOneFrameAnimation()
{
    const QByteArray webp = ReadTestImage(QStringLiteral("webp/animated-one-frame.webp"));
    const QByteArray padding(ImageLoader::kHeaderReadSize, '\0');
    const QByteArray body = webp.mid(8) + "PADD" + Le32(padding.size()) + padding;
    return "RIFF" + Le32(body.size()) + body;
}

}  // namespace tsuzuku::test
