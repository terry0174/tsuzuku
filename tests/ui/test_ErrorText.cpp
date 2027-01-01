#include <QTest>

#include "archive/ArchiveFactory.h"
#include "ui/ErrorText.h"
#include "utils/Paths.h"

namespace tsuzuku {

namespace {

LoadError Failure(LoadError::Reason reason)
{
    LoadError error;
    error.stage = LoadError::Stage::Decode;
    error.reason = reason;
    return error;
}

LoadError ReadFailure(VfsError::Kind kind, const QString& detail = QString())
{
    LoadError error;
    error.stage = LoadError::Stage::Read;
    error.reason = kind == VfsError::Kind::TooLarge ? LoadError::Reason::TooLarge
                                                    : LoadError::Reason::ReadFailed;
    error.read_error =
        VfsError{kind, VfsPath{QStringLiteral("D:/漫畫/001.jpg"), QString()}, detail};
    return error;
}

// An archive that could not be listed.
VfsError ListingFailure(VfsError::Kind kind, const QString& detail)
{
    return VfsError{kind, VfsPath{QStringLiteral("D:/漫畫/第01卷.cbr"), QString()}, detail};
}

}  // namespace

class TestErrorText : public QObject {
    Q_OBJECT

private slots:
    void listingErrorText_nameChangedByWindows_saysToRenameIt();
    void nameChangedByWindowsText_eachName_saysWhy_data();
    void nameChangedByWindowsText_eachName_saysWhy();
    void listingErrorText_folderOfADevicesName_saysSo();
    void siblingNotFoundText_eachFailure_saysWhy();
    void siblingNotFoundText_inTheResults_saysTheirEnd();
    void reasonText_decodeFailure_namesTheReason_data();
    void reasonText_decodeFailure_namesTheReason();
    void reasonText_readFailure_namesWhyItWasNotRead_data();
    void reasonText_readFailure_namesWhyItWasNotRead();
    void reasonText_encrypted_namesTheFormat_data();
    void reasonText_encrypted_namesTheFormat();
    void reasonText_unsupported_namesWhat_data();
    void reasonText_unsupported_namesWhat();
    void listingErrorText_encrypted_namesTheFormat_data();
    void listingErrorText_encrypted_namesTheFormat();
    void listingErrorText_unsupported_namesWhat_data();
    void listingErrorText_unsupported_namesWhat();
    void formatAndDecoder_whatIsKnown_isJoined();
    void detail_failure_isTheLibrarysOrTheSystemsMessage();
    void detail_onlyWhatTheReasonSays_isLeftOut_data();
    void detail_onlyWhatTheReasonSays_isLeftOut();
    void listingDetail_onlyWhatTheReasonSays_isLeftOut_data();
    void listingDetail_onlyWhatTheReasonSays_isLeftOut();
    void isUnsupported_kind_onlyWhatThisVersionCannotRead_data();
    void isUnsupported_kind_onlyWhatThisVersionCannotRead();
    void isUnsupported_decodeFailure_onlyAFormatWithoutDecoder_data();
    void isUnsupported_decodeFailure_onlyAFormatWithoutDecoder();
    void isTooLarge_kind_onlyALimit_data();
    void isTooLarge_kind_onlyALimit();
    void isTooLarge_decodeFailure_onlyMorePixelsThanTheLimit_data();
    void isTooLarge_decodeFailure_onlyMorePixelsThanTheLimit();
    void failureIconName_failure_theErrorIconOnlyForWhatWasNotExpected_data();
    void failureIconName_failure_theErrorIconOnlyForWhatWasNotExpected();
    void stageText_eachStage_namesIt();
};

void TestErrorText::reasonText_decodeFailure_namesTheReason_data()
{
    QTest::addColumn<int>("reason");
    QTest::addColumn<QString>("expected");
    QTest::newRow("unknown") << int(LoadError::Reason::UnknownFormat)
                             << QStringLiteral("Unknown format");
    QTest::newRow("unsupported") << int(LoadError::Reason::UnsupportedFormat)
                                 << QStringLiteral("Format not supported");
    QTest::newRow("too large") << int(LoadError::Reason::TooLarge)
                               << QStringLiteral("Larger than the image size limit");
    QTest::newRow("corrupt") << int(LoadError::Reason::Corrupt) << QStringLiteral("Corrupt file");
    QTest::newRow("memory") << int(LoadError::Reason::OutOfMemory)
                            << QStringLiteral("Out of memory");
    QTest::newRow("other") << int(LoadError::Reason::Other) << QStringLiteral("Other error");
}

void TestErrorText::reasonText_decodeFailure_namesTheReason()
{
    QFETCH(int, reason);
    QFETCH(QString, expected);
    QCOMPARE(ReasonText(Failure(LoadError::Reason(reason))), expected);
}

void TestErrorText::reasonText_readFailure_namesWhyItWasNotRead_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<QString>("expected");
    QTest::newRow("not found") << int(VfsError::Kind::NotFound) << QStringLiteral("File not found");
    QTest::newRow("access denied")
        << int(VfsError::Kind::AccessDenied) << QStringLiteral("Access denied");
    QTest::newRow("a folder") << int(VfsError::Kind::NotAFile) << QStringLiteral("Not a file");
    QTest::newRow("too large") << int(VfsError::Kind::TooLarge)
                               << QStringLiteral("The file is too large");
    // An archive's decompressor not allocated (M18.5).
    QTest::newRow("out of memory")
        << int(VfsError::Kind::OutOfMemory) << QStringLiteral("Out of memory");
    QTest::newRow("archive format")
        << int(VfsError::Kind::Unsupported) << QStringLiteral("Not supported yet");
    // Entries of archives (docs/milestones/M9-zip-cbz.md, 錯誤).
    QTest::newRow("corrupt archive")
        << int(VfsError::Kind::Corrupt) << QStringLiteral("Corrupt archive");
    QTest::newRow("corrupt data") << int(VfsError::Kind::DataCorrupt)
                                  << QStringLiteral("Corrupt data in the archive");
    // The format unknown: reasonText_encrypted_namesTheFormat has the others.
    QTest::newRow("encrypted") << int(VfsError::Kind::Encrypted)
                               << QStringLiteral("Encrypted: not supported");
    QTest::newRow("compression method") << int(VfsError::Kind::UnsupportedMethod)
                                        << QStringLiteral("Compression method not supported");
    QTest::newRow("other") << int(VfsError::Kind::Other) << QStringLiteral("Cannot read the file");
}

void TestErrorText::reasonText_readFailure_namesWhyItWasNotRead()
{
    QFETCH(int, kind);
    QFETCH(QString, expected);
    QCOMPARE(ReasonText(ReadFailure(VfsError::Kind(kind))), expected);
}

void TestErrorText::reasonText_encrypted_namesTheFormat_data()
{
    // Passwords are not supported (docs/milestones/M17-rar-7z.md, 加密的 ZIP、
    // RAR、7z): the readers give the format first in the detail.
    QTest::addColumn<QString>("detail");
    QTest::addColumn<QString>("expected");
    QTest::newRow("zip") << QStringLiteral("ZIP (ZipCrypto)")
                         << QStringLiteral(
                                "Encrypted: password-protected ZIP files are not supported");
    QTest::newRow("zip aes") << QStringLiteral("ZIP (AES-256)")
                             << QStringLiteral(
                                    "Encrypted: password-protected ZIP files are not supported");
    QTest::newRow("rar") << QStringLiteral("RAR")
                         << QStringLiteral("Encrypted: RAR encryption is not supported");
    QTest::newRow("7z") << QStringLiteral("7z")
                        << QStringLiteral("Encrypted: 7z encryption is not supported");
    // A message instead of a format: said in general.
    QTest::newRow("no format") << QStringLiteral("No password provided")
                               << QStringLiteral("Encrypted: not supported");
}

void TestErrorText::reasonText_encrypted_namesTheFormat()
{
    QFETCH(QString, detail);
    QFETCH(QString, expected);
    QCOMPARE(ReasonText(ReadFailure(VfsError::Kind::Encrypted, detail)), expected);
}

void TestErrorText::reasonText_unsupported_namesWhat_data()
{
    // A page or cover of an archive that cannot be opened (the thumbnails'
    // tooltip, the error list): as when it is listed.
    QTest::addColumn<QString>("detail");
    QTest::addColumn<QString>("expected");
    QTest::newRow("solid rar 4") << kRar4SolidDetail
                                 << QStringLiteral(
                                        "Solid RAR archives older than RAR 5 are not supported");
    QTest::newRow("a format") << QStringLiteral("RAR") << QStringLiteral("Not supported yet");
    QTest::newRow("no detail") << QString() << QStringLiteral("Not supported yet");
}

void TestErrorText::reasonText_unsupported_namesWhat()
{
    QFETCH(QString, detail);
    QFETCH(QString, expected);
    QCOMPARE(ReasonText(ReadFailure(VfsError::Kind::Unsupported, detail)), expected);
}

void TestErrorText::listingErrorText_encrypted_namesTheFormat_data()
{
    // Archives with encrypted names cannot be listed (RAR, 7z).
    QTest::addColumn<QString>("detail");
    QTest::addColumn<QString>("expected");
    QTest::newRow("rar") << QStringLiteral("RAR")
                         << QStringLiteral("Encrypted RAR archives are not supported");
    QTest::newRow("7z") << QStringLiteral("7z")
                        << QStringLiteral("Encrypted 7z archives are not supported");
    QTest::newRow("zip") << QStringLiteral("ZIP (AES-256)")
                         << QStringLiteral("Password-protected ZIP files are not supported");
    QTest::newRow("no format") << QString()
                               << QStringLiteral("Encrypted archives are not supported");
}

void TestErrorText::listingErrorText_encrypted_namesTheFormat()
{
    QFETCH(QString, detail);
    QFETCH(QString, expected);
    QCOMPARE(ListingErrorText(ListingFailure(VfsError::Kind::Encrypted, detail)), expected);
}

void TestErrorText::listingErrorText_unsupported_namesWhat_data()
{
    QTest::addColumn<QString>("detail");
    QTest::addColumn<QString>("expected");
    // libarchive cannot read them (docs/milestones/M17-rar-7z.md, 待確認問題 8).
    QTest::newRow("solid rar 4") << kRar4SolidDetail
                                 << QStringLiteral(
                                        "Solid RAR archives older than RAR 5 are not supported");
    QTest::newRow("a format") << QStringLiteral("RAR")
                              << QStringLiteral("Archive format not supported (RAR)");
    QTest::newRow("no detail") << QString() << QStringLiteral("Not supported yet");
}

void TestErrorText::listingErrorText_unsupported_namesWhat()
{
    QFETCH(QString, detail);
    QFETCH(QString, expected);
    QCOMPARE(ListingErrorText(ListingFailure(VfsError::Kind::Unsupported, detail)), expected);
}

void TestErrorText::formatAndDecoder_whatIsKnown_isJoined()
{
    LoadError error = Failure(LoadError::Reason::Corrupt);
    QCOMPARE(FormatAndDecoder(error), QString());
    error.detected_format = QStringLiteral("JPEG");
    QCOMPARE(FormatAndDecoder(error), QStringLiteral("JPEG"));
    error.decoder = QStringLiteral("libjpeg-turbo 3.2.1");
    QCOMPARE(FormatAndDecoder(error), QStringLiteral("JPEG · libjpeg-turbo 3.2.1"));
}

void TestErrorText::detail_failure_isTheLibrarysOrTheSystemsMessage()
{
    LoadError decoding = Failure(LoadError::Reason::Corrupt);
    decoding.message = QStringLiteral("Bogus marker length");
    QCOMPARE(Detail(decoding), QStringLiteral("Bogus marker length"));
    QCOMPARE(Detail(ReadFailure(VfsError::Kind::AccessDenied, QStringLiteral("Access is denied."))),
             QStringLiteral("Access is denied."));
    QCOMPARE(Detail(ReadFailure(VfsError::Kind::NotFound)), QString());
}

void TestErrorText::detail_onlyWhatTheReasonSays_isLeftOut_data()
{
    // Not "7z" again under "Encrypted: 7z encryption is not supported"
    // (docs/milestones/M17-rar-7z.md, 實作時的決定 11).
    QTest::addColumn<VfsError::Kind>("kind");
    QTest::addColumn<QString>("detail");
    QTest::addColumn<QString>("expected");
    QTest::newRow("encrypted rar")
        << VfsError::Kind::Encrypted << QStringLiteral("RAR") << QString();
    QTest::newRow("encrypted 7z") << VfsError::Kind::Encrypted << QStringLiteral("7z") << QString();
    QTest::newRow("solid rar 4") << VfsError::Kind::Unsupported << kRar4SolidDetail << QString();
    // More than the reason: kept.
    QTest::newRow("zip and its method")
        << VfsError::Kind::Encrypted << QStringLiteral("ZIP (ZipCrypto)")
        << QStringLiteral("ZIP (ZipCrypto)");
    QTest::newRow("a library's message")
        << VfsError::Kind::Encrypted << QStringLiteral("No password provided")
        << QStringLiteral("No password provided");
    QTest::newRow("unsupported format")
        << VfsError::Kind::Unsupported << QStringLiteral("RAR") << QStringLiteral("RAR");
}

void TestErrorText::detail_onlyWhatTheReasonSays_isLeftOut()
{
    QFETCH(VfsError::Kind, kind);
    QFETCH(QString, detail);
    QFETCH(QString, expected);
    QCOMPARE(Detail(ReadFailure(kind, detail)), expected);
}

void TestErrorText::listingDetail_onlyWhatTheReasonSays_isLeftOut_data()
{
    // An archive that cannot be listed, in the error list: not "RAR" again
    // under "Encrypted RAR archives are not supported" (M17's review).
    QTest::addColumn<VfsError::Kind>("kind");
    QTest::addColumn<QString>("detail");
    QTest::addColumn<QString>("expected");
    QTest::newRow("encrypted rar")
        << VfsError::Kind::Encrypted << QStringLiteral("RAR") << QString();
    QTest::newRow("solid rar 4") << VfsError::Kind::Unsupported << kRar4SolidDetail << QString();
    QTest::newRow("unsupported format")  // "Archive format not supported (RAR)"
        << VfsError::Kind::Unsupported << QStringLiteral("RAR") << QString();
    // More than the reason: kept.
    QTest::newRow("zip and its method")
        << VfsError::Kind::Encrypted << QStringLiteral("ZIP (AES-256)")
        << QStringLiteral("ZIP (AES-256)");
    QTest::newRow("corrupt") << VfsError::Kind::Corrupt << QStringLiteral("Header CRC error")
                             << QStringLiteral("Header CRC error");
    QTest::newRow("not found") << VfsError::Kind::NotFound << QStringLiteral("detail")
                               << QStringLiteral("detail");
}

void TestErrorText::listingDetail_onlyWhatTheReasonSays_isLeftOut()
{
    QFETCH(VfsError::Kind, kind);
    QFETCH(QString, detail);
    QFETCH(QString, expected);
    QCOMPARE(ListingDetail(ListingFailure(kind, detail)), expected);
}

void TestErrorText::isUnsupported_kind_onlyWhatThisVersionCannotRead_data()
{
    // Not supported rather than an error: an icon of its own (docs/milestones/
    // M17-rar-7z.md, M17-02).
    QTest::addColumn<VfsError::Kind>("kind");
    QTest::addColumn<bool>("expected");
    QTest::newRow("encrypted") << VfsError::Kind::Encrypted << true;
    QTest::newRow("archive format") << VfsError::Kind::Unsupported << true;
    QTest::newRow("compression method") << VfsError::Kind::UnsupportedMethod << true;
    QTest::newRow("not found") << VfsError::Kind::NotFound << false;
    QTest::newRow("access denied") << VfsError::Kind::AccessDenied << false;
    QTest::newRow("not a folder") << VfsError::Kind::NotAFolder << false;
    QTest::newRow("not a file") << VfsError::Kind::NotAFile << false;
    QTest::newRow("too large") << VfsError::Kind::TooLarge << false;
    QTest::newRow("out of memory") << VfsError::Kind::OutOfMemory << false;
    QTest::newRow("corrupt archive") << VfsError::Kind::Corrupt << false;
    QTest::newRow("corrupt data") << VfsError::Kind::DataCorrupt << false;
    QTest::newRow("other") << VfsError::Kind::Other << false;
}

void TestErrorText::isUnsupported_kind_onlyWhatThisVersionCannotRead()
{
    QFETCH(VfsError::Kind, kind);
    QFETCH(bool, expected);
    // An archive that cannot be listed, and a page that cannot be read.
    QCOMPARE(IsUnsupported(ListingFailure(kind, QStringLiteral("RAR"))), expected);
    QCOMPARE(IsUnsupported(ReadFailure(kind, QStringLiteral("RAR"))), expected);
}

void TestErrorText::isUnsupported_decodeFailure_onlyAFormatWithoutDecoder_data()
{
    QTest::addColumn<int>("reason");
    QTest::addColumn<bool>("expected");
    QTest::newRow("unsupported format")  // HEIC, a feature the decoder lacks
        << int(LoadError::Reason::UnsupportedFormat) << true;
    // Not an image, or a damaged one.
    QTest::newRow("unknown format") << int(LoadError::Reason::UnknownFormat) << false;
    QTest::newRow("too large") << int(LoadError::Reason::TooLarge) << false;
    QTest::newRow("corrupt") << int(LoadError::Reason::Corrupt) << false;
    QTest::newRow("memory") << int(LoadError::Reason::OutOfMemory) << false;
    QTest::newRow("other") << int(LoadError::Reason::Other) << false;
}

void TestErrorText::isUnsupported_decodeFailure_onlyAFormatWithoutDecoder()
{
    QFETCH(int, reason);
    QFETCH(bool, expected);
    QCOMPARE(IsUnsupported(Failure(LoadError::Reason(reason))), expected);
}

void TestErrorText::isTooLarge_kind_onlyALimit_data()
{
    // Larger than a limit rather than an error: an icon of its own
    // (docs/milestones/M25-fixes-and-release.md, M25-02).
    QTest::addColumn<VfsError::Kind>("kind");
    QTest::addColumn<bool>("expected");
    QTest::newRow("too large") << VfsError::Kind::TooLarge << true;
    QTest::newRow("out of memory") << VfsError::Kind::OutOfMemory << false;
    QTest::newRow("not found") << VfsError::Kind::NotFound << false;
    QTest::newRow("access denied") << VfsError::Kind::AccessDenied << false;
    QTest::newRow("not a folder") << VfsError::Kind::NotAFolder << false;
    QTest::newRow("not a file") << VfsError::Kind::NotAFile << false;
    QTest::newRow("encrypted") << VfsError::Kind::Encrypted << false;
    QTest::newRow("archive format") << VfsError::Kind::Unsupported << false;
    QTest::newRow("compression method") << VfsError::Kind::UnsupportedMethod << false;
    QTest::newRow("corrupt archive") << VfsError::Kind::Corrupt << false;
    QTest::newRow("corrupt data") << VfsError::Kind::DataCorrupt << false;
    QTest::newRow("busy") << VfsError::Kind::Busy << false;
    QTest::newRow("other") << VfsError::Kind::Other << false;
}

void TestErrorText::isTooLarge_kind_onlyALimit()
{
    QFETCH(VfsError::Kind, kind);
    QFETCH(bool, expected);
    // An archive that cannot be listed, and a page that cannot be read.
    QCOMPARE(IsTooLarge(ListingFailure(kind, QString())), expected);
    QCOMPARE(IsTooLarge(ReadFailure(kind)), expected);
}

void TestErrorText::isTooLarge_decodeFailure_onlyMorePixelsThanTheLimit_data()
{
    QTest::addColumn<int>("reason");
    QTest::addColumn<bool>("expected");
    QTest::newRow("too large") << int(LoadError::Reason::TooLarge) << true;  // the pixel limit
    // Memory running out is not a limit of the settings.
    QTest::newRow("memory") << int(LoadError::Reason::OutOfMemory) << false;
    QTest::newRow("unsupported format") << int(LoadError::Reason::UnsupportedFormat) << false;
    QTest::newRow("unknown format") << int(LoadError::Reason::UnknownFormat) << false;
    QTest::newRow("corrupt") << int(LoadError::Reason::Corrupt) << false;
    QTest::newRow("other") << int(LoadError::Reason::Other) << false;
}

void TestErrorText::isTooLarge_decodeFailure_onlyMorePixelsThanTheLimit()
{
    QFETCH(int, reason);
    QFETCH(bool, expected);
    QCOMPARE(IsTooLarge(Failure(LoadError::Reason(reason))), expected);
}

void TestErrorText::failureIconName_failure_theErrorIconOnlyForWhatWasNotExpected_data()
{
    // The error icon only for what was not expected; for what is, an icon
    // of its own (M25-02, the owner).
    QTest::addColumn<LoadError>("error");
    QTest::addColumn<QString>("icon");
    const QString error_icon = QStringLiteral("image-error");
    QTest::newRow("corrupt") << Failure(LoadError::Reason::Corrupt) << error_icon;
    QTest::newRow("not an image") << Failure(LoadError::Reason::UnknownFormat) << error_icon;
    QTest::newRow("memory") << Failure(LoadError::Reason::OutOfMemory) << error_icon;
    QTest::newRow("other") << Failure(LoadError::Reason::Other) << error_icon;
    QTest::newRow("not found") << ReadFailure(VfsError::Kind::NotFound) << error_icon;
    QTest::newRow("access denied") << ReadFailure(VfsError::Kind::AccessDenied) << error_icon;
    QTest::newRow("corrupt data") << ReadFailure(VfsError::Kind::DataCorrupt) << error_icon;
    QTest::newRow("format without decoder")
        << Failure(LoadError::Reason::UnsupportedFormat) << QStringLiteral("unsupported");
    QTest::newRow("encrypted") << ReadFailure(VfsError::Kind::Encrypted, QStringLiteral("RAR"))
                               << QStringLiteral("unsupported");
    QTest::newRow("pixel limit") << Failure(LoadError::Reason::TooLarge)
                                 << QStringLiteral("too-large");
    QTest::newRow("entry too large")
        << ReadFailure(VfsError::Kind::TooLarge) << QStringLiteral("too-large");
    // Held off by a file operation, for a moment.
    QTest::newRow("busy") << ReadFailure(VfsError::Kind::Busy) << QStringLiteral("image");
}

void TestErrorText::failureIconName_failure_theErrorIconOnlyForWhatWasNotExpected()
{
    QFETCH(LoadError, error);
    QFETCH(QString, icon);
    QCOMPARE(FailureIconName(error), icon);
    if (error.read_error) {
        // An archive that cannot be listed, as its page that cannot be read.
        QCOMPARE(FailureIconName(*error.read_error), icon);
    }
}

void TestErrorText::stageText_eachStage_namesIt()
{
    // The image information and the error list say it alike.
    QCOMPARE(StageText(LoadError::Stage::Read), QStringLiteral("Reading"));
    QCOMPARE(StageText(LoadError::Stage::Decode), QStringLiteral("Decoding"));
    QCOMPARE(StageText(LoadError::Stage::Scale), QStringLiteral("Scaling"));
}

void TestErrorText::siblingNotFoundText_eachFailure_saysWhy()
{
    // docs/milestones/M10-progress-diagnostics.md, 切換資料夾找不到時的原因.
    const auto text = [](int step, SiblingFailure failure,
                         std::optional<VfsError::Kind> kind = std::nullopt) {
        SiblingResult result;
        result.failure = failure;
        if (kind) {
            result.error = VfsError{*kind, VfsPath{QStringLiteral("D:/漫畫"), QString()},
                                    QStringLiteral("detail")};
        }
        return SiblingNotFoundText(step, result);
    };
    QCOMPARE(text(1, SiblingFailure::AtEnd), QStringLiteral("This is the last folder"));
    QCOMPARE(text(-1, SiblingFailure::AtEnd), QStringLiteral("This is the first folder"));
    QCOMPARE(text(1, SiblingFailure::AtRoot),
             QStringLiteral("This is the top level: there are no folders beside it"));
    QCOMPARE(text(1, SiblingFailure::ParentNotListed, VfsError::Kind::NotFound),
             QStringLiteral("Cannot list the folder above: Not found"));
    QCOMPARE(text(-1, SiblingFailure::ParentNotListed, VfsError::Kind::AccessDenied),
             QStringLiteral("Cannot list the folder above: Access denied"));
    QCOMPARE(text(1, SiblingFailure::NotInParent),
             QStringLiteral("This folder is no longer in the folder above"));
}

void TestErrorText::siblingNotFoundText_inTheResults_saysTheirEnd()
{
    // docs/milestones/M29-search-covers-sort.md, M29-02: browsing the
    // results of a search, at their ends.
    SiblingResult result;
    result.in_results = true;
    QCOMPARE(SiblingNotFoundText(1, result), QStringLiteral("This is the last search result"));
    QCOMPARE(SiblingNotFoundText(-1, result), QStringLiteral("This is the first search result"));
}

void TestErrorText::listingErrorText_nameChangedByWindows_saysToRenameIt()
{
    // docs/milestones/M31-bug-fixes.md
    const QString text =
        ListingErrorText(ListingFailure(VfsError::Kind::Unsupported, kNameChangedByWindowsDetail));
    QVERIFY2(text.contains(QStringLiteral("rename it")), qPrintable(text));
}

void TestErrorText::nameChangedByWindowsText_eachName_saysWhy_data()
{
    // docs/milestones/M33-interface-languages.md, R4-U47: Windows 10 takes
    // aux.jpg for the device \\.\aux, and the check of M31 leaves it as it
    // is; said as it is, not as a dot at the end.
    QTest::addColumn<QString>("path");
    QTest::addColumn<QString>("says");
    const QString dot = QStringLiteral("ends with a dot or a space");
    const QString device = QStringLiteral("reserved by Windows for a device");
    QTest::newRow("a dot at the end") << QStringLiteral("D:/漫畫/第01卷.") << dot;
    QTest::newRow("a space at the end") << QStringLiteral("D:/漫畫/第01卷 ") << dot;
    QTest::newRow("in a folder ending with a dot") << QStringLiteral("D:/漫畫./001.jpg") << dot;
    QTest::newRow("native separators") << QStringLiteral("D:\\漫畫.\\001.jpg") << dot;
    QTest::newRow("a device's name") << QStringLiteral("D:/漫畫/aux.jpg") << device;
    QTest::newRow("a device's name alone") << QStringLiteral("D:/漫畫/CON") << device;
    QTest::newRow("a device's name in small letters")
        << QStringLiteral("D:/漫畫/com1.png") << device;
    QTest::newRow("a device's name, native separators")
        << QStringLiteral("D:\\漫畫\\lpt9.webp") << device;
    // Windows keeps a space at the end of a folder's name inside the path: the
    // device's name is why (code review).
    QTest::newRow("a device's name in a folder ending with a space")
        << QStringLiteral("D:/漫畫 /aux.jpg") << device;
    QTest::newRow("a device's name with a space at the end")
        << QStringLiteral("D:/漫畫/aux.jpg ") << device;
}

void TestErrorText::nameChangedByWindowsText_eachName_saysWhy()
{
    QFETCH(QString, path);
    QFETCH(QString, says);
    const QString text = NameChangedByWindowsText(path);
    QVERIFY2(text.contains(says), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("rename it first")), qPrintable(text));
}

void TestErrorText::listingErrorText_folderOfADevicesName_saysSo()
{
    // The folder listed is the one named (R4-U47).
    const VfsError error{VfsError::Kind::Unsupported,
                         VfsPath{QStringLiteral("D:/漫畫/aux"), QString()},
                         kNameChangedByWindowsDetail};
    const QString text = ListingErrorText(error);
    QVERIFY2(text.contains(QStringLiteral("reserved by Windows for a device")), qPrintable(text));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestErrorText)
#include "test_ErrorText.moc"
