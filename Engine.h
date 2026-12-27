// Analisis (YIN), tonalidad, armonias diatonicas y cambio de tono PSOLA (conserva formantes).
#pragma once
#include <algorithm>
#include <cmath>
#include <random>
#include <vector>
namespace vh {
constexpr int hop = 512, win = 1024;
struct Note { int start, end, midi; };            // inicio y fin en bloques de 'hop'
struct Analysis { std::vector<float> f0; std::vector<Note> notes; int key = 0, scale = 0; };
inline const int scales[4][7] = {{0,2,4,5,7,9,11},{0,2,3,5,7,8,10},{0,2,3,5,7,8,11},{0,2,3,5,7,9,11}};
inline float toMidi(float hz) { return 69.f + 12.f * std::log2(hz / 440.f); }

inline float pitchAt(const float* x, double sr) {
    const int lo = (int) (sr / 900), hi = (int) (sr / 70);
    float energy = 0; for (int i = 0; i < win; ++i) energy += x[i] * x[i];
    if (energy / win < 1e-4f) return 0;                       // silencio
    std::vector<float> d((size_t) hi + 1, 1.f);
    float sum = 0;
    for (int t = 1; t <= hi; ++t) {
        float v = 0; for (int i = 0; i < win; ++i) { const float e = x[i] - x[i + t]; v += e * e; }
        sum += v; d[(size_t) t] = sum > 0 ? v * t / sum : 1.f;
    }
    for (int t = lo; t < hi; ++t)
        if (d[(size_t) t] < .15f) {
            while (t + 1 < hi && d[(size_t) t + 1] < d[(size_t) t]) ++t;
            const float a = d[(size_t) t - 1], b = d[(size_t) t], c = d[(size_t) t + 1], den = a - 2 * b + c;
            return (float) (sr / (t + (den != 0 ? .5f * (a - c) / den : 0.f)));
        }
    return 0;
}

inline Analysis analyze(const std::vector<float>& x, double sr) {
    Analysis a;
    const size_t need = win + (size_t) (sr / 70) + 1;
    for (size_t p = 0; p + need < x.size(); p += hop) a.f0.push_back(pitchAt(&x[p], sr));
    int start = 0, last = -1;
    for (int i = 0; i <= (int) a.f0.size(); ++i) {
        const int m = i < (int) a.f0.size() && a.f0[(size_t) i] > 0 ? (int) std::lround(toMidi(a.f0[(size_t) i])) : -1;
        if (m == last) continue;
        if (last >= 0 && i - start >= 5) a.notes.push_back({start, i, last});
        start = i; last = m;
    }
    // Tonalidad: perfiles de Krumhansl ponderados por duracion.
    const float prof[2][12] = {{6.35f,2.23f,3.48f,2.33f,4.38f,4.09f,2.52f,5.19f,2.39f,3.66f,2.29f,2.88f},
                               {6.33f,2.68f,3.52f,5.38f,2.6f,3.53f,2.54f,4.75f,3.98f,2.69f,3.34f,3.17f}};
    float h[12] = {}; for (auto& n : a.notes) h[n.midi % 12] += (float) (n.end - n.start);
    float mean = 0; for (float v : h) mean += v / 12;
    float best = -1e9f;
    for (int mode = 0; mode < 2; ++mode) {
        float pm = 0; for (float v : prof[mode]) pm += v / 12;
        float pn = 0; for (float v : prof[mode]) pn += (v - pm) * (v - pm);
        for (int k = 0; k < 12; ++k) {
            float s = 0; for (int i = 0; i < 12; ++i) s += (h[(k + i) % 12] - mean) * (prof[mode][i] - pm);
            s /= std::sqrt(pn);
            if (s > best) { best = s; a.key = k; a.scale = mode; }
        }
    }
    return a;
}

// Mueve 'steps' grados dentro de la escala desde la nota mas cercana.
inline int harmonyNote(int midi, int key, int scale, int steps) {
    int best = 0, dist = 1000;
    for (int deg = 0; deg < 80; ++deg) {
        const int n = key + 12 * (deg / 7) + scales[scale][deg % 7];
        if (std::abs(n - midi) < dist) { dist = std::abs(n - midi); best = deg; }
    }
    const int d = std::max(0, best + steps);
    return key + 12 * (d / 7) + scales[scale][d % 7];
}

inline std::vector<float> render(const std::vector<float>& x, double sr, const Analysis& a,
                                 int key, int scale, int steps, float humanize, unsigned seed) {
    const int n = (int) x.size(), frames = (int) a.f0.size();
    std::vector<float> out((size_t) n), weight((size_t) n);
    std::mt19937 rng(seed);
    auto jitter = [&] { return (float) (rng() % 2001u) / 1000.f - 1.f; };
    const int delay = (int) (std::abs(jitter()) * humanize * .025 * sr);    // hasta 25 ms
    for (const auto& note : a.notes) {
        const float semis = (float) (harmonyNote(note.midi, key, scale, steps) - note.midi)
                          + jitter() * humanize * .15f;                     // hasta 15 cents
        const float ratio = std::pow(2.f, semis / 12.f);
        const int from = note.start * hop, to = std::min(n, note.end * hop + win / 2);
        auto period = [&](int pos) {
            const float f = a.f0[(size_t) std::clamp(pos / hop, note.start, std::min(note.end, frames) - 1)];
            return (int) (sr / (f > 0 ? f : 440.f * std::pow(2.f, (note.midi - 69) / 12.f)));
        };
        auto peak = [&](int lo, int hi) {
            lo = std::clamp(lo, 0, n - 1); hi = std::clamp(hi, lo + 1, n);
            return (int) (std::max_element(x.begin() + lo, x.begin() + hi) - x.begin());
        };
        std::vector<int> marks { peak(from, from + period(from)) };
        while (marks.back() < to) {
            const int T = period(marks.back()), next = marks.back() + T;
            if (next >= n - 1) break;
            marks.push_back(std::max(marks.back() + T / 2, peak(next - T / 5, next + T / 5)));
        }
        size_t m = 0;
        for (double s = marks[0]; s < to; s += period((int) s) / ratio) {
            while (m + 1 < marks.size() && std::abs(marks[m + 1] - s) < std::abs(marks[m] - s)) ++m;
            const int T = period(marks[m]);
            for (int i = -T; i < T; ++i) {
                const int src = marks[m] + i, dst = (int) s + i + delay;
                if (src < 0 || src >= n || dst < 0 || dst >= n) continue;
                const float w = .5f + .5f * std::cos(3.14159265f * i / T);
                out[(size_t) dst] += w * x[(size_t) src]; weight[(size_t) dst] += w;
            }
        }
    }
    for (int i = 0; i < n; ++i) if (weight[(size_t) i] > 1.f) out[(size_t) i] /= weight[(size_t) i];
    return out;
}
}
