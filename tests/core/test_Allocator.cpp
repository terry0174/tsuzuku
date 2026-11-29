#include <QTest>

#include <cstdlib>

#include "core/Allocator.h"

// The sanitizers' builds have an allocator of their own (scripts/asan.sh).
#if defined(__SANITIZE_ADDRESS__)
#define TSUZUKU_TEST_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define TSUZUKU_TEST_ASAN 1
#endif
#endif

#if defined(__GLIBC__) && !defined(TSUZUKU_TEST_ASAN)
#define TSUZUKU_TEST_GLIBC_HEAP 1
#include <malloc.h>
#endif

namespace tsuzuku {

#ifdef TSUZUKU_TEST_GLIBC_HEAP
namespace {

// Where the blocks go, so that the compiler keeps their allocations.
void* volatile g_block = nullptr;

}  // namespace
#endif

// glibc's behaviour, on Linux only: elsewhere TuneAllocator() does nothing
// (Windows gives large blocks back as they are freed), and there is nothing
// to check here.
class TestAllocator : public QObject {
    Q_OBJECT

private slots:
    void tuneAllocator_blockAfterALargerOne_isGivenBackWhenFreed()
    {
        TuneAllocator();
#ifdef TSUZUKU_TEST_GLIBC_HEAP
        // A decoded page of 16 MiB, freed: by default glibc keeps every
        // block under 16 MiB in its heaps from then on.
        g_block = std::malloc(16 << 20);
        QVERIFY(g_block != nullptr);
        std::free(g_block);
        const size_t mapped = mallinfo2().hblkhd;
        // A scaled page of 2 MiB: mapped on its own, given back when freed.
        g_block = std::malloc(2 << 20);
        QVERIFY(g_block != nullptr);
        QVERIFY(mallinfo2().hblkhd >= mapped + (2 << 20));
        std::free(g_block);
        g_block = nullptr;
        QCOMPARE(mallinfo2().hblkhd, mapped);
#endif
    }
};

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestAllocator)
#include "test_Allocator.moc"
