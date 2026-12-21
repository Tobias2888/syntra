#include "engine/HeardPosition.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace syntra;
using Catch::Approx;

TEST_CASE ("Heard position: before any sound the run start is heard", "[engine][pdc]")
{
    HeardPosition heard;
    CHECK (heard.getHeardTick (100, 42.0) == Approx (42.0)); // nothing played yet

    heard.mark (0, 960.0, 0.04);
    heard.advance (64);
    CHECK (heard.getHeardTick (100, 0.0) == Approx (960.0)); // the delayed output has not arrived yet
    heard.mark (0, 960.0 + 64 * 0.04, 0.04);
    heard.advance (64);
    CHECK (heard.getHeardTick (100, 0.0) == Approx (960.0 + 28 * 0.04));
    CHECK (heard.getHeardTick (0, 0.0) == Approx (960.0 + 128 * 0.04));
}

TEST_CASE ("Heard position follows loops and tempo changes with a delay", "[engine][pdc]")
{
    HeardPosition heard;
    // 1000 samples from tick 0 at 1 tick per sample, then a loop back to 200 in the middle of the next block
    heard.mark (0, 0.0, 1.0);
    heard.advance (1000);
    heard.mark (0, 1000.0, 1.0);
    heard.mark (500, 200.0, 1.0);
    heard.advance (1000);
    CHECK (heard.getHeardTick (0, 0.0) == Approx (700.0));
    CHECK (heard.getHeardTick (400, 0.0) == Approx (300.0));
    CHECK (heard.getHeardTick (600, 0.0) == Approx (1400.0)); // still before the loop
    // the tempo doubles
    heard.mark (0, 700.0, 2.0);
    heard.advance (100);
    CHECK (heard.getHeardTick (0, 0.0) == Approx (900.0));
    CHECK (heard.getHeardTick (150, 0.0) == Approx (650.0));

    heard.reset();
    CHECK (heard.getHeardTick (0, 5.0) == Approx (5.0));
}

TEST_CASE ("Heard position keeps a long history when nothing jumps", "[engine][pdc]")
{
    HeardPosition heard;
    for (int block = 0; block < 5000; ++block)
    {
        heard.mark (0, block * 32.0, 1.0); // continues the previous block: no new mark
        heard.advance (32);
    }
    CHECK (heard.getHeardTick (100000, 0.0) == Approx (5000 * 32.0 - 100000));
}
