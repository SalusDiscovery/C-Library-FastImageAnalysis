#include "fia/tools/morphology.hpp"

#include "fia/tools/filter.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fia {
namespace tools {

namespace {

struct Offset {
    int dx;
    int dy;
};

std::vector<Offset> buildStructElem(int radius, StructElemShape shape) {
    std::vector<Offset> out;
    if (radius <= 0) {
        out.push_back({0, 0});
        return out;
    }
    const int r2 = radius * radius;
    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            bool keep = false;
            switch (shape) {
                case StructElemShape::Box:
                    keep = true;
                    break;
                case StructElemShape::Cross:
                    keep = (dx == 0 || dy == 0);
                    break;
                case StructElemShape::Disk:
                default:
                    keep = (dx * dx + dy * dy <= r2);
                    break;
            }
            if (keep) out.push_back({dx, dy});
        }
    }
    return out;
}

// Fast 1D squared Euclidean distance transform (Felzenszwalb & Huttenlocher, 2012).
void dt1d(const float* f, float* d, int n,
          std::vector<int>& v, std::vector<float>& z) {
    if (n <= 0) return;
    const float kInf = 1e20f;
    int k = 0;
    v[0] = 0;
    z[0] = -kInf;
    z[1] = kInf;
    for (int q = 1; q < n; ++q) {
        float s = 0.0f;
        while (true) {
            const int r = v[k];
            const float fq = f[q];
            const float fr = f[r];
            s = ((fq + static_cast<float>(q * q)) - (fr + static_cast<float>(r * r))) /
                static_cast<float>(2 * (q - r));
            if (s <= z[k] && k > 0) {
                --k;
            } else {
                break;
            }
        }
        ++k;
        v[k] = q;
        z[k] = s;
        z[k + 1] = kInf;
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[k + 1] < static_cast<float>(q)) ++k;
        const float dx = static_cast<float>(q - v[k]);
        d[q] = dx * dx + f[v[k]];
    }
}

} // namespace

MaskU8 thresholdMask(const ImageF32& img, float thresh, bool invert) {
    if (img.empty()) return {};
    MaskU8 out(img.width, img.height, 0);
    const size_t n = img.size();
    for (size_t i = 0; i < n; ++i) {
        const bool fg = invert ? (img.data[i] <= thresh) : (img.data[i] >= thresh);
        out.data[i] = fg ? 1 : 0;
    }
    return out;
}

MaskU8 thresholdBandMask(const ImageF32& img, float lo, float hi, bool invert) {
    if (img.empty()) return {};
    if (lo > hi) std::swap(lo, hi);
    MaskU8 out(img.width, img.height, 0);
    const size_t n = img.size();
    for (size_t i = 0; i < n; ++i) {
        const float v = img.data[i];
        const bool in_band = (v >= lo && v <= hi);
        out.data[i] = (invert ? !in_band : in_band) ? 1 : 0;
    }
    return out;
}

MaskU8 thresholdOtsuMask(const ImageF32& img,
                         bool invert,
                         float min_val,
                         float max_val,
                         int bins) {
    if (img.empty()) return {};
    const float t = computeOtsuThreshold(img, min_val, max_val, bins);
    return thresholdMask(img, t, invert);
}

MaskU8 adaptiveThresholdMask(const ImageF32& img,
                             int window_radius,
                             float offset,
                             bool gaussian,
                             bool invert) {
    if (img.empty()) return {};
    const int r = std::max(1, window_radius);
    ImageF32 local_bg = gaussian
        ? fastGaussianBlur2D(img, static_cast<float>(r) * 0.5f)
        : boxFilter(img, 2 * r + 1, 2 * r + 1);

    MaskU8 out(img.width, img.height, 0);
    const size_t n = img.size();
    for (size_t i = 0; i < n; ++i) {
        const float thresh = local_bg.data[i] + offset;
        const bool fg = invert ? (img.data[i] <= thresh) : (img.data[i] >= thresh);
        out.data[i] = fg ? 1 : 0;
    }
    return out;
}

MaskU8 hysteresisThresholdMask(const ImageF32& img,
                               float low_thresh,
                               float high_thresh,
                               bool eight_connected) {
    if (img.empty()) return {};
    if (low_thresh > high_thresh) std::swap(low_thresh, high_thresh);
    const int w = img.width;
    const int h = img.height;
    MaskU8 out(w, h, 0);
    std::queue<int> q;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int idx = y * w + x;
            if (img.data[static_cast<size_t>(idx)] >= high_thresh) {
                out.data[static_cast<size_t>(idx)] = 1;
                q.push(idx);
            }
        }
    }
    static const int dx4[4] = {-1, 1, 0, 0};
    static const int dy4[4] = {0, 0, -1, 1};
    static const int dx8[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
    static const int dy8[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
    const int n_nbr = eight_connected ? 8 : 4;
    const int* dx = eight_connected ? dx8 : dx4;
    const int* dy = eight_connected ? dy8 : dy4;

    while (!q.empty()) {
        const int idx = q.front();
        q.pop();
        const int cx = idx % w;
        const int cy = idx / w;
        for (int k = 0; k < n_nbr; ++k) {
            const int nx = cx + dx[k];
            const int ny = cy + dy[k];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            const int nidx = ny * w + nx;
            if (!out.data[static_cast<size_t>(nidx)] &&
                img.data[static_cast<size_t>(nidx)] >= low_thresh) {
                out.data[static_cast<size_t>(nidx)] = 1;
                q.push(nidx);
            }
        }
    }
    return out;
}

MaskU8 erodeMask(const MaskU8& mask, int radius, StructElemShape shape) {
    if (mask.empty() || radius <= 0) return mask;
    const int w = mask.width;
    const int h = mask.height;

    // Exact fast O(W*H) Euclidean distance transform path for large Disk kernels!
    if (shape == StructElemShape::Disk && radius >= 3) {
        // Erode: pixel survives iff distance to background (including outside border) > radius.
        // Wait: standard border-zero convention treats out-of-bounds as 0 (background).
        // Compute DT on a 1-px zero-padded mask so borders are treated consistently as background.
        MaskU8 padded(w + 2, h + 2, 0);
        for (int y = 0; y < h; ++y) {
            std::copy_n(mask.row(y), w, padded.row(y + 1) + 1);
        }
        ImageF32 dt = distanceTransformMask(padded);
        MaskU8 out(w, h, 0);
        const float r_thresh = static_cast<float>(radius) + 1e-4f;
        for (int y = 0; y < h; ++y) {
            const float* drow = dt.row(y + 1) + 1;
            uint8_t* orow = out.row(y);
            for (int x = 0; x < w; ++x) {
                orow[x] = (drow[x] > r_thresh) ? 1 : 0;
            }
        }
        return out;
    }

    const auto se = buildStructElem(radius, shape);
    MaskU8 out(w, h, 0);
    for (int y = 0; y < h; ++y) {
        uint8_t* orow = out.row(y);
        for (int x = 0; x < w; ++x) {
            if (!mask.at(x, y)) continue;
            uint8_t ok = 1;
            for (const auto& o : se) {
                const int nx = x + o.dx;
                const int ny = y + o.dy;
                if (nx < 0 || nx >= w || ny < 0 || ny >= h || !mask.at(nx, ny)) {
                    ok = 0;
                    break;
                }
            }
            orow[x] = ok;
        }
    }
    return out;
}

MaskU8 dilateMask(const MaskU8& mask, int radius, StructElemShape shape) {
    if (mask.empty() || radius <= 0) return mask;
    const int w = mask.width;
    const int h = mask.height;

    // Fast O(W*H) Euclidean DT path for large Disk kernels!
    if (shape == StructElemShape::Disk && radius >= 3) {
        MaskU8 inv = maskNot(mask);
        ImageF32 dt = distanceTransformMask(inv);
        MaskU8 out(w, h, 0);
        const float r_thresh = static_cast<float>(radius) + 1e-4f;
        for (size_t i = 0; i < out.size(); ++i) {
            out.data[i] = (dt.data[i] <= r_thresh) ? 1 : 0;
        }
        return out;
    }

    const auto se = buildStructElem(radius, shape);
    MaskU8 out(w, h, 0);
    for (int y = 0; y < h; ++y) {
        uint8_t* orow = out.row(y);
        for (int x = 0; x < w; ++x) {
            if (mask.at(x, y)) {
                orow[x] = 1;
                continue;
            }
            uint8_t hit = 0;
            for (const auto& o : se) {
                const int nx = x + o.dx;
                const int ny = y + o.dy;
                if (nx >= 0 && nx < w && ny >= 0 && ny < h && mask.at(nx, ny)) {
                    hit = 1;
                    break;
                }
            }
            orow[x] = hit;
        }
    }
    return out;
}

MaskU8 morphOpenMask(const MaskU8& mask, int radius, StructElemShape shape) {
    return dilateMask(erodeMask(mask, radius, shape), radius, shape);
}

MaskU8 morphCloseMask(const MaskU8& mask, int radius, StructElemShape shape) {
    return erodeMask(dilateMask(mask, radius, shape), radius, shape);
}

MaskU8 morphGradientMask(const MaskU8& mask, int radius, StructElemShape shape) {
    if (mask.empty()) return {};
    MaskU8 d = dilateMask(mask, radius, shape);
    MaskU8 e = erodeMask(mask, radius, shape);
    MaskU8 out(mask.width, mask.height, 0);
    for (size_t i = 0; i < out.size(); ++i) {
        out.data[i] = (d.data[i] && !e.data[i]) ? 1 : 0;
    }
    return out;
}

MaskU8 topHatMask(const MaskU8& mask, int radius, StructElemShape shape) {
    if (mask.empty()) return {};
    MaskU8 op = morphOpenMask(mask, radius, shape);
    MaskU8 out(mask.width, mask.height, 0);
    for (size_t i = 0; i < out.size(); ++i) {
        out.data[i] = (mask.data[i] && !op.data[i]) ? 1 : 0;
    }
    return out;
}

MaskU8 blackHatMask(const MaskU8& mask, int radius, StructElemShape shape) {
    if (mask.empty()) return {};
    MaskU8 cl = morphCloseMask(mask, radius, shape);
    MaskU8 out(mask.width, mask.height, 0);
    for (size_t i = 0; i < out.size(); ++i) {
        out.data[i] = (cl.data[i] && !mask.data[i]) ? 1 : 0;
    }
    return out;
}

MaskU8 fillHolesMask(const MaskU8& mask) {
    if (mask.empty()) return {};
    const int w = mask.width;
    const int h = mask.height;
    std::vector<uint8_t> exterior(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
    std::queue<int> q;

    auto seedBorder = [&](int x, int y) {
        const int idx = y * w + x;
        if (!mask.data[static_cast<size_t>(idx)] && !exterior[static_cast<size_t>(idx)]) {
            exterior[static_cast<size_t>(idx)] = 1;
            q.push(idx);
        }
    };

    for (int x = 0; x < w; ++x) {
        seedBorder(x, 0);
        seedBorder(x, h - 1);
    }
    for (int y = 0; y < h; ++y) {
        seedBorder(0, y);
        seedBorder(w - 1, y);
    }

    static const int dx4[4] = {-1, 1, 0, 0};
    static const int dy4[4] = {0, 0, -1, 1};
    while (!q.empty()) {
        const int idx = q.front();
        q.pop();
        const int cx = idx % w;
        const int cy = idx / w;
        for (int k = 0; k < 4; ++k) {
            const int nx = cx + dx4[k];
            const int ny = cy + dy4[k];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            const int nidx = ny * w + nx;
            if (!mask.data[static_cast<size_t>(nidx)] && !exterior[static_cast<size_t>(nidx)]) {
                exterior[static_cast<size_t>(nidx)] = 1;
                q.push(nidx);
            }
        }
    }

    MaskU8 out(w, h, 0);
    for (size_t i = 0; i < out.size(); ++i) {
        out.data[i] = exterior[i] ? 0 : 1;
    }
    return out;
}

MaskU8 clearBorderMask(const MaskU8& mask, bool eight_connected) {
    if (mask.empty()) return {};
    const int w = mask.width;
    const int h = mask.height;
    MaskU8 out = mask;
    std::queue<int> q;

    auto seedBorder = [&](int x, int y) {
        const int idx = y * w + x;
        if (out.data[static_cast<size_t>(idx)]) {
            out.data[static_cast<size_t>(idx)] = 0;
            q.push(idx);
        }
    };

    for (int x = 0; x < w; ++x) {
        seedBorder(x, 0);
        seedBorder(x, h - 1);
    }
    for (int y = 0; y < h; ++y) {
        seedBorder(0, y);
        seedBorder(w - 1, y);
    }

    static const int dx4[4] = {-1, 1, 0, 0};
    static const int dy4[4] = {0, 0, -1, 1};
    static const int dx8[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
    static const int dy8[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
    const int n_nbr = eight_connected ? 8 : 4;
    const int* dx = eight_connected ? dx8 : dx4;
    const int* dy = eight_connected ? dy8 : dy4;

    while (!q.empty()) {
        const int idx = q.front();
        q.pop();
        const int cx = idx % w;
        const int cy = idx / w;
        for (int k = 0; k < n_nbr; ++k) {
            const int nx = cx + dx[k];
            const int ny = cy + dy[k];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            const int nidx = ny * w + nx;
            if (out.data[static_cast<size_t>(nidx)]) {
                out.data[static_cast<size_t>(nidx)] = 0;
                q.push(nidx);
            }
        }
    }
    return out;
}

MaskU8 removeSmallObjectsMask(const MaskU8& mask, int min_area, bool eight_connected) {
    if (mask.empty() || min_area <= 1) return mask;
    LabelImageI32 lbl = labelConnectedComponents(mask, eight_connected, min_area);
    return labelsToMask(lbl, 0);
}

MaskU8 removeSmallHolesMask(const MaskU8& mask, int max_hole_area) {
    if (mask.empty() || max_hole_area <= 0) return mask;
    MaskU8 filled = fillHolesMask(mask);
    // Interior holes are pixels that are 1 in `filled` and 0 in `mask`.
    MaskU8 holes(mask.width, mask.height, 0);
    for (size_t i = 0; i < mask.size(); ++i) {
        holes.data[i] = (filled.data[i] && !mask.data[i]) ? 1 : 0;
    }
    // Keep only LARGE holes (area > max_hole_area); fill all small holes.
    LabelImageI32 hole_lbl = labelConnectedComponents(holes, false, max_hole_area + 1);
    MaskU8 out = filled;
    for (size_t i = 0; i < out.size(); ++i) {
        if (hole_lbl.data[i] > 0) out.data[i] = 0;
    }
    return out;
}

MaskU8 maskAnd(const MaskU8& a, const MaskU8& b) {
    if (a.empty() || b.empty() || a.width != b.width || a.height != b.height) return {};
    MaskU8 out(a.width, a.height, 0);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = (a.data[i] && b.data[i]) ? 1 : 0;
    return out;
}

MaskU8 maskOr(const MaskU8& a, const MaskU8& b) {
    if (a.empty() || b.empty() || a.width != b.width || a.height != b.height) return {};
    MaskU8 out(a.width, a.height, 0);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = (a.data[i] || b.data[i]) ? 1 : 0;
    return out;
}

MaskU8 maskXor(const MaskU8& a, const MaskU8& b) {
    if (a.empty() || b.empty() || a.width != b.width || a.height != b.height) return {};
    MaskU8 out(a.width, a.height, 0);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = ((a.data[i] != 0) != (b.data[i] != 0)) ? 1 : 0;
    return out;
}

MaskU8 maskNot(const MaskU8& mask) {
    if (mask.empty()) return {};
    MaskU8 out(mask.width, mask.height, 0);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = mask.data[i] ? 0 : 1;
    return out;
}

ImageF32 distanceTransformMask(const MaskU8& mask) {
    if (mask.empty()) return {};
    const int w = mask.width;
    const int h = mask.height;
    const float kInf = 1e18f;
    ImageF32 tmp(w, h, kInf);
    ImageF32 out(w, h, 0.0f);

    const int max_dim = std::max(w, h);
    std::vector<float> f(static_cast<size_t>(max_dim), 0.0f);
    std::vector<float> d(static_cast<size_t>(max_dim), 0.0f);
    std::vector<int> v(static_cast<size_t>(max_dim), 0);
    std::vector<float> z(static_cast<size_t>(max_dim + 1), 0.0f);

    // Check if there is at least one background pixel; if all foreground, return 0? No, large finite or max dist.
    bool has_bg = false;
    for (size_t i = 0; i < mask.size(); ++i) {
        if (!mask.data[i]) {
            has_bg = true;
            break;
        }
    }
    if (!has_bg) {
        return ImageF32(w, h, static_cast<float>(std::max(w, h)));
    }

    // Pass 1: columns
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) {
            f[static_cast<size_t>(y)] = mask.at(x, y) ? kInf : 0.0f;
        }
        dt1d(f.data(), d.data(), h, v, z);
        for (int y = 0; y < h; ++y) {
            tmp.at(x, y) = d[static_cast<size_t>(y)];
        }
    }

    // Pass 2: rows
    for (int y = 0; y < h; ++y) {
        const float* trow = tmp.row(y);
        for (int x = 0; x < w; ++x) f[static_cast<size_t>(x)] = trow[x];
        dt1d(f.data(), d.data(), w, v, z);
        float* orow = out.row(y);
        for (int x = 0; x < w; ++x) {
            orow[x] = (d[static_cast<size_t>(x)] > 0.0f) ? std::sqrt(d[static_cast<size_t>(x)]) : 0.0f;
        }
    }
    return out;
}

LabelImageI32 watershedSeededLabels(const MaskU8& mask,
                                    const LabelImageI32& seeds,
                                    const ImageF32* elevation,
                                    bool invert_elevation,
                                    bool eight_connected) {
    if (mask.empty() || seeds.empty() || mask.width != seeds.width || mask.height != seeds.height) {
        return {};
    }
    const int w = mask.width;
    const int h = mask.height;
    LabelImageI32 out(w, h, 0);

    struct Node {
        float prio;
        int order;
        int idx;
        bool operator>(const Node& o) const {
            if (prio != o.prio) return prio > o.prio;
            return order > o.order;
        }
    };

    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> pq;
    int push_seq = 0;
    int max_lbl = 0;

    auto getPrio = [&](int idx) -> float {
        if (!elevation || elevation->empty()) return 0.0f;
        const float val = elevation->data[static_cast<size_t>(idx)];
        return invert_elevation ? -val : val;
    };

    for (int i = 0; i < w * h; ++i) {
        const int32_t s = seeds.data[static_cast<size_t>(i)];
        if (s > 0 && mask.data[static_cast<size_t>(i)]) {
            out.data[static_cast<size_t>(i)] = s;
            if (s > max_lbl) max_lbl = s;
            pq.push({getPrio(i), push_seq++, i});
        }
    }

    static const int dx4[4] = {-1, 1, 0, 0};
    static const int dy4[4] = {0, 0, -1, 1};
    static const int dx8[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
    static const int dy8[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
    const int n_nbr = eight_connected ? 8 : 4;
    const int* dx = eight_connected ? dx8 : dx4;
    const int* dy = eight_connected ? dy8 : dy4;

    while (!pq.empty()) {
        const Node cur = pq.top();
        pq.pop();
        const int cx = cur.idx % w;
        const int cy = cur.idx / w;
        const int32_t lbl = out.data[static_cast<size_t>(cur.idx)];
        for (int k = 0; k < n_nbr; ++k) {
            const int nx = cx + dx[k];
            const int ny = cy + dy[k];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            const int nidx = ny * w + nx;
            if (!mask.data[static_cast<size_t>(nidx)]) continue;
            if (out.data[static_cast<size_t>(nidx)] != 0) continue;
            out.data[static_cast<size_t>(nidx)] = lbl;
            pq.push({getPrio(nidx), push_seq++, nidx});
        }
    }

    out.num_labels = max_lbl;
    return out;
}

LabelImageI32 watershedDistanceLabels(const MaskU8& mask,
                                      int min_peak_distance,
                                      float min_peak_height,
                                      bool eight_connected) {
    if (mask.empty()) return {};
    ImageF32 dt = distanceTransformMask(mask);
    ImageF32 dt_smooth = gaussianBlur2D(dt, 1.0f);
    const auto peaks = findLocalMaxima2D(dt_smooth, std::max(1, min_peak_distance), min_peak_height, 0);

    LabelImageI32 seeds(mask.width, mask.height, 0);
    int next_id = 1;
    for (const auto& p : peaks) {
        if (mask.at(p.x, p.y)) {
            seeds.at(p.x, p.y) = next_id++;
        }
    }
    if (next_id == 1) {
        return labelConnectedComponents(mask, eight_connected, 1);
    }
    seeds.num_labels = next_id - 1;
    return watershedSeededLabels(mask, seeds, &dt, true, eight_connected);
}

LabelImageI32 labelConnectedComponents(const MaskU8& mask, bool eight_connected, int min_area) {
    if (mask.empty()) return {};
    const int w = mask.width;
    const int h = mask.height;
    LabelImageI32 out(w, h, 0);
    std::vector<uint8_t> visited(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
    std::vector<int> queue_buf;
    queue_buf.reserve(256);

    static const int dx4[4] = {-1, 1, 0, 0};
    static const int dy4[4] = {0, 0, -1, 1};
    static const int dx8[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
    static const int dy8[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
    const int n_nbr = eight_connected ? 8 : 4;
    const int* dx = eight_connected ? dx8 : dx4;
    const int* dy = eight_connected ? dy8 : dy4;

    int next_label = 1;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int start = y * w + x;
            if (!mask.data[static_cast<size_t>(start)] || visited[static_cast<size_t>(start)]) continue;

            queue_buf.clear();
            queue_buf.push_back(start);
            visited[static_cast<size_t>(start)] = 1;
            size_t head = 0;
            while (head < queue_buf.size()) {
                const int idx = queue_buf[head++];
                const int cx = idx % w;
                const int cy = idx / w;
                for (int k = 0; k < n_nbr; ++k) {
                    const int nx = cx + dx[k];
                    const int ny = cy + dy[k];
                    if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
                    const int nidx = ny * w + nx;
                    if (mask.data[static_cast<size_t>(nidx)] && !visited[static_cast<size_t>(nidx)]) {
                        visited[static_cast<size_t>(nidx)] = 1;
                        queue_buf.push_back(nidx);
                    }
                }
            }
            if (static_cast<int>(queue_buf.size()) >= std::max(1, min_area)) {
                for (int idx : queue_buf) {
                    out.data[static_cast<size_t>(idx)] = next_label;
                }
                ++next_label;
            }
        }
    }
    out.num_labels = next_label - 1;
    return out;
}

LabelImageI32 filterLabels(const LabelImageI32& labels,
                           const std::vector<int>& keep_ids,
                           bool relabel) {
    if (labels.empty()) return {};
    std::unordered_set<int32_t> keep(keep_ids.begin(), keep_ids.end());
    LabelImageI32 out(labels.width, labels.height, 0);
    int max_lbl = 0;
    for (size_t i = 0; i < labels.size(); ++i) {
        const int32_t v = labels.data[i];
        if (v > 0 && keep.count(v)) {
            out.data[i] = v;
            if (v > max_lbl) max_lbl = v;
        }
    }
    out.num_labels = max_lbl;
    return relabel ? relabelSequential(out) : out;
}

LabelImageI32 relabelSequential(const LabelImageI32& labels) {
    if (labels.empty()) return {};
    std::unordered_map<int32_t, int32_t> lut;
    LabelImageI32 out(labels.width, labels.height, 0);
    int32_t next_id = 1;
    for (size_t i = 0; i < labels.size(); ++i) {
        const int32_t v = labels.data[i];
        if (v <= 0) continue;
        auto it = lut.find(v);
        if (it == lut.end()) {
            lut[v] = next_id;
            out.data[i] = next_id;
            ++next_id;
        } else {
            out.data[i] = it->second;
        }
    }
    out.num_labels = next_id - 1;
    return out;
}

LabelImageI32 dilateLabels(const LabelImageI32& labels,
                           int radius,
                           const MaskU8* restrict_mask) {
    if (labels.empty() || radius <= 0) return labels;
    const int w = labels.width;
    const int h = labels.height;
    LabelImageI32 out = labels;

    struct Node {
        int dist2;
        int sx;
        int sy;
        int idx;
        int32_t lbl;
        bool operator>(const Node& o) const { return dist2 > o.dist2; }
    };

    const int max_r2 = radius * radius;
    std::vector<int> best_d2(static_cast<size_t>(w) * static_cast<size_t>(h), max_r2 + 1);
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> pq;

    static const int dx8[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
    static const int dy8[8] = {-1, -1, -1, 0, 0, 1, 1, 1};

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int idx = y * w + x;
            const int32_t lbl = labels.data[static_cast<size_t>(idx)];
            if (lbl <= 0) continue;
            best_d2[static_cast<size_t>(idx)] = 0;
            // Only boundary pixels need to seed the priority queue
            bool on_border = false;
            for (int k = 0; k < 8; ++k) {
                const int nx = x + dx8[k];
                const int ny = y + dy8[k];
                if (nx >= 0 && nx < w && ny >= 0 && ny < h && labels.at(nx, ny) == 0) {
                    on_border = true;
                    break;
                }
            }
            if (on_border) pq.push({0, x, y, idx, lbl});
        }
    }

    while (!pq.empty()) {
        const Node cur = pq.top();
        pq.pop();
        if (cur.dist2 > best_d2[static_cast<size_t>(cur.idx)]) continue;
        const int cx = cur.idx % w;
        const int cy = cur.idx / w;
        for (int k = 0; k < 8; ++k) {
            const int nx = cx + dx8[k];
            const int ny = cy + dy8[k];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            const int nidx = ny * w + nx;
            if (labels.data[static_cast<size_t>(nidx)] > 0) continue;
            if (restrict_mask && !restrict_mask->empty() &&
                restrict_mask->width == w && restrict_mask->height == h &&
                !restrict_mask->data[static_cast<size_t>(nidx)]) {
                continue;
            }
            const int d2 = (nx - cur.sx) * (nx - cur.sx) + (ny - cur.sy) * (ny - cur.sy);
            if (d2 <= max_r2 && d2 < best_d2[static_cast<size_t>(nidx)]) {
                best_d2[static_cast<size_t>(nidx)] = d2;
                out.data[static_cast<size_t>(nidx)] = cur.lbl;
                pq.push({d2, cur.sx, cur.sy, nidx, cur.lbl});
            }
        }
    }
    return out;
}

MaskU8 labelsToMask(const LabelImageI32& labels, int label_id) {
    if (labels.empty()) return {};
    MaskU8 out(labels.width, labels.height, 0);
    if (label_id <= 0) {
        for (size_t i = 0; i < out.size(); ++i) out.data[i] = (labels.data[i] > 0) ? 1 : 0;
    } else {
        for (size_t i = 0; i < out.size(); ++i) out.data[i] = (labels.data[i] == label_id) ? 1 : 0;
    }
    return out;
}

} // namespace tools
} // namespace fia
