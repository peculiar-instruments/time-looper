// v1 (BEHAVIOUR.md "Time is counted in samples"): the output does not depend on the host's
// block size, in every wet mode and every loop mode, with the loop playing.

#include "TestRender.h"
#include <catch2/catch_test_macros.hpp>

using namespace testrender;
namespace param = timelooper::param;

namespace
{
Stereo play (int wetMode, int loopMode, const std::function<int (int)>& blockAt)
{
    PluginProcessor processor;
    set (processor, param::wetMode.id, static_cast<float> (wetMode));
    set (processor, param::loopMode.id, static_cast<float> (loopMode));
    set (processor, param::mix.id, 70.0f);
    processor.prepareToPlay (sampleRate, 512);
    auto out = render (processor, phrase (1.5), blockAt);   // the loop listens
    set (processor, param::loopOn.id, 1.0f);
    const auto looped = render (processor, phrase (1.5), blockAt);
    out.left.insert (out.left.end(), looped.left.begin(), looped.left.end());
    out.right.insert (out.right.end(), looped.right.begin(), looped.right.end());
    return out;
}

double differenceDb (const std::vector<float>& a, const std::vector<float>& b)
{
    auto diff = 0.0, ref = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        diff += (static_cast<double> (a[i]) - b[i]) * (static_cast<double> (a[i]) - b[i]);
        ref += static_cast<double> (a[i]) * a[i];
    }
    return db (diff / std::max (ref, 1.0e-30));
}
}

TEST_CASE ("Block sizes: every wet and loop mode renders the same at any host block size", "[blocks][v1]")
{
    const std::array<int, 6> uneven { 1, 7, 64, 500, 33, 4096 };
    for (int wet = 0; wet < 3; ++wet)
        for (int loop = 0; loop < 3; ++loop)
        {
            CAPTURE (wet, loop);
            const auto reference = play (wet, loop, [] (int) { return 64; });
            for (const auto& [name, blockAt] : std::vector<std::pair<const char*, std::function<int (int)>>> {
                     { "512", [] (int) { return 512; } },
                     { "uneven", [&uneven] (int n) { return uneven[static_cast<std::size_t> (n) % uneven.size()]; } } })
            {
                CAPTURE (name);
                const auto other = play (wet, loop, blockAt);
                CHECK (differenceDb (reference.left, other.left) < -80.0);
                CHECK (differenceDb (reference.right, other.right) < -80.0);
            }
        }
}
