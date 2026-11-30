#pragma once
#include <atomic>

// Counts client code that is executing on any thread. Unloading the DLL while
// one of these is nonzero unmaps the code pages underneath the running thread
// and crashes the game, so the eject thread waits for both counters to drain.
namespace inflight {
    inline std::atomic_int code { 0 };
    inline std::atomic_int background { 0 };

    struct Scope {
        Scope() noexcept { code.fetch_add(1, std::memory_order_acq_rel); }
        ~Scope() { code.fetch_sub(1, std::memory_order_acq_rel); }

        Scope(Scope const&) = delete;
        Scope& operator=(Scope const&) = delete;
    };

    // Held for the whole lifetime of a detached worker (market fetch, plugin
    // async operation, websocket receive loop, ...). Such threads can be
    // sleeping or blocked when the client is ejected.
    struct BackgroundTask {
        BackgroundTask() noexcept { background.fetch_add(1, std::memory_order_acq_rel); }
        ~BackgroundTask() { background.fetch_sub(1, std::memory_order_acq_rel); }

        BackgroundTask(BackgroundTask const&) = delete;
        BackgroundTask& operator=(BackgroundTask const&) = delete;
    };

    inline bool idle() noexcept {
        return code.load(std::memory_order_acquire) == 0 && background.load(std::memory_order_acquire) == 0;
    }
}
