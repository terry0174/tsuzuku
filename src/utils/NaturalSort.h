#pragma once

#include <QCollator>
#include <QLocale>
#include <QStringView>

namespace tsuzuku {

// Compares names in natural order (docs/project_plan.md, 縮圖模式, 排序):
// - Numbers compare by value: 1, 2, 10; 第1話, 第2話, 第10話. Any Unicode
//   decimal digit counts, so full-width numbers (第１巻) compare the same way,
//   and leading zeros do not change the value.
// - Other text compares by the rules of the locale, ignoring case.
// - Text goes before every number when the locale ranks it before "0", and
//   after them otherwise (docs/milestones/M24-core-fixes.md).
// - Names that are still equal (001 and 1, A and a) are ordered by their code
//   units, so the order is total and the same every time.
// Numbers are compared here instead of with QCollator's numeric mode, which
// behaves differently on each platform.
//
// Without numbers by value (viewer.sort.natural off; docs/milestones/
// M29-search-covers-sort.md, 設計重點 5), names compare character by
// character by the rules of the locale, digits as text (10 before 2),
// ignoring case; equal ones by their code units as above.
//
// Not thread-safe, like QCollator: use one instance per thread.
class NaturalCollator {
public:
    explicit NaturalCollator(bool numbers_by_value = true, const QLocale& locale = QLocale());

    // Negative, zero or positive, like QString::compare(); zero only for
    // identical names.
    int Compare(QStringView a, QStringView b) const;

private:
    QCollator collator_;
    bool numbers_by_value_ = true;
};

}  // namespace tsuzuku
