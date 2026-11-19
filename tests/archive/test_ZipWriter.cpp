#include <QByteArray>
#include <QTest>

#include <zip.h>

#include "ZipWriter.h"

namespace tsuzuku {

using test::WriteZip;
using test::ZipEntry;

namespace {

// An archive opened by libzip from memory; bytes must outlive it.
class LibzipArchive {
public:
    explicit LibzipArchive(const QByteArray& bytes)
    {
        zip_error_t error;
        zip_error_init(&error);
        zip_source_t* source =
            zip_source_buffer_create(bytes.constData(), zip_uint64_t(bytes.size()), 0, &error);
        if (source != nullptr) {
            archive_ = zip_open_from_source(source, ZIP_RDONLY | ZIP_CHECKCONS, &error);
            if (archive_ == nullptr) {
                zip_source_free(source);
            }
        }
        open_error_ = zip_error_code_zip(&error);
        zip_error_fini(&error);
    }

    ~LibzipArchive()
    {
        if (archive_ != nullptr) {
            zip_discard(archive_);
        }
    }

    LibzipArchive(const LibzipArchive&) = delete;
    LibzipArchive& operator=(const LibzipArchive&) = delete;

    zip_t* Get() const { return archive_; }
    int GetOpenError() const { return open_error_; }

    QByteArray GetName(zip_uint64_t index, zip_flags_t flags) const
    {
        const char* name = zip_get_name(archive_, index, flags);
        return name == nullptr ? QByteArray() : QByteArray(name);
    }

    // The content of an entry; *error is libzip's error code, 0 when read.
    QByteArray Read(zip_uint64_t index, int* error) const
    {
        *error = 0;
        zip_file_t* file = zip_fopen_index(archive_, index, 0);
        if (file == nullptr) {
            *error = zip_error_code_zip(zip_get_error(archive_));
            return {};
        }
        QByteArray data;
        char buffer[4096];
        zip_int64_t count = 0;
        while ((count = zip_fread(file, buffer, sizeof(buffer))) > 0) {
            data.append(buffer, count);
        }
        if (count < 0) {
            *error = zip_error_code_zip(zip_file_get_error(file));
        }
        zip_fclose(file);
        return data;
    }

private:
    zip_t* archive_ = nullptr;
    int open_error_ = 0;
};

// "表紙.jpg" in Shift-JIS: 0x5C, a backslash in ASCII, is a trail byte here.
const QByteArray kShiftJisName("\x95\x5C\x8E\x86.jpg");

}  // namespace

// The test archive writer (tests/archive/ZipWriter.h), checked with libzip,
// the library ZipReader uses: the other tests rely on its archives.
class TestZipWriter : public QObject {
    Q_OBJECT

private slots:
    void crc32_knownValue_matches();
    void writeZip_storedAndDeflated_libzipReadsTheContent();
    void writeZip_folderAndEmptyFile_areListed();
    void writeZip_rawNameWithoutUtf8Flag_keepsTheBytes();
    void writeZip_utf8Flag_marksTheNameAsUtf8();
    void writeZip_unicodePathField_givesTheUtf8Name();
    void writeZip_encrypted_needsAPassword();
    void writeZip_unknownMethod_isNotSupported();
    void writeZip_wrongCrc_failsWhenRead();
    void writeZip_modified_isTheDosTime();
};

void TestZipWriter::crc32_knownValue_matches()
{
    // The check value of CRC-32.
    QCOMPARE(test::Crc32("123456789"), 0xCBF43926U);
    QCOMPARE(test::Crc32(""), 0U);
}

void TestZipWriter::writeZip_storedAndDeflated_libzipReadsTheContent()
{
    const QByteArray text = QByteArray("Tsuzuku ").repeated(1000);
    const QByteArray bytes = WriteZip({
        ZipEntry{.name = "stored.txt", .data = text},
        ZipEntry{.name = "deflated.txt", .data = text, .method = 8},
    });
    LibzipArchive archive(bytes);
    QVERIFY2(archive.Get() != nullptr, QByteArray::number(archive.GetOpenError()));
    QCOMPARE(zip_get_num_entries(archive.Get(), 0), zip_int64_t(2));
    QCOMPARE(archive.GetName(0, ZIP_FL_ENC_RAW), QByteArray("stored.txt"));
    QCOMPARE(archive.GetName(1, ZIP_FL_ENC_RAW), QByteArray("deflated.txt"));

    zip_stat_t stat;
    QCOMPARE(zip_stat_index(archive.Get(), 1, 0, &stat), 0);
    QCOMPARE(stat.comp_method, zip_uint16_t(ZIP_CM_DEFLATE));
    QCOMPARE(stat.size, zip_uint64_t(text.size()));
    QVERIFY(stat.comp_size < stat.size);  // really compressed

    for (const zip_uint64_t index : {zip_uint64_t(0), zip_uint64_t(1)}) {
        int error = -1;
        QCOMPARE(archive.Read(index, &error), text);
        QCOMPARE(error, 0);
    }
}

void TestZipWriter::writeZip_folderAndEmptyFile_areListed()
{
    const QByteArray bytes = WriteZip({
        ZipEntry{.name = "folder/"},
        ZipEntry{.name = "folder/empty.txt", .method = 8},
    });
    LibzipArchive archive(bytes);
    QVERIFY(archive.Get() != nullptr);
    QCOMPARE(archive.GetName(0, ZIP_FL_ENC_RAW), QByteArray("folder/"));
    int error = -1;
    QCOMPARE(archive.Read(1, &error), QByteArray());
    QCOMPARE(error, 0);
}

void TestZipWriter::writeZip_rawNameWithoutUtf8Flag_keepsTheBytes()
{
    const QByteArray bytes = WriteZip({ZipEntry{.name = kShiftJisName, .data = "x"}});
    LibzipArchive archive(bytes);
    QVERIFY(archive.Get() != nullptr);
    QCOMPARE(archive.GetName(0, ZIP_FL_ENC_RAW), kShiftJisName);
    // Without the flag, the strict reading takes the name as code page 437.
    QVERIFY(archive.GetName(0, ZIP_FL_ENC_STRICT) != kShiftJisName);
}

void TestZipWriter::writeZip_utf8Flag_marksTheNameAsUtf8()
{
    const QByteArray name = QStringLiteral("表紙.jpg").toUtf8();
    const QByteArray bytes = WriteZip({ZipEntry{.name = name, .data = "x", .utf8 = true}});
    LibzipArchive archive(bytes);
    QVERIFY(archive.Get() != nullptr);
    QCOMPARE(archive.GetName(0, ZIP_FL_ENC_STRICT), name);
}

void TestZipWriter::writeZip_unicodePathField_givesTheUtf8Name()
{
    const QByteArray bytes = WriteZip(
        {ZipEntry{.name = kShiftJisName, .data = "x", .unicode_path = QStringLiteral("表紙.jpg")}});
    LibzipArchive archive(bytes);
    QVERIFY(archive.Get() != nullptr);
    // libzip takes the name from the field when its checksum matches the name.
    QCOMPARE(archive.GetName(0, ZIP_FL_ENC_RAW), QStringLiteral("表紙.jpg").toUtf8());
}

void TestZipWriter::writeZip_encrypted_needsAPassword()
{
    const QByteArray bytes =
        WriteZip({ZipEntry{.name = "secret.jpg", .data = "x", .encrypted = true}});
    LibzipArchive archive(bytes);
    QVERIFY(archive.Get() != nullptr);
    zip_stat_t stat;
    QCOMPARE(zip_stat_index(archive.Get(), 0, 0, &stat), 0);
    QCOMPARE(stat.encryption_method, zip_uint16_t(ZIP_EM_TRAD_PKWARE));
    int error = 0;
    archive.Read(0, &error);
    QCOMPARE(error, ZIP_ER_NOPASSWD);
}

void TestZipWriter::writeZip_unknownMethod_isNotSupported()
{
    const QByteArray bytes = WriteZip({ZipEntry{.name = "a.jpg", .data = "x", .method = 98}});
    LibzipArchive archive(bytes);
    QVERIFY(archive.Get() != nullptr);
    int error = 0;
    archive.Read(0, &error);
    QCOMPARE(error, ZIP_ER_COMPNOTSUPP);
}

void TestZipWriter::writeZip_wrongCrc_failsWhenRead()
{
    const QByteArray bytes = WriteZip({ZipEntry{.name = "a.jpg", .data = "data", .crc = 1234}});
    LibzipArchive archive(bytes);
    QVERIFY(archive.Get() != nullptr);
    int error = 0;
    archive.Read(0, &error);
    QCOMPARE(error, ZIP_ER_CRC);
}

void TestZipWriter::writeZip_modified_isTheDosTime()
{
    const QDateTime modified(QDate(2021, 12, 31), QTime(23, 58, 30));
    const QByteArray bytes =
        WriteZip({ZipEntry{.name = "a.jpg", .data = "x", .modified = modified}});
    LibzipArchive archive(bytes);
    QVERIFY(archive.Get() != nullptr);
    zip_stat_t stat;
    QCOMPARE(zip_stat_index(archive.Get(), 0, 0, &stat), 0);
    // libzip reads the MS-DOS time as local time.
    QCOMPARE(QDateTime::fromSecsSinceEpoch(stat.mtime), modified);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestZipWriter)
#include "test_ZipWriter.moc"
