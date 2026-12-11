#include "doctest/doctest.h"
#include <cstdint>
#include "hle/frame_counter.hpp"

TEST_CASE("frame counter reaches N only with consecutive same-thread waits") {
    fab::hle::FrameCounter fc(3);
    CHECK(fc.target() == 3U);
    CHECK(fc.count() == 0U);

    CHECK_FALSE(fc.on_gsp_wait_wake(1, 0x100));
    CHECK(fc.count() == 1U);
    CHECK(fc.thread_id() == 1U);
    CHECK(fc.last_pc() == 0x100U);

    CHECK_FALSE(fc.on_gsp_wait_wake(1, 0x104));
    CHECK(fc.count() == 2U);
    CHECK(fc.thread_id() == 1U);
    CHECK(fc.last_pc() == 0x104U);

    CHECK(fc.on_gsp_wait_wake(1, 0x108));
    CHECK(fc.count() == 3U);
    CHECK(fc.thread_id() == 1U);
    CHECK(fc.last_pc() == 0x108U);

    fab::hle::FrameCounter fc2(3);
    CHECK_FALSE(fc2.on_gsp_wait_wake(1, 0x100));
    CHECK(fc2.count() == 1U);
    CHECK(fc2.thread_id() == 1U);

    CHECK_FALSE(fc2.on_gsp_wait_wake(2, 0x200));
    CHECK(fc2.count() == 1U);
    CHECK(fc2.thread_id() == 2U);
    CHECK(fc2.last_pc() == 0x200U);

    CHECK_FALSE(fc2.on_gsp_wait_wake(2, 0x204));
    CHECK(fc2.count() == 2U);
    CHECK(fc2.thread_id() == 2U);

    CHECK_FALSE(fc2.on_gsp_wait_wake(1, 0x100));
    CHECK(fc2.count() == 1U);
    CHECK(fc2.thread_id() == 1U);

    CHECK_FALSE(fc2.on_gsp_wait_wake(1, 0x100));
    CHECK(fc2.count() == 2U);
    CHECK(fc2.thread_id() == 1U);

    CHECK(fc2.on_gsp_wait_wake(1, 0x100));
    CHECK(fc2.count() == 3U);
    CHECK(fc2.last_pc() == 0x100U);
}
