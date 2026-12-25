#include "gui/memory.h"

#include <QTimer>

#if defined(__GLIBC__) || defined(__ANDROID__)
#include <malloc.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <malloc/malloc.h>
#include <sys/mman.h>

#include <algorithm>
#include <cstdlib>
#include <vector>
#endif

namespace on::gui {

void configureAllocator()
{
#ifdef __GLIBC__
    // a reader tab has a render thread; one arena per thread fragments memory
    mallopt(M_ARENA_MAX, 4);
#endif
}

#ifdef __APPLE__
namespace {

double footprint()  // MB, as the system counts it
{
    task_vm_info_data_t info;
    mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    return task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &n) == KERN_SUCCESS ? double(info.phys_footprint) / 1048576 : 0;
}

// Takes free blocks of a size out of the allocator, tells the system that nothing is in their pages,
// and frees them again; as long as that makes the footprint smaller
void giveBack(size_t size)
{
    std::vector<void*> blocks;
    double least = footprint();
    const size_t atOnce = std::max<size_t>(4 << 20, 4 * size);
    for (int inVain = 0; inVain < 3 && blocks.size() < 4096;) {
        for (size_t taken = 0; taken < atOnce; taken += size) {
            void* block = nullptr;
            if (posix_memalign(&block, vm_page_size, size) != 0)
                break;
            madvise(block, size, MADV_FREE_REUSABLE);
            blocks.push_back(block);
        }
        const double now = footprint();
        inVain = now < least - 0.05 ? 0 : inVain + 1;
        least = std::min(least, now);
    }
    for (void* block : blocks)
        free(block);
}

// Apple's allocator keeps the pages of large blocks that were freed, and its own way to have them back
// gives none (macOS 26, iOS 27): 9 MB of an iPhone's app when it is left, hundreds on a Mac when a PDF is
// closed. (Of small blocks, up to 32 KB, none is to be had like this: freeing them writes into their pages.)
void giveBackAll()
{
    malloc_zone_pressure_relief(nullptr, 0);
    // (pages' images are of many megabytes; those it takes a freed block for are not much smaller than that)
    for (size_t megabytes : {32, 24, 16, 12, 9, 7, 6, 5, 4, 3, 2, 1})
        giveBack(megabytes << 20);
    for (size_t size : {256 << 10, 64 << 10})
        giveBack(size);
}

} // namespace
#endif

void releaseFreedMemory()
{
#ifdef __GLIBC__
    static QTimer* timer = [] {
        auto* t = new QTimer;
        t->setSingleShot(true);
        t->setInterval(1000);
        QObject::connect(t, &QTimer::timeout, [] { malloc_trim(0); });
        return t;
    }();
    timer->start();
#elif defined(__ANDROID__) && defined(M_PURGE)
    mallopt(M_PURGE, 0);  // (at once: an app that is left does not run on)
#elif defined(__APPLE__)
    static QTimer* timer = [] {
        auto* t = new QTimer;
        t->setSingleShot(true);
        t->setInterval(1000);
        QObject::connect(t, &QTimer::timeout, giveBackAll);
        return t;
    }();
    timer->start();
#endif
}

void giveBackMemory()
{
#ifdef __APPLE__
    giveBackAll();
#else
    releaseFreedMemory();
#endif
}

} // namespace on::gui
