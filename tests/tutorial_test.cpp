#include "game/tutorial.hpp"
#include <limits>
using namespace hm2coop::game;
#define CHECK(test) do { if (!(test)) return __LINE__; } while (false)

int main() {
    TutorialEncounter live{}, down{}, done{};
    live.observe(41, 1337, 210, 432);
    CHECK(live.standing && !live.finished());
    down.observe(78, 80, 213.4, 408.2);
    CHECK(down.in_reach(210,383.5f) && !down.in_reach(195,463.5f));
    done.observe(51,-100,213,408);
    CHECK(!done.finished());
    done.observe(52,-100,99,408);
    CHECK(!done.finished());
    done.observe(52,-100,std::numeric_limits<float>::quiet_NaN(),408);
    CHECK(!done.finished());
    done.observe(52,-100,213,408);
    CHECK(done.finished() && !done.in_reach(213,408));
    TutorialAssist a;
    CHECK(a.step(false,true,true) == AssistKey::None);
    CHECK(a.step(true,false,true) == AssistKey::None);
    CHECK(a.step(true,true,false) == AssistKey::None);
    CHECK(a.step(true,true,true) == AssistKey::Press);
    CHECK(a.step(false,true,true) == AssistKey::Release);
    int presses = 0, releases = 0;
    for (int i=0;i<200;++i) {
        const auto key = a.step(true,true,true);
        presses += key == AssistKey::Press;
        releases += key == AssistKey::Release;
    }
    CHECK(presses == 3 && releases == 3);
}
