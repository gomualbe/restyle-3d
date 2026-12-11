#include "doctest/doctest.h"

#include "runtime/kernel/scheduler.hpp"
#include "fabstyle/cpu_context.h"

#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace {

using fab::kern::KThread;
using fab::kern::Scheduler;

// Runs `scenario` on a detached thread and reports whether it completed within `limit`.
bool finishes_within(std::function<void()> scenario, std::chrono::milliseconds limit) {
    auto done = std::make_shared<std::promise<void>>();
    auto fut = done->get_future();

    std::thread([scenario, done] {
        scenario();
        done->set_value();
    }).detach();

    return fut.wait_for(limit) == std::future_status::ready;
}

// Adopts a synthetic driver thread (id 0, lowest priority 0x3F) on the scheduler and runs `driver` as it.
bool run_driver(std::function<void(KThread*)> driver, std::chrono::milliseconds limit) {
    Scheduler::get().reset_for_tests();

    return finishes_within([driver] {
        auto drv = std::make_shared<KThread>();
        drv->id = 0;
        drv->priority = 0x3F;
        drv->processor = 0;
        drv->ctx = CPUContext{};
        drv->mxcsr = 0x1F80;  // reset MXCSR value: all FP exceptions masked

        Scheduler::get().adopt_current(drv.get());
        driver(drv.get());
        Scheduler::get().exit_current();
    }, limit);
}

}  // namespace

TEST_CASE("only one guest thread runs at a time") {
    auto inside = std::make_shared<std::atomic<int>>(0);
    auto violations = std::make_shared<std::atomic<int>>(0);
    auto counter = std::make_shared<std::atomic<int>>(0);
    auto remaining = std::make_shared<std::atomic<int>>(2);

    auto driver = [inside, violations, counter, remaining](KThread* drv) {
        auto body = [inside, violations, counter, remaining, drv](KThread*) {
            for (int i = 0; i < 10000; ++i) {
                if (inside->fetch_add(1) != 0) {
                    violations->fetch_add(1);
                }
                counter->fetch_add(1);
                inside->fetch_sub(1);
                Scheduler::get().yield();
            }
            if (remaining->fetch_sub(1) == 1) {
                Scheduler::get().wake(drv);
            }
        };

        Scheduler::get().spawn(0x20, 0, body);
        Scheduler::get().spawn(0x20, 0, body);
        Scheduler::get().block_current();
    };

    bool ok = run_driver(driver, std::chrono::milliseconds(20000));
    CHECK(ok);
    CHECK(*violations == 0);
    CHECK(*counter == 20000);
}

TEST_CASE("higher priority wakes first") {
    struct Shared {
        std::atomic<int> blocked{0};
        std::atomic<int> done{0};
        std::atomic<int> nextSlot{0};
        std::array<std::atomic<int>, 3> recorded;
    };

    auto shared = std::make_shared<Shared>();

    auto make_body = [shared](int id) {
        return [shared, id](KThread* self) {
            (void)self;
            shared->blocked.fetch_add(1);
            Scheduler::get().block_current();
            int slot = shared->nextSlot.fetch_add(1);
            if (slot >= 0 && slot < 3) {
                shared->recorded[slot].store(id);
            }
            shared->done.fetch_add(1);
        };
    };

    auto driver = [shared, make_body](KThread* drv) {
        (void)drv;

        KThread* t1 = Scheduler::get().spawn(0x30, 0, make_body(1));
        KThread* t2 = Scheduler::get().spawn(0x20, 0, make_body(2));
        KThread* t3 = Scheduler::get().spawn(0x20, 0, make_body(3));

        while (shared->blocked.load() < 3) {
            Scheduler::get().yield();
        }

        Scheduler::get().wake(t1);
        Scheduler::get().wake(t2);
        Scheduler::get().wake(t3);

        while (shared->done.load() < 3) {
            Scheduler::get().yield();
        }
    };

    bool ok = run_driver(driver, std::chrono::milliseconds(10000));
    CHECK(ok);

    REQUIRE(shared->nextSlot.load() == 3);
    CHECK(shared->recorded[0].load() == 2);
    CHECK(shared->recorded[1].load() == 3);
    CHECK(shared->recorded[2].load() == 1);
}

TEST_CASE("yield to equal priority")
{
    auto make_guest = [](char letter,
                         std::shared_ptr<std::vector<char>> log,
                         std::shared_ptr<std::mutex> mtx,
                         std::shared_ptr<std::atomic<int>> finished,
                         std::shared_ptr<KThread*> drv) -> std::function<void(KThread*)> {
        return [letter, log, mtx, finished, drv](KThread* /*self*/) {
            for (int i = 0; i < 3; ++i) {
                mtx->lock();
                log->push_back(letter);
                mtx->unlock();
                Scheduler::get().yield();
            }
            if (finished->fetch_add(1) + 1 == 2) {
                Scheduler::get().wake(*drv);
            }
        };
    };

    auto log      = std::make_shared<std::vector<char>>();
    auto mtx      = std::make_shared<std::mutex>();
    auto finished = std::make_shared<std::atomic<int>>(0);
    auto drv      = std::make_shared<KThread*>(static_cast<KThread*>(nullptr));

    auto driver = [log, mtx, finished, drv, make_guest](KThread* self) {
        *drv = self;
        Scheduler::get().spawn(0x20, 0, make_guest('A', log, mtx, finished, drv));
        Scheduler::get().spawn(0x20, 0, make_guest('B', log, mtx, finished, drv));
        Scheduler::get().block_current();
    };

    bool ok = run_driver(driver, std::chrono::milliseconds(10000));
    CHECK(ok);
    CHECK(log->size() == 6);
    for (int i = 0; i < 4; ++i) {
        CHECK((*log)[i] != (*log)[i + 1]);
    }
}

TEST_CASE("time slice rotates a spinning thread") {
    struct Shared {
        std::atomic<bool> flag{false};
        std::atomic<long long> bRanAt{0};
        std::atomic<int> finished{0};
        std::chrono::steady_clock::time_point start{};
    };

    auto sh = std::make_shared<Shared>();

    bool ok = run_driver(
        [sh](KThread* drv) {
            sh->start = std::chrono::steady_clock::now();

            // Guest A: spins on a safe point until guest B releases it.
            Scheduler::get().spawn(0x20, 0, [sh, drv](KThread*) {
                while (!sh->flag.load()) {
                    Scheduler::get().safe_point();
                }
                if (sh->finished.fetch_add(1) + 1 == 2) {
                    Scheduler::get().wake(drv);
                }
            });

            // Guest B: records how long it took to get its first slice.
            Scheduler::get().spawn(0x20, 0, [sh, drv](KThread*) {
                auto now = std::chrono::steady_clock::now();
                sh->bRanAt.store(std::chrono::duration_cast<std::chrono::microseconds>(
                                     now - sh->start)
                                     .count());
                sh->flag.store(true);
                if (sh->finished.fetch_add(1) + 1 == 2) {
                    Scheduler::get().wake(drv);
                }
            });

            Scheduler::get().block_current();
        },
        std::chrono::milliseconds(10000));

    CHECK(ok);
    CHECK(sh->flag.load());
    CHECK(sh->bRanAt.load() > 0);
    CHECK(sh->bRanAt.load() < 50000);
}

TEST_CASE("rotation never goes to lower priority") {
    auto spinning     = std::make_shared<std::atomic<bool>>(true);
    auto lowRan       = std::make_shared<std::atomic<int>>(0);
    auto finished     = std::make_shared<std::atomic<int>>(0);
    auto seenLowAtEnd = std::make_shared<std::atomic<int>>(-1);
    auto drv          = std::make_shared<KThread*>(static_cast<KThread*>(nullptr));

    bool ok = run_driver(
        [spinning, lowRan, finished, seenLowAtEnd, drv](KThread* self) {
            *drv = self;

            Scheduler::get().spawn(0x20, 0,
                [spinning, lowRan, finished, seenLowAtEnd, drv](KThread*) {
                    const auto start = std::chrono::steady_clock::now();
                    while (spinning->load()) {
                        if (std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - start).count() >= 20) {
                            break;
                        }
                        Scheduler::get().safe_point();
                    }

                    seenLowAtEnd->store(lowRan->load());
                    spinning->store(false);

                    if (finished->fetch_add(1) + 1 == 2) {
                        Scheduler::get().wake(*drv);
                    }
                });

            Scheduler::get().spawn(0x30, 0,
                [lowRan, finished, drv](KThread*) {
                    lowRan->store(1);

                    if (finished->fetch_add(1) + 1 == 2) {
                        Scheduler::get().wake(*drv);
                    }
                });

            Scheduler::get().block_current();
        },
        std::chrono::milliseconds(10000));

    CHECK(ok);
    CHECK(seenLowAtEnd->load() == 0);
}

TEST_CASE("excl_valid cleared on switch") {
    auto result = std::make_shared<std::atomic<int>>(-1);
    auto blockedFlag = std::make_shared<std::atomic<bool>>(false);
    auto finished = std::make_shared<std::atomic<int>>(0);
    auto guestPtr = std::make_shared<KThread*>(nullptr);

    auto driver = [result, blockedFlag, finished, guestPtr](KThread* self) {
        (void)self;
        *guestPtr = Scheduler::get().spawn(0x20, 0, [result, blockedFlag, finished](KThread*) {
            fab_current_ctx()->excl_valid = 1;
            blockedFlag->store(true);
            Scheduler::get().block_current();
            *result = fab_current_ctx()->excl_valid;
            finished->store(1);
        });

        while (!blockedFlag->load()) {
            Scheduler::get().yield();
        }

        Scheduler::get().wake(*guestPtr);

        while (finished->load() < 1) {
            Scheduler::get().yield();
        }
    };

    bool ok = run_driver(driver, std::chrono::milliseconds(10000));
    CHECK(ok);
    CHECK(result->load() == 0);
}

TEST_CASE("wake before block is not lost") {
    auto result = std::make_shared<std::atomic<uint32_t>>(0);
    auto wakerDone = std::make_shared<std::atomic<bool>>(false);
    auto finished = std::make_shared<std::atomic<bool>>(false);
    auto guest = std::make_shared<KThread*>(nullptr);

    auto driver = [result, wakerDone, finished, guest](KThread* self) {
        (void)self;
        KThread* g = Scheduler::get().spawn(0x20, 0, [result, finished](KThread*) {
            uint32_t reason = Scheduler::get().block_current();
            *result = reason;
            *finished = true;
        });
        *guest = g;

        std::thread([guest, wakerDone]() {
            Scheduler::get().wake(*guest, 0x77);
            *wakerDone = true;
        }).detach();

        while (!*wakerDone) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        while (!*finished) {
            Scheduler::get().yield();
        }
    };

    bool ok = run_driver(driver, std::chrono::milliseconds(10000));
    CHECK(ok);
    CHECK(*result == 0x77u);
    CHECK(*finished);
}

TEST_CASE("with_kernel_lock from non-guest thread while guests run") {
    auto counter      = std::make_shared<std::atomic<int>>(0);
    auto finished     = std::make_shared<std::atomic<int>>(0);
    auto nonGuestDone = std::make_shared<std::atomic<bool>>(false);
    auto drv          = std::make_shared<KThread*>(nullptr);
    auto sharedTouched = std::make_shared<std::atomic<int>>(0);

    auto driver = [counter, finished, nonGuestDone, drv, sharedTouched](KThread* self) {
        *drv = self;

        for (int i = 0; i < 2; ++i) {
            Scheduler::get().spawn(0x20, 0, [counter, finished, drv](KThread*) {
                for (int n = 0; n < 1000; ++n) {
                    Scheduler::get().yield();
                    counter->fetch_add(1);
                }
                if (finished->fetch_add(1) + 1 == 2) {
                    Scheduler::get().wake(*drv);
                }
            });
        }

        std::thread([sharedTouched, nonGuestDone] {
            for (int i = 0; i < 100; ++i) {
                Scheduler::get().with_kernel_lock([sharedTouched] { sharedTouched->fetch_add(1); });
            }
            nonGuestDone->store(true);
        }).detach();

        (void)Scheduler::get().block_current();
    };

    bool ok = run_driver(driver, std::chrono::milliseconds(20000));
    CHECK(ok);

    for (int i = 0; i < 5000 && !nonGuestDone->load(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(nonGuestDone->load());

    CHECK(sharedTouched->load() == 100);
}
