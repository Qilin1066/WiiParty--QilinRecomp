// Pictures between frames and the wider picture together, without a window,
// GPU or game data: Mario Kart's mkdd_interp_test, on Wii Play's frames (its
// states kept whole; a frame is widened only where it holds a scene, hud.cpp).
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <thread>
#include <utility>
#include <vector>

#include "between_clock.hpp"
#include "gpu_load.hpp"
#include "hud.hpp"
#include "interp.hpp"
#include "phone.hpp"
#include "tuning.hpp"

// Only the Blender is exercised: no matrix-loader replacement is installed.
namespace party::mtxtag {
bool installed() { return false; }
}  // namespace party::mtxtag

namespace {
namespace gx = party::gx;
namespace hud = party::hud;
namespace interp = party::interp;
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}
void identity(float* m) {
    std::fill(m, m + 12, 0.0f);
    m[0] = m[5] = m[10] = 1.0f;
}
gx::StateInfo info(uint16_t view, uint32_t load = gx::kNoLoad) {
    gx::StateInfo i{};
    std::fill(std::begin(i.load), std::end(i.load), gx::kNoLoad);
    i.view = view;
    i.load[0] = load;
    return i;
}
void add_view(gx::Frame& f) {
    gx::View v{};
    identity(v.m);
    v.has_projection = true;
    v.projection[0] = v.projection[2] = 2.0f;
    v.projection[4] = -1.0f / 399.0f;
    v.projection[5] = -400.0f / 399.0f;
    f.views.push_back(v);
}
// A model under view `view`, moved `x` across, and its draw: a camera's view across the frame.
void add_model(gx::Frame& f, uint16_t view, float x) {
    gx::Load l{};
    l.tag = 0x80001000u;
    l.view = view;
    identity(l.mv);
    l.mv[3] = x;
    gx::State s{};
    std::memcpy(s.posmtx, l.mv, sizeof l.mv);
    s.nrmmtx[0][0] = s.nrmmtx[1][1] = s.nrmmtx[2][2] = 1.0f;
    const auto& p = f.views[view].projection;
    s.projection[0][0] = p[0], s.projection[1][1] = p[2];
    s.projection[2][2] = p[4], s.projection[2][3] = p[5];
    s.projection[3][2] = -1.0f;
    gx::Draw d{};
    d.state = uint32_t(f.states.size());
    d.direct = 1;
    d.index_count = 3;
    d.first_index = uint32_t(f.vertices.size());
    d.viewport[2] = 640, d.viewport[3] = 480;
    d.scissor[2] = 640, d.scissor[3] = 480;
    f.vertices.resize(f.vertices.size() + 3);
    for (unsigned i = 0; i < 3; ++i) f.vertices[d.first_index + i] = {};
    f.state_info.push_back(info(view, uint32_t(f.loads.size())));
    f.loads.push_back(l);
    f.states.push_back(s);
    f.packets.push_back({gx::Packet::kDraw, uint32_t(f.draws.size())});
    f.draws.push_back(d);
}
void add_hud(gx::Frame& f, float x0 = 20, float y0 = 20, float x1 = 100, float y1 = 60) {
    gx::State s{};
    s.posmtx[0][0] = s.posmtx[1][1] = s.posmtx[2][2] = 1;
    s.projection[0][0] = 2.0f / 640;
    s.projection[0][3] = -1;
    s.projection[1][1] = 2.0f / 480;
    s.projection[1][3] = -1;
    s.projection[3][3] = 1;
    s.pixel_center[0] = s.pixel_center[1] = 1;
    gx::Draw d{};
    d.state = uint32_t(f.states.size());
    d.direct = 1;
    d.index_count = 3;
    d.first_index = uint32_t(f.vertices.size());
    d.viewport[2] = 640, d.viewport[3] = 480;
    d.scissor[2] = 640, d.scissor[3] = 480;
    f.states.push_back(s);
    f.state_info.push_back(info(gx::kNoView));
    f.vertices.resize(f.vertices.size() + 3);
    const float xy[3][2] = {{x0, y0}, {x1, y0}, {x0, y1}};
    for (unsigned i = 0; i < 3; ++i) {
        auto& v = f.vertices[d.first_index + i];
        v = {};
        v.pos[0] = xy[i][0], v.pos[1] = xy[i][1];
    }
    f.packets.push_back({gx::Packet::kDraw, uint32_t(f.draws.size())});
    f.draws.push_back(d);
}
// A camera's step is weighed against its step in the pair just before only: after frames that
// weren't paired, a step that would be a cut with none known before is one, whatever an older
// pair's step was (a camera stepping 1 a tick, then 5 four frames on: 5 is beyond the 1.56 of
// the far distance, and under six times the old step).
void skipped_frames() {
    gx::Frame f[4];
    const float eye[4] = {0.0f, 1.0f, 10.0f, 15.0f};
    for (unsigned i = 0; i < 4; ++i) {
        add_view(f[i]);
        f[i].views[0].m[3] = -eye[i];
        add_model(f[i], 0, 0);
        f[i].serial = i + 1;
    }
    interp::Blender b;
    const bool first = b.pair(f[0], f[1]);
    const uint32_t first_cuts = b.counts().cuts;
    b.pair(f[2], f[3]);
    check(first && first_cuts == 0 && b.counts().cuts == 1, "a camera's step after frames not paired is weighed as the first one");
}
float widening = 1;
void widened_interpolation() {
    hud::set_widening_source([] { return widening; });
    for (float w : {4.0f / 3, 16.0f / 9, 8.0f / 3})
        for (auto place : {hud::Place::edges, hud::Place::middle}) {
            widening = w;
            hud::set_place(place);
            gx::Frame prev, cur;
            add_view(prev), add_view(cur);
            add_model(prev, 0, 0), add_model(cur, 0, 0.5f);
            add_hud(prev), add_hud(cur);
            hud::place(prev), hud::place(cur);
            check(cur.widening == w && prev.widening == w, "a frame with a scene is widened");
            check(cur.draws[0].state >= 2 && cur.draws[1].state >= 2, "widening made separate scene and HUD states");
            check(cur.state_info.size() == cur.states.size(), "the placed states keep their interpolation metadata");
            interp::Blender b;
            const bool paired = b.pair(prev, cur);
            check(paired && b.counts().paired == 1, "widescreen and interpolation work together");
            if (!paired) continue;
            std::vector<gx::State> out(cur.states.size());
            b.states(cur, 0.5f, out.data());
            check(std::fabs(out[cur.draws[0].state].posmtx[0][3] - 0.25f) < 1e-5f, "the widened camera's model moves halfway");
            check(std::fabs(out[cur.draws[0].state].projection[0][0] - 2.0f / w) < 1e-6f, "and keeps its widened projection");
            const auto& hud_state = cur.states[cur.draws[1].state];
            check(std::memcmp(&hud_state, &out[cur.draws[1].state], sizeof hud_state) == 0, "interpolation leaves the placed HUD unchanged");
        }
    widening = 1;
    hud::set_widening_source(nullptr);
}
void independent_views() {
    // One of view 0's two identically tagged objects disappears. View 1's object must still
    // pair, whatever the other view's visibility.
    for (uint16_t views : {uint16_t(2), uint16_t(4)}) {
        gx::Frame prev, cur;
        for (uint16_t v = 0; v < views; ++v) add_view(prev), add_view(cur);
        for (uint16_t v = 0; v < views; ++v) {
            add_model(prev, v, float(v));
            if (v == 0) add_model(prev, v, 0.8f);
            add_model(cur, v, float(v) + 0.2f);
        }
        interp::Blender b;
        check(b.pair(prev, cur), "frames with several views can blend");
        check(b.counts().paired == views - 1u && b.counts().alone == 1, "a change of what is seen affects only its own view");
        std::vector<gx::State> out(cur.states.size());
        b.states(cur, 0.5f, out.data());
        for (uint16_t v = 1; v < views; ++v)
            check(std::fabs(out[v].posmtx[0][3] - (float(v) + 0.1f)) < 1e-5f, "the other views' objects keep moving smoothly");
        b.states(cur, 1.0f, out.data());
        const auto& own = cur.states[1];
        check(std::memcmp(&own, &out[1], sizeof own) == 0, "phase one remains the exact real frame");
    }
}

void materials(gx::Frame& f, float a, float b) {
    auto s = f.states[0];
    f.states.clear();
    s.posmtx[30][0] = s.posmtx[31][1] = s.posmtx[32][2] = 1.0f;
    s.posmtx[30][3] = a;
    s.bp[0x94 / 4][0x94 % 4] = 0x100;
    f.states.push_back(s);
    s.posmtx[30][3] = b;
    s.bp[0x94 / 4][0x94 % 4] = 0x200;
    f.states.push_back(s);
    f.state_info.push_back(f.state_info[0]);
}

void texture_materials() {
    gx::Frame prev, cur;
    add_view(prev), add_view(cur);
    add_model(prev, 0, 0), add_model(cur, 0, 0.2f);
    materials(prev, 0.1f, 0.2f);
    materials(cur, 0.12f, 0.22f);
    interp::Blender b;
    check(b.pair(prev, cur), "multi-material frames pair");
    std::vector<gx::State> out(cur.states.size());
    b.states(cur, 0.5f, out.data());
    check(std::fabs(out[0].posmtx[30][3] - 0.11f) < 1e-5f, "first material scrolls from its own previous state");
    check(std::fabs(out[1].posmtx[30][3] - 0.21f) < 1e-5f, "second material never scrolls from the first material");
    const auto first = cur.states[0];
    // A changed material count cannot be matched by ordinal.
    const auto only = cur.states[1];
    cur.states.clear();
    cur.states.push_back(only);
    cur.state_info.resize(1);
    b.pair(prev, cur);
    b.states(cur, 0.5f, out.data());
    check(out[0].posmtx[30][3] == 0.22f, "ambiguous material counts keep the new texture transform");
    cur.states.push_back(first);
    cur.state_info.push_back(cur.state_info[0]);
    b.pair(prev, cur);
    b.states(cur, 0.5f, out.data());
    check(out[0].posmtx[30][3] == 0.22f && out[1].posmtx[30][3] == 0.12f, "reordered image bindings never blend different materials");
}

void recorded_shape() {
    hud::set_widening_source([] { return widening; });
    hud::set_place(hud::Place::stretched);
    gx::Frame wide, menu;
    add_view(wide), add_view(menu);
    add_model(wide, 0, 0), add_model(menu, 0, 0.2f);
    widening = 2;
    hud::place(wide);  // stretched still needs the shape
    widening = 1;
    hud::place(menu);
    check(wide.widening == 2 && menu.widening == 1, "queued frames keep their own shapes");
    interp::Blender b;
    check(!b.pair(wide, menu), "a change of shape never blends incompatible projections");
    wide.clear();
    check(wide.widening == 1, "recycled frames reset their shape");
    hud::set_widening_source(nullptr);
}

void perspective_overlay() {
    gx::Frame prev, cur;
    add_view(prev), add_view(cur);
    // A moving world camera alongside a screen-space perspective pass.
    cur.views[0].m[3] = 0.2f;
    add_model(prev, 0, 0), add_model(cur, 0, 0.2f);
    add_model(cur, 0, 12);
    cur.loads[1].tag = 0x80002000u;  // a newly appearing element, with its own load
    const auto world = cur.states[0];
    auto overlay = cur.states[1];
    overlay.projection[0][0] *= 2;
    overlay.posmtx[0][3] = 12;
    overlay.lights[0].pos[0] = 7;
    cur.states.clear();
    cur.states.push_back(world);
    cur.states.push_back(overlay);
    interp::Blender b;
    check(b.pair(prev, cur), "world geometry still pairs beside a perspective overlay");
    std::vector<gx::State> out(cur.states.size());
    b.states(cur, 0.5f, out.data());
    check(std::fabs(out[0].posmtx[0][3] - 0.1f) < 1e-5f, "the world camera still interpolates");
    check(std::memcmp(&overlay, &out[1], sizeof overlay) == 0, "a separate perspective overlay keeps its matrices, lights and projection");
}

void changed_texgen() {
    for (unsigned mode = 0; mode < 4; ++mode) {
        gx::Frame prev, cur;
        add_view(prev), add_view(cur);
        add_model(prev, 0, 0), add_model(cur, 0, 0.2f);
        materials(prev, 0.1f, 0.2f), materials(cur, 0.12f, 0.22f);
        auto s = cur.states[0];
        if (mode == 0) s.xf[2][0] = 1;
        if (mode == 1) s.xf[4][0] = 1;
        if (mode == 2) s.texdims[0][2] = 128;
        if (mode == 3) s.postmtx[0][3] = 0.5f;
        const auto other = cur.states[1];
        cur.states.clear();
        cur.states.push_back(s);
        cur.states.push_back(other);
        interp::Blender b;
        check(b.pair(prev, cur), "changed texgen does not disrupt model interpolation");
        std::vector<gx::State> out(cur.states.size());
        b.states(cur, 0.5f, out.data());
        check(out[0].posmtx[30][3] == 0.12f, "a changed texture coordinate system keeps its new transform");
        check(std::fabs(out[1].posmtx[30][3] - 0.21f) < 1e-5f, "an unaffected material still scrolls smoothly");
    }
}

// Wii Play's model items (801C0090's loads): no id tells them apart (their world matrices are
// at new addresses each frame), so the n-th load of the site pairs with the n-th. Three items
// moving apart pair in order and are half way at 0.5; a frame with one more item pairs none of
// them (drawn as the newer frame has them, never one item blended towards another).
void items_by_order() {
    const auto frame = [](gx::Frame& f, std::initializer_list<float> xs) {
        add_view(f);
        for (float x : xs) {
            add_model(f, 0, x);
            f.loads.back().tag = 0x801C021Au, f.loads.back().id = 0;
        }
    };
    gx::Frame prev, cur;
    frame(prev, {-1.0f, 0.0f, 1.0f});
    frame(cur, {-1.2f, 0.1f, 1.4f});
    interp::Blender b;
    check(b.pair(prev, cur) && b.counts().paired == 3 && b.counts().alone == 0, "items without an id pair by their order");
    std::vector<gx::State> out(cur.states.size());
    b.states(cur, 0.5f, out.data());
    check(std::fabs(out[0].posmtx[0][3] + 1.1f) < 1e-5f && std::fabs(out[1].posmtx[0][3] - 0.05f) < 1e-5f &&
              std::fabs(out[2].posmtx[0][3] - 1.2f) < 1e-5f,
          "each item is half way to its own place");
    gx::Frame more;
    frame(more, {-1.2f, 0.1f, 1.4f, 3.0f});
    b.pair(prev, more);
    check(b.counts().paired == 0 && b.counts().alone == 4, "another count of items pairs none of them");
    out.resize(more.states.size());
    b.states(more, 0.5f, out.data());
    check(std::fabs(out[1].posmtx[0][3] - 0.1f) < 1e-5f, "and they stay where the newer frame has them");
}

// A cut the camera's place doesn't show: the field of view or the depth range jumping in a tick.
void projection_cuts() {
    gx::Frame prev, cur;
    add_view(prev), add_view(cur);
    const gx::View still = cur.views[0];
    gx::View zoom = still, wider = still, own = still, deeper = still, none = still;
    zoom.projection[0] *= 1.5f, zoom.projection[2] *= 1.5f;
    wider.projection[0] /= 1.4f, wider.projection[2] /= 1.4f;
    own.projection[0] *= 1.05f, own.projection[2] *= 1.05f;  // a camera's own few percent
    deeper.projection[5] *= 3.0f;
    check(interp::projection_jump(still, zoom) && interp::projection_jump(still, wider), "a zoom cut either way is a cut");
    check(!interp::projection_jump(still, own) && !interp::projection_jump(still, still), "a camera's own zoom is not");
    check(interp::projection_jump(still, deeper), "a depth range three times as deep is a cut");
    none = zoom, none.has_projection = false;
    check(!interp::projection_jump(still, none), "without a projection nothing is said");
}

// The blend of two matrices: rotations as rotations (half a half turn stands a bar on end).
void blend_maths() {
    const float a[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    const float c = std::cos(3.0f), s = std::sin(3.0f);  // about 172 degrees about z, 2 across
    const float b[12] = {c, -s, 0, 2, s, c, 0, 0, 0, 0, 1, 0};
    float m[12];
    interp::blend_matrix(a, b, 0.5f, m);
    check(std::fabs(m[3] - 1.0f) < 1e-5f, "the translation is blended linearly");
    check(std::fabs(m[0] - std::cos(1.5f)) < 1e-4f && std::fabs(m[4] - std::sin(1.5f)) < 1e-4f, "the rotation by slerp: half the turn");
    check(std::fabs(m[0] * m[0] + m[4] * m[4] - 1.0f) < 1e-4f, "and stays a rotation (no shrinking speck)");
}

float twice_wide() { return 2; }
bool follows_world(const gx::Frame&, const gx::Draw&) { return true; }
void callback_handoff() {
    hud::set_place(hud::Place::edges);
    std::atomic<bool> start{false};
    std::thread setter([&] {
        while (!start.load(std::memory_order_acquire)) {
        }
        for (unsigned i = 0; i < 20000; ++i) {
            hud::set_widening_source(i & 1 ? twice_wide : nullptr);
            hud::set_follows_world(i & 1 ? follows_world : nullptr);
        }
    });
    start.store(true, std::memory_order_release);
    bool valid = true;
    for (unsigned i = 0; i < 20000; ++i) {
        gx::Frame f;
        add_view(f);
        add_model(f, 0, 0);
        add_hud(f);
        hud::place(f);
        valid = valid && (f.widening == 1 || f.widening == 2);
    }
    setter.join();
    check(valid, "callback changes use one valid snapshot for each frame");
    hud::set_widening_source(nullptr);
    hud::set_follows_world(nullptr);
}

// A sheared model that turns, a kart's wheel in Mario Kart: Double Dash: spin about the axle, a slight lean, a scale of the wheel's
// height and length but not its width, the kart's heading. The lean between the scale and the spin
// shears the matrix. Its size (the lengths of the rows, seen from the kart: spinning doesn't change
// them) must hold through the whole of any step, a large one too.
void spinning_wheel() {
    const auto after = [](const float* a, const float* b, float* out) {  // the 3x3s, a after b
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) out[4 * i + j] = a[4 * i] * b[j] + a[4 * i + 1] * b[4 + j] + a[4 * i + 2] * b[8 + j];
            out[4 * i + 3] = 0;
        }
    };
    const auto wheel = [&](float spin, float lean, float scale, float heading, float mirror, bool tumbling, float* out) {
        const float turn[12] = {1, 0, 0, 0, 0, std::cos(spin), -std::sin(spin), 0, 0, std::sin(spin), std::cos(spin), 0};
        const float leans[12] = {std::cos(lean), -std::sin(lean), 0, 0, std::sin(lean), std::cos(lean), 0, 0, 0, 0, 1, 0};
        const float scales[12] = {mirror, 0, 0, 0, 0, scale, 0, 0, 0, 0, scale, 0};
        const float faces[12] = {std::cos(heading), 0, std::sin(heading), 0, 0, 1, 0, 0, -std::sin(heading), 0, std::cos(heading), 0};
        float a[12], b[12];
        if (tumbling) {  // the other way about: the turn is outside the scale
            after(scales, leans, a), after(turn, a, b);
        } else {
            after(leans, turn, a), after(scales, a, b);
        }
        after(faces, b, out);
    };
    bool kept = true, sized = true, ends = true;
    float smallest = 1;  // (what entry by entry would give, so the test is known to be of the case)
    for (const float scale : {1.061f, 1.1f, 1.33f, 1.55f})
        for (const float mirror : {1.0f, -1.0f})
            for (const bool tumbling : {false, true})
                for (const float step : {0.1f, 0.436f, 1.7f, -2.18f, 3.1f}) {
                    float a[12], b[12], out[12];
                    wheel(0.3f, 0.05f, scale, 0.7f, mirror, tumbling, a), wheel(0.3f + step, 0.05f, scale, 0.7f, mirror, tumbling, b);
                    const auto close_to = [&](const float* m) {
                        for (int i = 0; i < 12; ++i)
                            if (!(std::fabs(out[i] - m[i]) < 1e-4f)) return false;
                        return true;
                    };
                    interp::blend_matrix(a, b, 0.0f, out), ends &= close_to(a);
                    interp::blend_matrix(a, b, 1.0f, out), ends &= close_to(b);
                    for (int k = 0; k <= 16; ++k) {
                        const float t = float(k) / 16;
                        interp::blend_matrix(a, b, t, out);
                        // Exactly the same wheel turned part of the way.
                        float between[12];
                        wheel(0.3f + step * t, 0.05f, scale, 0.7f, mirror, tumbling, between);
                        kept &= close_to(between);
                        const auto volume = [](const float* m) {
                            return m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
                        };
                        sized &= std::fabs(volume(out) / volume(a) - 1) < 1e-3f;
                        float height = 0, whole = 0;
                        for (int j = 0; j < 3; ++j) {
                            const float mid = a[4 + j] + (b[4 + j] - a[4 + j]) * t;
                            height += mid * mid, whole += a[4 + j] * a[4 + j];
                        }
                        if (!tumbling && step == -2.18f) smallest = std::min(smallest, std::sqrt(height / whole));
                    }
                }
    check(ends, "a spinning wheel's picture at either end of the step is the frame's own");
    check(kept, "a spinning wheel between frames is the same wheel, turned part of the way");
    check(sized, "a spinning wheel keeps its size between frames");
    check(smallest < 0.5f, "blended entry by entry, the wheel would have shrunk to under half");
}
struct Watched {
    double worst = 0;       // the largest difference between a step of the game's time and the display's own, in ticks
    double off = 0;         // the steps' usual difference (root mean square)
    unsigned repeated = 0;  // pictures at the same moment as the one before
    unsigned own = 0;       // pictures that are a frame itself (nothing drawn)
    unsigned pictures = 0;
};
Watched watch(double hz, double jitter_ms, unsigned steps) {
    constexpr double tick = 1001.0 / 60000.0 * 1e9;
    const double refresh = steps ? tick / steps : 1e9 / hz;
    interp::BetweenClock clock;
    interp::SeenAt seen_at;
    Watched w;
    uint32_t random = 1;
    const auto finished = [&](int64_t n) {
        random = random * 1664525u + 1013904223u;
        return 1e9 + double(n) * tick + (double(random >> 16) / 65535.0 * 2 - 1) * jitter_ms * 1e6;
    };
    int64_t newest = -1;
    double next = finished(0), before = 0;
    for (unsigned k = 0; k < unsigned(60 * hz); ++k) {
        const double vblank = 1e9 + double(k) * refresh + 0.3e6;
        while (next <= vblank) clock.frame(uint64_t(next), tick), next = finished(++newest + 1);
        if (newest < 0) continue;
        const uint64_t seen = seen_at(uint64_t(vblank + refresh), uint64_t(refresh));
        const double phase = clock.phase(uint64_t(vblank), seen, tick, steps), shown = double(newest) + phase;
        if (k > unsigned(hz)) {  // (settled within a second)
            const double off = std::fabs(shown - before - refresh / tick);
            w.worst = std::max(w.worst, off), w.off += off * off, ++w.pictures;
            w.repeated += shown - before < 1e-6, w.own += phase == 1.0;
        }
        before = shown;
    }
    w.off = std::sqrt(w.off / w.pictures);
    return w;
}
void even_pictures() {
    char text[160];
    const auto say = [&](double hz, const Watched& w) {
        std::snprintf(text, sizeof text, "%.0f Hz: steps off by %.3f of a tick usually, %.3f at worst; %u of %u repeated", hz, w.off, w.worst, w.repeated, w.pictures);
        return text;
    };
    for (const double hz : {90.0, 100.0, 144.0, 165.0}) {
        const Watched still = watch(hz, 0, 0), lively = watch(hz, 1.5, 0);
        check(still.worst < 0.02 && still.repeated == 0, say(hz, still));
        check(lively.off < 0.05 && lively.repeated < lively.pictures / 200, say(hz, lively));
    }
    for (const unsigned n : {2u, 3u, 4u}) {
        const Watched w = watch(59.94 * n, 0.2, n), lively = watch(59.94 * n, 1.5, n);
        check(w.worst < 1e-6 && w.repeated == 0 && w.own >= w.pictures / n - 1, say(59.94 * n, w));
        check(lively.repeated < lively.pictures / 200, say(59.94 * n, lively));  // (found one look late in some ticks)
    }
    // The loop twice round between two vblanks, then not at all: each picture still has a refresh of its own.
    interp::SeenAt seen;
    const uint64_t p = 7'000'000;
    check(seen(100 * p, p) == 100 * p && seen(100 * p, p) == 101 * p && seen(102 * p, p) == 102 * p && seen(102 * p + 9, p) == 103 * p && seen(120 * p, p) == 120 * p,
          "pictures queued for the display are seen one a vblank");
    // A machine that manages every second frame: the pictures move evenly over both ticks.
    for (const unsigned n : {0u, 2u}) {
        interp::BetweenClock half;
        const double tick = 1e9 / 60, refresh = n ? tick / 2 : 1e9 / 144;
        double next = 1e9, before = 0, worst = 0;
        int newest = -1;
        for (int i = 0; i < 1000; ++i) {
            const double look = 1e9 + i * refresh + 3e5;
            while (next <= look) half.frame(uint64_t(next), tick), next += 2 * tick, ++newest;
            const double shown = newest + half.phase(uint64_t(look), uint64_t(look + refresh), tick, n);
            if (i > 300) worst = std::max(worst, std::fabs(shown - before - refresh / (2 * tick)));
            before = shown;
        }
        check(worst < 0.02, "a machine that manages every second frame moves evenly");
    }
    // A game slower than its rate, and a stop: the newest frame's tick never lies long before it.
    interp::BetweenClock slow;
    const double tick = 1e9 / 60;
    uint64_t at = 1'000'000'000;
    for (int i = 0; i < 100; ++i) slow.frame(at += 21'000'000, tick);
    check(slow.phase(at, at, tick, 0) < 0.35, "a game at 48 frames a second: a new frame starts near the one before it");
    slow.frame(at += 900'000'000, tick);
    check(slow.phase(at, at, tick, 0) < 0.02, "after a stop the beat starts afresh");
    check(interp::whole_refreshes(240, 120) == 2 && interp::whole_refreshes(144, 100) == 0 && interp::whole_refreshes(143.98, 72) == 2 && interp::whole_refreshes(0, 60) == 0,
          "which rates are every few refreshes");
    uint64_t present = 50 * p + 6'900'000;  // on a vblank, nearly
    for (int i = 0; i < 200; ++i) present = interp::off_the_vblank(present + 2 * p + 1'000, 0, p);
    const uint64_t in = present % p;
    check(in > p / 8 && in < p * 3 / 8, "presents every second refresh settle well inside one");
}
// The steps a busy graphics card takes back and gives again (gpu_load.hpp).
void gpu_load() {
    using party::GpuLoad;
    using Change = GpuLoad::Change;
    // `n` seconds alike: the first change, and how many seconds it took.
    const auto run = [](GpuLoad& g, unsigned n, unsigned frames, double gpu_ms, bool between, unsigned* took = nullptr, double hz = 60) {
        for (unsigned i = 1; i <= n; ++i) {
            GpuLoad::Second s;
            s.frames = frames, s.gpu_ms = gpu_ms, s.field_hz = 60, s.picture_hz = hz, s.between = between && !g.off();
            if (const Change c = g.second(s); c != Change::none) {
                if (took) *took = i;
                return c;
            }
        }
        return Change::none;
    };
    {
        GpuLoad g;
        check(run(g, 600, 60, 15.0, true) == Change::none, "a GPU that keeps up loses nothing");
        check(run(g, 600, 40, 9.0, true) == Change::none, "a game slowed by the processor loses no picture");
        check(run(g, 600, 30, 20.0, true) == Change::none, "a scene that runs at 30 loses nothing on a GPU that manages 30");
        check(run(g, 600, 0, 0.0, true) == Change::none, "a second without a frame (a load, a pause) counts for nothing");
        check(run(g, 9, 35, 25.0, true) == Change::none, "a short slow stretch changes nothing");
        check(run(g, 60, 35, 25.0, false) == Change::none, "without pictures between there is nothing to give up");
    }
    {
        GpuLoad g;
        unsigned took = 0;
        check(run(g, 60, 35, 25.0, true, &took) == Change::drop && took == 10 && g.off(), "a card too slow for the game: no pictures between, after ten seconds");
        check(run(g, 600, 60, 10.0, true, nullptr, 120) == Change::none, "no taking back what would only just fit");
        check(run(g, 60, 60, 5.0, true, &took, 120) == Change::restore && took == 30 && !g.off(), "with room, they are back");
        run(g, 60, 35, 25.0, true);
        check(g.off() && run(g, 600, 60, 3.0, true) == Change::none, "given up again, they stay so: no switching to and fro");
        g.reset();
        check(!g.off(), "a setting chosen starts afresh");
    }
    {   // Unlimited: the card always at work, and no telling how many pictures it should make.
        GpuLoad g;
        const auto play = [&g](unsigned n, unsigned frames, double gpu_ms, unsigned pictures) {
            GpuLoad::Second s;
            s.frames = frames, s.gpu_ms = gpu_ms, s.picture_hz = 120, s.between = !g.off(), s.picture_ms = 5, s.pictures = pictures, s.unlimited = true;
            for (unsigned i = 1; i <= n; ++i)
                if (const Change c = g.second(s); c != Change::none) return c;
            return Change::none;
        };
        check(play(600, 60, 16.5, 90) == Change::none, "unlimited pictures on a card always at work are kept while the game is on time");
        check(play(600, 30, 33.0, 180) == Change::none, "nor given up in a scene that runs at 30, where a frame of 8 ms leaves room for them");
        check(play(60, 40, 24.0, 60) == Change::drop, "and given up when it is late");
    }
    {   // Pictures between by their cost: a frame of 8 ms and pictures of 4 ms on a 240 Hz display (20 ms for a tick of 16.7).
        GpuLoad g;
        double own = 8;
        const auto play = [&](unsigned n, unsigned* took = nullptr) {
            for (unsigned i = 1; i <= n; ++i) {
                GpuLoad::Second s;
                const double asked = 240.0 / g.share() / 60 - 1, fit = std::min(asked, (16.6 - own) / 4);
                s.frames = 60, s.picture_hz = 240, s.between = !g.off(), s.picture_ms = 4;
                s.gpu_ms = s.between ? own + fit * 4 : own, s.pictures = s.between ? unsigned(60 * (1 + fit)) : 60;
                if (const Change c = g.second(s); c != Change::none) {
                    if (took) *took = i;
                    return c;
                }
            }
            return Change::none;
        };
        unsigned took = 0;
        check(play(60, &took) == Change::fewer && took == GpuLoad::kRaggedSeconds && g.share() == 2, "pictures that come when they are done: every second refresh, evenly");
        check(play(600) == Change::none && !g.off(), "which fits, and stays");
        own = 1;
        check(play(60) == Change::none, "all of them are not tried where they wouldn't fit with room to spare");
        own = 0.3;
        check(play(60, &took) == Change::more && took == 30 && g.share() == 1, "with that room, all again");
        own = 8;
        check(play(60) == Change::fewer && g.share() == 2, "too much again");
        own = 0.3;
        check(play(600) == Change::none, "it stays so");
        own = 14;
        check(play(60) == Change::drop && g.off(), "a frame that leaves no room for any: none");
        g.reset();
        check(g.share() == 1, "a setting chosen starts afresh here too");
    }
}
// A phone that is hot or saves its battery, and what the overlay says holds the pictures back.
void ease_off_and_limits() {
    namespace phone = party::phone;
    check(!phone::hot_after(false, 2) && phone::hot_after(false, 3) && phone::hot_after(true, 2) && !phone::hot_after(true, 1),
          "hot from severe on, cool again from light down");
    check(phone::fewer_pictures(false, true, 90, 60) && phone::fewer_pictures(true, false, 120, 60) && phone::fewer_pictures(true, false, 0, 60) &&
              !phone::fewer_pictures(true, false, 90, 60) && !phone::fewer_pictures(false, false, 120, 60),
          "pictures between are left out in a battery mode, and on a hot phone unless they are few");
    using party::Limit, party::what_limits;
    check(what_limits(60, 60, 16, 5, 5) == Limit::none && what_limits(0, 60, 16, 5, 5) == Limit::none, "at the game's rate nothing holds it back");
    check(what_limits(40, 60, 24, 5, 5) == Limit::graphics, "a card at work all the second is the limit");
    check(what_limits(40, 60, 5, 24, 5) == Limit::processor && what_limits(40, 60, 5, 5, 24) == Limit::processor, "or either of the processor's threads");
    check(what_limits(30, 60, 10, 10, 10) == Limit::none, "a scene that runs at half the rate has no limit");
}
}  // namespace

// Nothing moved since the frame before (a paused scene): no pictures between, the frame is shown
// again; one thing moving, or the camera, and they are drawn.
void still_frames() {
    const auto pair_of = [](float x0, float x1, float eye0, float eye1) {
        gx::Frame prev, cur;
        add_view(prev), add_view(cur);
        prev.views[0].m[3] = -eye0, cur.views[0].m[3] = -eye1;
        add_model(prev, 0, 0), add_model(cur, 0, 0);
        add_model(prev, 0, x0), add_model(cur, 0, x1);
        interp::Blender b;
        const bool paired = b.pair(prev, cur);
        return std::pair<bool, bool>(paired, b.counts().still);
    };
    const auto still = pair_of(1, 1, 0, 0);
    check(!still.first && still.second, "still: a frame where nothing moved has no pictures between");
    const auto one = pair_of(1, 1.2f, 0, 0);
    check(one.first && !one.second, "still: one thing moving is blended");
    const auto camera = pair_of(1, 1, 0, 0.5f);
    check(camera.first && !camera.second, "still: the camera moving is blended");
}

int main() {
    even_pictures();
    gpu_load();
    ease_off_and_limits();
    widened_interpolation();
    independent_views();
    texture_materials();
    recorded_shape();
    perspective_overlay();
    changed_texgen();
    skipped_frames();
    projection_cuts();
    blend_maths();
    items_by_order();
    callback_handoff();
    spinning_wheel();
    still_frames();
    std::printf("interp_test: %d failures\n", failures);
    return failures ? 1 : 0;
}
