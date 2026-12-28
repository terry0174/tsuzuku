#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include <optional>

#include "core/MemoryEstimate.h"
#include "core/Settings.h"

namespace tsuzuku {

namespace {

constexpr qint64 kMiB = qint64(1) << 20;

using Part = MemoryEstimate::Part;

const MemoryEstimate::Item* Find(const MemoryEstimate& estimate, Part part)
{
    for (const MemoryEstimate::Item& item : estimate.items) {
        if (item.part == part) {
            return &item;
        }
    }
    return nullptr;
}

}  // namespace

// The memory statistics of the settings (docs/milestones/M18.5-memory.md,
// 設定畫面, 各部分怎麼算).
class TestMemoryEstimate : public QObject {
    Q_OBJECT

private slots:
    void of_defaultSettings_isTheDesignsTable();
    void of_parts_inTheBarsOrderTheOccasionalLast();
    void of_largeImages_whatOneAtTheLimitTakesBeyondTheBudgetAndTheCache_data();
    void of_largeImages_whatOneAtTheLimitTakesBeyondTheBudgetAndTheCache();
    void of_settings_followTheirValues();
    void getComputerMemory_isKnown();
    void linuxComputerMemory_whatTheKernelKeeps_theSizeInstalled();
    void onlineMemory_blocks_theirSize();
};

void TestMemoryEstimate::of_defaultSettings_isTheDesignsTable()
{
    // Usually: the program and the two caches full, 448 MB; at most, every
    // part at its limit at once, about 1.4 GB.
    const Settings defaults{QString()};  // never loaded: every value is the default
    const MemoryEstimate estimate = MemoryEstimate::Of(defaults);
    QCOMPARE(estimate.usual, 448 * kMiB);
    QCOMPARE(Find(estimate, Part::Program)->most, 64 * kMiB);
    QCOMPARE(Find(estimate, Part::ThumbnailCache)->most, 128 * kMiB);
    QCOMPARE(Find(estimate, Part::PageCache)->most, 256 * kMiB);
    QCOMPARE(Find(estimate, Part::ArchiveCache)->most, 256 * kMiB);
    QCOMPARE(Find(estimate, Part::Decoding)->most, 128 * kMiB);
    QCOMPARE(Find(estimate, Part::Decompression)->most, 256 * kMiB);
    // 100 megapixels of 4 bytes, 381.5 MiB: 253.5 beyond the budget, 125.5
    // beyond the page cache.
    const qint64 image = qint64(100'000'000) * 4;
    QCOMPARE(Find(estimate, Part::LargeImages)->most, 2 * image - 128 * kMiB - 256 * kMiB);
    QCOMPARE(estimate.most,
             (64 + 128 + 256 + 256 + 128 + 256) * kMiB + Find(estimate, Part::LargeImages)->most);
    QCOMPARE(estimate.most / kMiB, 1466);
}

void TestMemoryEstimate::of_parts_inTheBarsOrderTheOccasionalLast()
{
    // Solid first, the parts used usually; then hatched, those used only in
    // some cases: not usually, only at most.
    const MemoryEstimate estimate = MemoryEstimate::Of(Settings{QString()});
    QList<Part> parts;
    for (const MemoryEstimate::Item& item : estimate.items) {
        parts << item.part;
        QCOMPARE(item.usual, item.occasional ? 0 : item.most);
    }
    QCOMPARE(parts,
             (QList<Part>{Part::Program, Part::ThumbnailCache, Part::PageCache, Part::ArchiveCache,
                          Part::Decoding, Part::Decompression, Part::LargeImages}));
    QVERIFY(!Find(estimate, Part::PageCache)->occasional);
    QVERIFY(Find(estimate, Part::ArchiveCache)->occasional);
}

void TestMemoryEstimate::of_largeImages_whatOneAtTheLimitTakesBeyondTheBudgetAndTheCache_data()
{
    QTest::addColumn<int>("megapixels");
    QTest::addColumn<int>("decode_mb");
    QTest::addColumn<int>("page_mb");
    QTest::addColumn<qint64>("expected");
    // 10 megapixels, 38 MiB: within both.
    QTest::newRow("small") << 10 << 128 << 256 << qint64(0);
    // 50 megapixels, 190.7 MiB: beyond the budget only.
    QTest::newRow("beyond the budget") << 50 << 128 << 256 << qint64(50'000'000) * 4 - 128 * kMiB;
    QTest::newRow("beyond both") << 100 << 128 << 256
                                 << qint64(100'000'000) * 8 - (128 + 256) * kMiB;
    QTest::newRow("larger limits") << 100 << 1024 << 4096 << qint64(0);
}

void TestMemoryEstimate::of_largeImages_whatOneAtTheLimitTakesBeyondTheBudgetAndTheCache()
{
    QFETCH(int, megapixels);
    QFETCH(int, decode_mb);
    QFETCH(int, page_mb);
    QFETCH(qint64, expected);
    const MemoryEstimate estimate = MemoryEstimate::Of(128, page_mb, 256, decode_mb, megapixels);
    QCOMPARE(Find(estimate, Part::LargeImages)->most, expected);
}

void TestMemoryEstimate::of_settings_followTheirValues()
{
    Settings settings{QString()};
    settings.SetThumbnailMemoryLimitMb(1024);
    settings.SetPageMemoryLimitMb(4096);
    settings.SetArchiveMemoryLimitMb(4096);
    settings.SetDecodeMemoryLimitMb(256);
    settings.SetMaxImageMegapixels(20);
    const MemoryEstimate estimate = MemoryEstimate::Of(settings);
    QCOMPARE(estimate.usual, (64 + 1024 + 4096) * kMiB);
    QCOMPARE(Find(estimate, Part::ArchiveCache)->most, 4096 * kMiB);
    QCOMPARE(Find(estimate, Part::Decoding)->most, 256 * kMiB);
    QCOMPARE(Find(estimate, Part::LargeImages)->most, qint64(0));  // 76 MiB fits in both
    QCOMPARE(estimate.most, (64 + 1024 + 4096 + 4096 + 256 + 256) * kMiB);
}

void TestMemoryEstimate::getComputerMemory_isKnown()
{
    // At least 1 GB on any computer the tests run on.
    QVERIFY(MemoryEstimate::GetComputerMemory() >= 1024 * kMiB);
}

void TestMemoryEstimate::linuxComputerMemory_whatTheKernelKeeps_theSizeInstalled()
{
    // Linux showed what the system can use, 31 GB of 32 (M31.5, 現況 2.17):
    // the size installed, rounded up to the gigabyte; in a container, its
    // limit.
    const qint64 kGiB = qint64(1) << 30;
    const qint64 usable = 31 * kGiB + 300 * kMiB;
    QCOMPARE(MemoryEstimate::LinuxComputerMemory(usable, std::nullopt, std::nullopt), 32 * kGiB);
    QCOMPARE(MemoryEstimate::LinuxComputerMemory(usable, 32 * kGiB, std::nullopt), 32 * kGiB);
    // A large computer, the kernel keeping more than a gigabyte: the blocks.
    QCOMPARE(MemoryEstimate::LinuxComputerMemory(254 * kGiB + 500 * kMiB, 256 * kGiB, std::nullopt),
             256 * kGiB);
    QCOMPARE(MemoryEstimate::LinuxComputerMemory(usable, 32 * kGiB, 4 * kGiB), 4 * kGiB);
    QCOMPARE(MemoryEstimate::LinuxComputerMemory(usable, std::nullopt, 64 * kGiB), 32 * kGiB);
}

void TestMemoryEstimate::onlineMemory_blocks_theirSize()
{
    // /sys/devices/system/memory: the size of a block (hexadecimal), and
    // each block, online or not.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto write = [&dir](const QString& path, const QByteArray& content) {
        QDir().mkpath(QFileInfo(dir.filePath(path)).absolutePath());
        QFile file(dir.filePath(path));
        return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
    };
    QVERIFY(write(QStringLiteral("block_size_bytes"), "8000000\n"));  // 128 MiB
    QVERIFY(write(QStringLiteral("memory0/online"), "1\n"));
    QVERIFY(write(QStringLiteral("memory1/online"), "1\n"));
    QVERIFY(write(QStringLiteral("memory2/online"), "0\n"));
    QCOMPARE(MemoryEstimate::OnlineMemory(dir.path()), std::optional<qint64>(256 * kMiB));
    QCOMPARE(MemoryEstimate::OnlineMemory(dir.filePath(QStringLiteral("none"))), std::nullopt);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestMemoryEstimate)
#include "test_MemoryEstimate.moc"
