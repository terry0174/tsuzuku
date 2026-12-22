#include "utils/NaturalSort.h"

namespace tsuzuku {

namespace {

int Sign(int value)
{
    return (value > 0) - (value < 0);
}

// The end of the run of digits (or of other characters) that starts at start.
qsizetype RunEnd(QStringView text, qsizetype start, bool digits)
{
    qsizetype end = start;
    while (end < text.size() && text[end].isDigit() == digits) {
        ++end;
    }
    return end;
}

// Compares two runs of digits by value, however long they are.
int CompareNumbers(QStringView a, QStringView b)
{
    const auto significant = [](QStringView digits) {
        qsizetype start = 0;
        while (start < digits.size() - 1 && digits[start].digitValue() == 0) {
            ++start;
        }
        return digits.sliced(start);
    };
    const QStringView value_a = significant(a);
    const QStringView value_b = significant(b);
    if (value_a.size() != value_b.size()) {
        return value_a.size() < value_b.size() ? -1 : 1;
    }
    for (qsizetype i = 0; i < value_a.size(); ++i) {
        const int digit_a = value_a[i].digitValue();
        const int digit_b = value_b[i].digitValue();
        if (digit_a != digit_b) {
            return digit_a < digit_b ? -1 : 1;
        }
    }
    return 0;
}

}  // namespace

NaturalCollator::NaturalCollator(bool numbers_by_value, const QLocale& locale)
    : collator_(locale), numbers_by_value_(numbers_by_value)
{
    collator_.setCaseSensitivity(Qt::CaseInsensitive);
}

int NaturalCollator::Compare(QStringView a, QStringView b) const
{
    if (!numbers_by_value_) {
        const int result = Sign(collator_.compare(a, b));
        return result != 0 ? result : Sign(a.compare(b, Qt::CaseSensitive));
    }
    qsizetype index_a = 0;
    qsizetype index_b = 0;
    while (index_a < a.size() && index_b < b.size()) {
        const bool digits_a = a[index_a].isDigit();
        const bool digits_b = b[index_b].isDigit();
        const qsizetype end_a = RunEnd(a, index_a, digits_a);
        const qsizetype end_b = RunEnd(b, index_b, digits_b);
        int result = 0;
        if (digits_a && digits_b) {
            result = CompareNumbers(a.sliced(index_a, end_a - index_a),
                                    b.sliced(index_b, end_b - index_b));
        } else if (!digits_a && !digits_b) {
            result = Sign(collator_.compare(a.sliced(index_a, end_a - index_a),
                                            b.sliced(index_b, end_b - index_b)));
        } else {
            // A number against text: the text goes before every number when
            // the locale ranks it before "0", after them otherwise. The whole
            // text, so that the order stays one (docs/milestones/
            // M24-core-fixes.md): by its first character against the first
            // digit, ②, ² and ½ ranked as 2 between the numbers, and ignored
            // or ignorable first characters went to either side.
            const QStringView text =
                digits_a ? b.sliced(index_b, end_b - index_b) : a.sliced(index_a, end_a - index_a);
            const bool text_first = collator_.compare(text, u"0") < 0;
            result = text_first == digits_a ? 1 : -1;
        }
        if (result != 0) {
            return result;
        }
        index_a = end_a;
        index_b = end_b;
    }
    if (index_a < a.size() || index_b < b.size()) {
        return index_a < a.size() ? 1 : -1;  // the longer one comes after
    }
    // Equal in natural order: the code units decide, so that only identical
    // names compare equal.
    return Sign(a.compare(b, Qt::CaseSensitive));
}

}  // namespace tsuzuku
