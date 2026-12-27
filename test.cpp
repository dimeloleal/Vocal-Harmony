#include "Engine.h"
#include <cstdio>
int main() {
    const double sr = 44100; std::vector<float> x;
    for (int midi : {60, 64, 67, 65, 62, 60}) {
        const double f = 440 * std::pow(2.0, (midi - 69) / 12.0);
        for (int i = 0; i < 26000; ++i) {
            const double p = 6.2831853 * f * i / sr, env = std::min({1.0, i / 500.0, (22000 - i) / 500.0});
            x.push_back((float) (std::max(0.0, env) * (.4 * std::sin(p) + .2 * std::sin(2 * p) + .1 * std::sin(3 * p))));
        }
    }
    const auto a = vh::analyze(x, sr);
    std::printf("tono %d escala %d\nvoz:", a.key, a.scale);
    for (auto& n : a.notes) std::printf(" %d", n.midi);
    for (int steps : {2, -2, 4}) {
        std::printf("\n%+d esperado:", steps);
        for (auto& n : a.notes) std::printf(" %d", vh::harmonyNote(n.midi, 0, 0, steps));
        std::printf("\n%+d medido:  ", steps);
        for (auto& n : vh::analyze(vh::render(x, sr, a, 0, 0, steps, 0, 1), sr).notes) std::printf(" %d", n.midi);
    }
    std::puts("");
}
