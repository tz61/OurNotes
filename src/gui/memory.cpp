#include "gui/memory.h"

#include <QTimer>

#if defined(__GLIBC__) || defined(__ANDROID__)
#include <malloc.h>
#elif defined(__APPLE__)
#include <dlfcn.h>
#include <mach/mach.h>
#include <malloc/malloc.h>
#include <sys/mman.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>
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
    malloc_zone_pressure_relief(nullptr, 0);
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

// Takes free blocks of a size out of the allocator, tells the system that nothing is in their pages
// (those that are free as a whole), and frees them again; as long as that makes the footprint smaller.
void giveBack(size_t size)
{
    // (what is asked for by a number of its kind lies apart; most of it has none, as here)
    using Typed = void* (*)(size_t, unsigned long long);
    static const auto typed = reinterpret_cast<Typed>(dlsym(RTLD_DEFAULT, "malloc_type_malloc"));  // (macOS 14, iOS 17)
    const uintptr_t page = vm_page_size;
    const size_t atOnce = std::max<size_t>(1 << 20, 4 * size);
    std::vector<char*> blocks;
    std::vector<std::pair<uintptr_t, uintptr_t>> taken;
    int inVain = 0;
    for (double least = footprint(); inVain < (size > 32 << 10 ? 4 : 1) && blocks.size() * size < (96u << 20);) {
        taken.clear();
        for (size_t n = 0; n < atOnce; n += size) {
            auto* block = static_cast<char*>(typed ? typed(size, 0) : malloc(size));
            if (!block)
                break;
            blocks.push_back(block);
            taken.emplace_back(uintptr_t(block), uintptr_t(block) + malloc_size(block));
        }
        std::sort(taken.begin(), taken.end());
        for (size_t i = 0; i < taken.size();) {
            auto [from, to] = taken[i];
            for (++i; i < taken.size() && taken[i].first == to; ++i)
                to = taken[i].second;
            from = (from + page - 1) & ~(page - 1);
            to &= ~(page - 1);
            if (to > from)
                madvise(reinterpret_cast<void*>(from), to - from, MADV_FREE_REUSABLE);
        }
        const double now = footprint();
        inVain = now < least - 0.05 ? 0 : inVain + 1;
        least = std::min(least, now);
    }
    for (char* block : blocks)
        free(block);
}

} // namespace
#endif

void giveBackMemory()
{
    releaseFreedMemory();
#ifdef __APPLE__
    // Apple's allocator keeps the pages of what was freed, and the call above gives few of them back
    // or none (macOS 26, iOS 26): half of what an app holds that has let go all it can. This takes a
    // tenth of a second.
    for (size_t size = 32 << 10; size >= 256; size /= 2)
        for (size_t eighths : {8, 7, 6, 5})
            giveBack(size / 8 * eighths);
    // (last: small ones leave marks in the pages as they are freed, and whole runs of these are empty by now)
    for (size_t size : {1024 << 10, 256 << 10, 64 << 10})
        giveBack(size);
#endif
}

} // namespace on::gui
