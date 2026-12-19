#include "fia/tools/roi.hpp"
#include "fia/tools/param_checks_autogen.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <utility>
#include <vector>

#ifndef __EMSCRIPTEN__
#include <thread>
#endif

namespace fia {
namespace tools {

namespace {

constexpr float kPi = 3.14159265358979323846f;

void drawLineOnLabel(int32_t* data, int w, int h, int x0, int y0, int x1, int y1, int32_t val) {
    int dx = std::abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -std::abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    while (true) {
        if (x0 >= 0 && x0 < w && y0 >= 0 && y0 < h) {
            data[static_cast<size_t>(y0) * w + x0] = val;
        }
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void rasterizeRoiIntoLabels(const Roi& roi, int32_t* data, int w, int h, int32_t val) {
    if (w <= 0 || h <= 0) return;

    switch (roi.kind) {
        case RoiKind::Point: {
            const int px = static_cast<int>(std::lround(roi.x));
            const int py = static_cast<int>(std::lround(roi.y));
            if (px >= 0 && px < w && py >= 0 && py < h) {
                data[static_cast<size_t>(py) * w + px] = val;
            }
            break;
        }
        case RoiKind::Line: {
            if (roi.points.size() >= 2) {
                drawLineOnLabel(data, w, h,
                                static_cast<int>(std::lround(roi.points[0].x)),
                                static_cast<int>(std::lround(roi.points[0].y)),
                                static_cast<int>(std::lround(roi.points[1].x)),
                                static_cast<int>(std::lround(roi.points[1].y)), val);
            }
            break;
        }
        case RoiKind::Polyline: {
            for (size_t i = 1; i < roi.points.size(); ++i) {
                drawLineOnLabel(data, w, h,
                                static_cast<int>(std::lround(roi.points[i - 1].x)),
                                static_cast<int>(std::lround(roi.points[i - 1].y)),
                                static_cast<int>(std::lround(roi.points[i].x)),
                                static_cast<int>(std::lround(roi.points[i].y)), val);
            }
            break;
        }
        case RoiKind::Rect: {
            const int x0 = std::max(0, static_cast<int>(std::floor(roi.x)));
            const int y0 = std::max(0, static_cast<int>(std::floor(roi.y)));
            const int x1 = std::min(w, static_cast<int>(std::ceil(roi.x + roi.width)));
            const int y1 = std::min(h, static_cast<int>(std::ceil(roi.y + roi.height)));
            for (int y = y0; y < y1; ++y) {
                int32_t* row = data + static_cast<size_t>(y) * w;
                for (int x = x0; x < x1; ++x) row[x] = val;
            }
            break;
        }
        case RoiKind::Circle: {
            const float r = std::max(0.0f, roi.rx);
            const float r2 = r * r;
            const int x0 = std::max(0, static_cast<int>(std::floor(roi.x - r)));
            const int y0 = std::max(0, static_cast<int>(std::floor(roi.y - r)));
            const int x1 = std::min(w - 1, static_cast<int>(std::ceil(roi.x + r)));
            const int y1 = std::min(h - 1, static_cast<int>(std::ceil(roi.y + r)));
            for (int y = y0; y <= y1; ++y) {
                const float dy = static_cast<float>(y) - roi.y;
                int32_t* row = data + static_cast<size_t>(y) * w;
                for (int x = x0; x <= x1; ++x) {
                    const float dx = static_cast<float>(x) - roi.x;
                    if (dx * dx + dy * dy <= r2) row[x] = val;
                }
            }
            break;
        }
        case RoiKind::Ellipse: {
            const float a = std::max(1e-4f, roi.rx);
            const float b = std::max(1e-4f, roi.ry > 0.0f ? roi.ry : roi.rx);
            const float rad = roi.angle_deg * (kPi / 180.0f);
            const float ca = std::cos(rad);
            const float sa = std::sin(rad);
            const float bound = std::max(a, b);
            const int x0 = std::max(0, static_cast<int>(std::floor(roi.x - bound)));
            const int y0 = std::max(0, static_cast<int>(std::floor(roi.y - bound)));
            const int x1 = std::min(w - 1, static_cast<int>(std::ceil(roi.x + bound)));
            const int y1 = std::min(h - 1, static_cast<int>(std::ceil(roi.y + bound)));
            const float inv_a2 = 1.0f / (a * a);
            const float inv_b2 = 1.0f / (b * b);
            for (int y = y0; y <= y1; ++y) {
                const float dy = static_cast<float>(y) - roi.y;
                int32_t* row = data + static_cast<size_t>(y) * w;
                for (int x = x0; x <= x1; ++x) {
                    const float dx = static_cast<float>(x) - roi.x;
                    const float u = dx * ca + dy * sa;
                    const float v = -dx * sa + dy * ca;
                    if (u * u * inv_a2 + v * v * inv_b2 <= 1.0f) row[x] = val;
                }
            }
            break;
        }
        case RoiKind::Polygon: {
            const size_t n = roi.points.size();
            if (n < 3) break;
            float min_y = roi.points[0].y;
            float max_y = roi.points[0].y;
            for (const auto& p : roi.points) {
                if (p.y < min_y) min_y = p.y;
                if (p.y > max_y) max_y = p.y;
            }
            const int y0 = std::max(0, static_cast<int>(std::floor(min_y)));
            const int y1 = std::min(h - 1, static_cast<int>(std::ceil(max_y)));
            std::vector<float> nodes;
            nodes.reserve(n);
            for (int y = y0; y <= y1; ++y) {
                const float yf = static_cast<float>(y) + 0.0001f; // slight tie-break avoids vertex double-count
                nodes.clear();
                for (size_t i = 0, j = n - 1; i < n; j = i++) {
                    const float yi = roi.points[i].y;
                    const float yj = roi.points[j].y;
                    if ((yi < yf && yj >= yf) || (yj < yf && yi >= yf)) {
                        const float xi = roi.points[i].x;
                        const float xj = roi.points[j].x;
                        nodes.push_back(xi + (yf - yi) / (yj - yi) * (xj - xi));
                    }
                }
                std::sort(nodes.begin(), nodes.end());
                int32_t* row = data + static_cast<size_t>(y) * w;
                for (size_t k = 0; k + 1 < nodes.size(); k += 2) {
                    const int xs = std::max(0, static_cast<int>(std::ceil(nodes[k] - 0.5f)));
                    const int xe = std::min(w - 1, static_cast<int>(std::floor(nodes[k + 1] + 0.5f)));
                    for (int x = xs; x <= xe; ++x) row[x] = val;
                }
            }
            break;
        }
    }
}

float quantileSorted(const std::vector<float>& sorted, float q) {
    if (sorted.empty()) return 0.0f;
    if (sorted.size() == 1) return sorted[0];
    const float pos = std::clamp(q, 0.0f, 1.0f) * static_cast<float>(sorted.size() - 1);
    const size_t lo = static_cast<size_t>(std::floor(pos));
    const size_t hi = std::min(sorted.size() - 1, lo + 1);
    const float frac = pos - static_cast<float>(lo);
    return sorted[lo] * (1.0f - frac) + sorted[hi] * frac;
}

// Andrew's monotone-chain 2D convex hull area on integer pixel coordinates.
double convexHullArea(std::vector<std::pair<int, int>>& pts) {
    if (pts.size() < 3) return static_cast<double>(pts.size());
    std::sort(pts.begin(), pts.end());
    pts.erase(std::unique(pts.begin(), pts.end()), pts.end());
    if (pts.size() < 3) return static_cast<double>(pts.size());

    auto cross = [](const std::pair<int, int>& O,
                    const std::pair<int, int>& A,
                    const std::pair<int, int>& B) -> long long {
        return static_cast<long long>(A.first - O.first) * static_cast<long long>(B.second - O.second) -
               static_cast<long long>(A.second - O.second) * static_cast<long long>(B.first - O.first);
    };

    std::vector<std::pair<int, int>> hull(2 * pts.size());
    size_t k = 0;
    for (size_t i = 0; i < pts.size(); ++i) {
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], pts[i]) <= 0) --k;
        hull[k++] = pts[i];
    }
    const size_t t = k + 1;
    for (size_t i = pts.size() - 1; i > 0; --i) {
        while (k >= t && cross(hull[k - 2], hull[k - 1], pts[i - 1]) <= 0) --k;
        hull[k++] = pts[i - 1];
    }
    hull.resize(k - 1);
    if (hull.size() < 3) return static_cast<double>(pts.size());

    double area2 = 0.0;
    double perim = 0.0;
    for (size_t i = 0; i < hull.size(); ++i) {
        const auto& a = hull[i];
        const auto& b = hull[(i + 1) % hull.size()];
        area2 += static_cast<double>(a.first) * b.second - static_cast<double>(b.first) * a.second;
        const double dx = static_cast<double>(b.first - a.first);
        const double dy = static_cast<double>(b.second - a.second);
        perim += std::sqrt(dx * dx + dy * dy);
    }
    // Pixel-grid area (Pick's theorem approximation: polygon interior + half perimeter + 1)
    return std::max(static_cast<double>(pts.size()), 0.5 * std::abs(area2) + 0.5 * perim + 1.0);
}

// Trace outer contour of a single label using Moore-Neighbor boundary tracing.
std::vector<Point2f> traceOuterContour(const LabelImageI32& labels, int32_t target_id,
                                       int start_x, int start_y, bool simplify) {
    const int w = labels.width;
    const int h = labels.height;
    auto isInside = [&](int x, int y) -> bool {
        return x >= 0 && x < w && y >= 0 && y < h && labels.at(x, y) == target_id;
    };

    // Clockwise Moore neighborhood around (x, y): E, SE, S, SW, W, NW, N, NE
    static const int dx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
    static const int dy[8] = {0, 1, 1, 1, 0, -1, -1, -1};

    // Check isolated single pixel
    bool has_nbr = false;
    for (int k = 0; k < 8; ++k) {
        if (isInside(start_x + dx[k], start_y + dy[k])) {
            has_nbr = true;
            break;
        }
    }
    if (!has_nbr) {
        return {Point2f{static_cast<float>(start_x), static_cast<float>(start_y)}};
    }

    std::vector<Point2f> contour;
    int cx = start_x;
    int cy = start_y;
    // Start point is top-most then left-most, so W (dir=4) is guaranteed outside.
    int enter_dir = 4;
    const int max_steps = std::max(64, 4 * (w + h) + 4 * w * h);
    int steps = 0;
    int first_next_x = -1;
    int first_next_y = -1;

    do {
        contour.push_back({static_cast<float>(cx), static_cast<float>(cy)});
        int search_dir = (enter_dir + 1) & 7;
        int nx = cx;
        int ny = cy;
        int found_dir = -1;
        for (int i = 0; i < 8; ++i) {
            const int d = (search_dir + i) & 7;
            const int tx = cx + dx[d];
            const int ty = cy + dy[d];
            if (isInside(tx, ty)) {
                nx = tx;
                ny = ty;
                found_dir = d;
                break;
            }
        }
        if (found_dir < 0) break;
        if (steps == 0) {
            first_next_x = nx;
            first_next_y = ny;
        } else if (cx == start_x && cy == start_y && nx == first_next_x && ny == first_next_y) {
            contour.pop_back();
            break;
        }
        cx = nx;
        cy = ny;
        enter_dir = (found_dir + 4) & 7;
        ++steps;
    } while (steps < max_steps);

    if (!simplify || contour.size() <= 3) return contour;

    // Remove strictly collinear intermediate points along horizontal/vertical/diagonal runs
    std::vector<Point2f> simp;
    simp.reserve(contour.size());
    const size_t n = contour.size();
    for (size_t i = 0; i < n; ++i) {
        const Point2f& prev = contour[(i + n - 1) % n];
        const Point2f& curr = contour[i];
        const Point2f& next = contour[(i + 1) % n];
        const float dx1 = curr.x - prev.x;
        const float dy1 = curr.y - prev.y;
        const float dx2 = next.x - curr.x;
        const float dy2 = next.y - curr.y;
        if (std::abs(dx1 * dy2 - dy1 * dx2) > 1e-4f || (dx1 * dx2 + dy1 * dy2) < 0.0f) {
            simp.push_back(curr);
        }
    }
    return simp.size() >= 3 ? simp : contour;
}

} // namespace

MaskU8 roiToMask(const Roi& roi, int width, int height) {
    if (!validate_roiToMask(width, height)) return {};
    LabelImageI32 tmp(width, height, 0);
    rasterizeRoiIntoLabels(roi, tmp.data.data(), width, height, 1);
    MaskU8 out(width, height, 0);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = tmp.data[i] ? 1 : 0;
    return out;
}

LabelImageI32 roisToLabels(const std::vector<Roi>& rois, int width, int height) {
    if (!validate_roisToLabels(width, height)) return {};
    LabelImageI32 out(width, height, 0);
    int max_id = 0;
    for (size_t i = 0; i < rois.size(); ++i) {
        const int32_t id = (rois[i].id > 0) ? rois[i].id : static_cast<int32_t>(i + 1);
        rasterizeRoiIntoLabels(rois[i], out.data.data(), width, height, id);
        if (id > max_id) max_id = id;
    }
    out.num_labels = max_id;
    return out;
}

std::vector<Roi> labelsToRois(const LabelImageI32& labels, bool simplify) {
    if (labels.empty()) return {};
    const int w = labels.width;
    const int h = labels.height;

    // Record the top-most, left-most pixel of every unique label ID in one scan.
    std::unordered_map<int32_t, std::pair<int, int>> first_px;
    for (int y = 0; y < h; ++y) {
        const int32_t* row = labels.row(y);
        for (int x = 0; x < w; ++x) {
            const int32_t id = row[x];
            if (id > 0 && first_px.find(id) == first_px.end()) {
                first_px[id] = {x, y};
            }
        }
    }

    std::vector<int32_t> ids;
    ids.reserve(first_px.size());
    for (const auto& kv : first_px) ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());

    std::vector<Roi> out;
    out.reserve(ids.size());
    for (int32_t id : ids) {
        const auto start = first_px[id];
        Roi r;
        r.id = id;
        r.kind = RoiKind::Polygon;
        r.label = std::to_string(id);
        r.role = "label_contour";
        r.points = traceOuterContour(labels, id, start.first, start.second, simplify);
        out.push_back(std::move(r));
    }
    return out;
}

std::vector<RegionFeatureRow> measureRegions(const ImageF32& img,
                                             const LabelImageI32& labels,
                                             const RegionMeasureConfig& cfg) {
    if (labels.empty()) return {};
    const int w = labels.width;
    const int h = labels.height;
    const bool has_img = (!img.empty() && img.width == w && img.height == h && cfg.compute_intensity);

    // Pass 1: discover unique sorted label IDs & pixel counts in O(W*H)
    std::unordered_map<int32_t, size_t> id_to_idx;
    std::vector<int32_t> ids;
    std::vector<size_t> counts;

    for (size_t i = 0; i < labels.size(); ++i) {
        const int32_t id = labels.data[i];
        if (id <= 0) continue;
        auto it = id_to_idx.find(id);
        if (it == id_to_idx.end()) {
            const size_t idx = ids.size();
            id_to_idx[id] = idx;
            ids.push_back(id);
            counts.push_back(1);
        } else {
            ++counts[it->second];
        }
    }
    const size_t n_lbl = ids.size();
    if (n_lbl == 0) return {};

    // Sort labels ascending by label_id for deterministic output order
    std::vector<size_t> order(n_lbl);
    for (size_t i = 0; i < n_lbl; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return ids[a] < ids[b]; });

    std::vector<int32_t> sorted_ids(n_lbl);
    std::vector<size_t> sorted_counts(n_lbl);
    for (size_t i = 0; i < n_lbl; ++i) {
        sorted_ids[i] = ids[order[i]];
        sorted_counts[i] = counts[order[i]];
        id_to_idx[sorted_ids[i]] = i;
    }

    // Build compact CSR buckets of pixel indices per label (one O(W*H) pass)
    std::vector<size_t> offsets(n_lbl + 1, 0);
    for (size_t i = 0; i < n_lbl; ++i) offsets[i + 1] = offsets[i] + sorted_counts[i];
    std::vector<size_t> cursor = offsets;
    std::vector<int> px_indices(offsets[n_lbl], 0);

    for (int i = 0; i < w * h; ++i) {
        const int32_t id = labels.data[static_cast<size_t>(i)];
        if (id <= 0) continue;
        const size_t bucket = id_to_idx[id];
        px_indices[cursor[bucket]++] = i;
    }

    std::vector<RegionFeatureRow> results(n_lbl);

    auto computeOne = [&](size_t b) {
        RegionFeatureRow row;
        row.label_id = sorted_ids[b];
        const size_t beg = offsets[b];
        const size_t end = offsets[b + 1];
        const size_t count = end - beg;
        row.area = static_cast<int>(count);
        if (count == 0) {
            results[b] = row;
            return;
        }

        double sum_x = 0.0;
        double sum_y = 0.0;
        int min_x = w, max_x = -1, min_y = h, max_y = -1;
        double perim = 0.0;

        double sum_v = 0.0;
        double min_v = std::numeric_limits<double>::infinity();
        double max_v = -std::numeric_limits<double>::infinity();
        double w_sum = 0.0;
        double wx_sum = 0.0;
        double wy_sum = 0.0;

        std::vector<float> vals;
        if (has_img && cfg.compute_quantiles) vals.reserve(count);
        std::vector<std::pair<int, int>> hull_pts;
        if (cfg.compute_shape) hull_pts.reserve(std::min<size_t>(count, 1024));

        const int32_t my_id = sorted_ids[b];

        for (size_t k = beg; k < end; ++k) {
            const int idx = px_indices[k];
            const int x = idx % w;
            const int y = idx / w;

            sum_x += x;
            sum_y += y;
            if (x < min_x) min_x = x;
            if (x > max_x) max_x = x;
            if (y < min_y) min_y = y;
            if (y > max_y) max_y = y;

            if (cfg.compute_shape) {
                // 4-connected exposed edge count (Crofton-weighted perimeter approximation)
                int exposed = 0;
                if (x == 0 || labels.at(x - 1, y) != my_id) ++exposed;
                if (x + 1 >= w || labels.at(x + 1, y) != my_id) ++exposed;
                if (y == 0 || labels.at(x, y - 1) != my_id) ++exposed;
                if (y + 1 >= h || labels.at(x, y + 1) != my_id) ++exposed;
                if (exposed > 0) {
                    // Track only boundary pixels for fast convex hull!
                    hull_pts.emplace_back(x, y);
                    // Diagonal-aware local perimeter contribution
                    if (exposed == 1) perim += 1.0;
                    else if (exposed == 2) perim += 1.41421356;
                    else if (exposed == 3) perim += 2.41421356;
                    else perim += 3.14159265;
                }
            }

            if (has_img) {
                const float v = img.data[static_cast<size_t>(idx)];
                sum_v += v;
                if (v < min_v) min_v = v;
                if (v > max_v) max_v = v;
                if (cfg.compute_quantiles) vals.push_back(v);
                if (cfg.compute_moments) {
                    const double wv = (v > 0.0f) ? static_cast<double>(v) : 0.0;
                    w_sum += wv;
                    wx_sum += wv * x;
                    wy_sum += wv * y;
                }
            }
        }

        const double cx = sum_x / static_cast<double>(count);
        const double cy = sum_y / static_cast<double>(count);
        row.centroid_x = static_cast<float>(cx);
        row.centroid_y = static_cast<float>(cy);
        row.bbox_x = min_x;
        row.bbox_y = min_y;
        row.bbox_w = max_x - min_x + 1;
        row.bbox_h = max_y - min_y + 1;

        if (cfg.compute_shape) {
            row.perimeter = static_cast<float>(perim);
            row.equiv_diameter = static_cast<float>(std::sqrt(4.0 * static_cast<double>(count) / kPi));
            const double bbox_area = static_cast<double>(row.bbox_w) * static_cast<double>(row.bbox_h);
            row.extent = (bbox_area > 0.0) ? static_cast<float>(static_cast<double>(count) / bbox_area) : 0.0f;
            if (perim > 1e-6) {
                row.circularity = static_cast<float>(
                    std::min(1.0, 4.0 * kPi * static_cast<double>(count) / (perim * perim)));
            }
            const double hull_area = convexHullArea(hull_pts);
            row.solidity = (hull_area > 0.0)
                ? static_cast<float>(std::min(1.0, static_cast<double>(count) / hull_area))
                : 1.0f;

            // 2nd central moments for major/minor axis, orientation, eccentricity
            double mu20 = 0.0, mu02 = 0.0, mu11 = 0.0;
            for (size_t k = beg; k < end; ++k) {
                const int idx = px_indices[k];
                const double dx = static_cast<double>(idx % w) - cx;
                const double dy = static_cast<double>(idx / w) - cy;
                mu20 += dx * dx;
                mu02 += dy * dy;
                mu11 += dx * dy;
            }
            mu20 /= static_cast<double>(count);
            mu02 /= static_cast<double>(count);
            mu11 /= static_cast<double>(count);
            // Add pixel variance (1/12) so single-pixel regions have positive axes
            mu20 += 1.0 / 12.0;
            mu02 += 1.0 / 12.0;

            const double common = std::sqrt(std::max(0.0, (mu20 - mu02) * (mu20 - mu02) + 4.0 * mu11 * mu11));
            const double lam1 = std::max(0.0, 0.5 * (mu20 + mu02 + common));
            const double lam2 = std::max(0.0, 0.5 * (mu20 + mu02 - common));
            row.major_axis = static_cast<float>(4.0 * std::sqrt(lam1));
            row.minor_axis = static_cast<float>(4.0 * std::sqrt(lam2));
            row.eccentricity = (lam1 > 1e-12) ? static_cast<float>(std::sqrt(std::max(0.0, 1.0 - lam2 / lam1))) : 0.0f;
            row.angle_deg = static_cast<float>(0.5 * std::atan2(2.0 * mu11, mu20 - mu02) * (180.0 / kPi));
        }

        if (has_img) {
            const double mean_v = sum_v / static_cast<double>(count);
            row.sum = sum_v;
            row.mean = static_cast<float>(mean_v);
            row.min_val = static_cast<float>(min_v);
            row.max_val = static_cast<float>(max_v);

            double m2 = 0.0, m3 = 0.0, m4 = 0.0;
            for (size_t k = beg; k < end; ++k) {
                const double d = static_cast<double>(img.data[static_cast<size_t>(px_indices[k])]) - mean_v;
                const double d2 = d * d;
                m2 += d2;
                m3 += d2 * d;
                m4 += d2 * d2;
            }
            const double var_pop = m2 / static_cast<double>(count);
            const double var_samp = (count > 1) ? (m2 / static_cast<double>(count - 1)) : 0.0;
            row.var = static_cast<float>(var_samp);
            row.sd = static_cast<float>(std::sqrt(var_samp));
            if (var_pop > 1e-12) {
                const double sd_pop = std::sqrt(var_pop);
                row.skewness = static_cast<float>((m3 / static_cast<double>(count)) / (sd_pop * sd_pop * sd_pop));
                row.kurtosis = static_cast<float>((m4 / static_cast<double>(count)) / (var_pop * var_pop) - 3.0);
            }

            if (cfg.compute_moments) {
                if (w_sum > 1e-12) {
                    row.weighted_cx = static_cast<float>(wx_sum / w_sum);
                    row.weighted_cy = static_cast<float>(wy_sum / w_sum);
                } else {
                    row.weighted_cx = row.centroid_x;
                    row.weighted_cy = row.centroid_y;
                }
            }

            if (cfg.compute_quantiles && !vals.empty()) {
                std::sort(vals.begin(), vals.end());
                row.median = quantileSorted(vals, 0.50f);
                row.q05 = quantileSorted(vals, 0.05f);
                row.q10 = quantileSorted(vals, 0.10f);
                row.q25 = quantileSorted(vals, 0.25f);
                row.q75 = quantileSorted(vals, 0.75f);
                row.q90 = quantileSorted(vals, 0.90f);
                row.q95 = quantileSorted(vals, 0.95f);

                std::vector<float> abs_dev(vals.size());
                for (size_t i = 0; i < vals.size(); ++i) {
                    abs_dev[i] = std::abs(vals[i] - row.median);
                }
                std::sort(abs_dev.begin(), abs_dev.end());
                row.mad = 1.4826f * quantileSorted(abs_dev, 0.50f);
            }
        }

        results[b] = row;
    };

#ifndef __EMSCRIPTEN__
    int n_threads = cfg.threads;
    if (n_threads <= 0) {
        const unsigned hw = std::thread::hardware_concurrency();
        n_threads = (n_lbl >= 64 && hw > 1) ? static_cast<int>(std::min<unsigned>(4u, hw)) : 1;
    }
    n_threads = std::max(1, std::min<int>(n_threads, static_cast<int>(n_lbl)));
    if (n_threads > 1) {
        std::vector<std::thread> pool;
        pool.reserve(static_cast<size_t>(n_threads));
        const size_t chunk = (n_lbl + static_cast<size_t>(n_threads) - 1) / static_cast<size_t>(n_threads);
        for (int t = 0; t < n_threads; ++t) {
            const size_t s = static_cast<size_t>(t) * chunk;
            const size_t e = std::min(n_lbl, s + chunk);
            if (s >= e) break;
            pool.emplace_back([&, s, e]() {
                for (size_t b = s; b < e; ++b) computeOne(b);
            });
        }
        for (auto& th : pool) th.join();
    } else {
        for (size_t b = 0; b < n_lbl; ++b) computeOne(b);
    }
#else
    for (size_t b = 0; b < n_lbl; ++b) computeOne(b);
#endif

    return results;
}

RegionFeatureRow measureMaskRegion(const ImageF32& img,
                                   const MaskU8& mask,
                                   const RegionMeasureConfig& cfg) {
    if (mask.empty()) return {};
    LabelImageI32 lbl(mask.width, mask.height, 0);
    for (size_t i = 0; i < mask.size(); ++i) lbl.data[i] = mask.data[i] ? 1 : 0;
    lbl.num_labels = 1;
    auto rows = measureRegions(img, lbl, cfg);
    return rows.empty() ? RegionFeatureRow{} : rows[0];
}

RegionFeatureRow measureWholeImage(const ImageF32& img, const RegionMeasureConfig& cfg) {
    if (img.empty()) return {};
    LabelImageI32 lbl(img.width, img.height, 1);
    lbl.num_labels = 1;
    auto rows = measureRegions(img, lbl, cfg);
    return rows.empty() ? RegionFeatureRow{} : rows[0];
}

std::vector<float> extractMaskedPixels(const ImageF32& img,
                                       const LabelImageI32& labels,
                                       int label_id) {
    if (img.empty() || labels.empty() || img.width != labels.width || img.height != labels.height) {
        return {};
    }
    std::vector<float> out;
    for (size_t i = 0; i < img.size(); ++i) {
        const int32_t v = labels.data[i];
        if ((label_id <= 0 && v > 0) || (label_id > 0 && v == label_id)) {
            out.push_back(img.data[i]);
        }
    }
    return out;
}

std::vector<float> extractMaskPixels(const ImageF32& img, const MaskU8& mask) {
    if (img.empty() || mask.empty() || img.width != mask.width || img.height != mask.height) {
        return {};
    }
    std::vector<float> out;
    for (size_t i = 0; i < img.size(); ++i) {
        if (mask.data[i]) out.push_back(img.data[i]);
    }
    return out;
}

std::vector<LabelScalarRow> computeRegionMean(const ImageF32& img, const LabelImageI32& labels) {
    RegionMeasureConfig cfg;
    cfg.compute_shape = false;
    cfg.compute_intensity = true;
    cfg.compute_quantiles = false;
    cfg.compute_moments = false;
    const auto rows = measureRegions(img, labels, cfg);
    std::vector<LabelScalarRow> out;
    out.reserve(rows.size());
    for (const auto& r : rows) out.push_back({r.label_id, static_cast<double>(r.mean)});
    return out;
}

std::vector<LabelScalarRow> computeRegionSum(const ImageF32& img, const LabelImageI32& labels) {
    RegionMeasureConfig cfg;
    cfg.compute_shape = false;
    cfg.compute_intensity = true;
    cfg.compute_quantiles = false;
    cfg.compute_moments = false;
    const auto rows = measureRegions(img, labels, cfg);
    std::vector<LabelScalarRow> out;
    out.reserve(rows.size());
    for (const auto& r : rows) out.push_back({r.label_id, r.sum});
    return out;
}

std::vector<LabelScalarRow> computeRegionMedian(const ImageF32& img, const LabelImageI32& labels) {
    RegionMeasureConfig cfg;
    cfg.compute_shape = false;
    cfg.compute_intensity = true;
    cfg.compute_quantiles = true;
    cfg.compute_moments = false;
    const auto rows = measureRegions(img, labels, cfg);
    std::vector<LabelScalarRow> out;
    out.reserve(rows.size());
    for (const auto& r : rows) out.push_back({r.label_id, static_cast<double>(r.median)});
    return out;
}

std::vector<std::vector<float>> computeRegionQuantileMeans(
    const ImageF32& img,
    const LabelImageI32& labels,
    const std::vector<QuantileRange>& ranges,
    int threads) {
    if (img.empty() || ranges.empty()) return {};

    auto evalSortedRanges = [&](std::vector<float>& vals) -> std::vector<float> {
        std::vector<float> row(ranges.size(), 0.0f);
        if (vals.empty()) return row;
        std::sort(vals.begin(), vals.end());
        const size_t n = vals.size();
        for (size_t r = 0; r < ranges.size(); ++r) {
            float lo = std::clamp(ranges[r].lo, 0.0f, 1.0f);
            float hi = std::clamp(ranges[r].hi, 0.0f, 1.0f);
            if (lo > hi) std::swap(lo, hi);
            size_t lo_i = static_cast<size_t>(std::ceil(static_cast<double>(n - 1) * static_cast<double>(lo)));
            size_t hi_i = static_cast<size_t>(std::ceil(static_cast<double>(n - 1) * static_cast<double>(hi)));
            if (lo_i >= n) lo_i = n - 1;
            if (hi_i >= n) hi_i = n - 1;
            if (hi_i < lo_i) hi_i = lo_i;
            double acc = 0.0;
            for (size_t k = lo_i; k <= hi_i; ++k) acc += static_cast<double>(vals[k]);
            row[r] = static_cast<float>(acc / static_cast<double>(hi_i - lo_i + 1));
        }
        return row;
    };

    // Whole-image mode when `labels` is empty
    if (labels.empty()) {
        std::vector<float> vals(img.data.begin(), img.data.end());
        return {evalSortedRanges(vals)};
    }
    if (labels.width != img.width || labels.height != img.height) return {};

    const int w = labels.width;
    const int h = labels.height;
    std::unordered_map<int32_t, size_t> id_to_idx;
    std::vector<int32_t> ids;
    std::vector<size_t> counts;
    for (size_t i = 0; i < labels.size(); ++i) {
        const int32_t id = labels.data[i];
        if (id <= 0) continue;
        auto it = id_to_idx.find(id);
        if (it == id_to_idx.end()) {
            id_to_idx[id] = ids.size();
            ids.push_back(id);
            counts.push_back(1);
        } else {
            ++counts[it->second];
        }
    }
    const size_t n_lbl = ids.size();
    if (n_lbl == 0) return {};

    std::vector<size_t> order(n_lbl);
    for (size_t i = 0; i < n_lbl; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return ids[a] < ids[b]; });

    std::vector<size_t> sorted_counts(n_lbl);
    for (size_t i = 0; i < n_lbl; ++i) {
        sorted_counts[i] = counts[order[i]];
        id_to_idx[ids[order[i]]] = i;
    }

    std::vector<size_t> offsets(n_lbl + 1, 0);
    for (size_t i = 0; i < n_lbl; ++i) offsets[i + 1] = offsets[i] + sorted_counts[i];
    std::vector<size_t> cursor = offsets;
    std::vector<int> px_indices(offsets[n_lbl], 0);
    for (int i = 0; i < w * h; ++i) {
        const int32_t id = labels.data[static_cast<size_t>(i)];
        if (id <= 0) continue;
        px_indices[cursor[id_to_idx[id]]++] = i;
    }

    std::vector<std::vector<float>> results(n_lbl);
    auto computeOne = [&](size_t b) {
        const size_t beg = offsets[b];
        const size_t end = offsets[b + 1];
        std::vector<float> vals;
        vals.reserve(end - beg);
        for (size_t k = beg; k < end; ++k) {
            vals.push_back(img.data[static_cast<size_t>(px_indices[k])]);
        }
        results[b] = evalSortedRanges(vals);
    };

#ifndef __EMSCRIPTEN__
    int n_threads = threads;
    if (n_threads <= 0) {
        const unsigned hw = std::thread::hardware_concurrency();
        n_threads = (n_lbl >= 64) ? static_cast<int>(std::min<unsigned>(4u, std::max<unsigned>(1u, hw))) : 1;
    }
    if (n_threads > 1 && n_lbl > 1) {
        n_threads = std::min<int>(n_threads, static_cast<int>(n_lbl));
        std::vector<std::thread> workers;
        workers.reserve(static_cast<size_t>(n_threads));
        for (int t = 0; t < n_threads; ++t) {
            const size_t lo_b = (static_cast<size_t>(t) * n_lbl) / static_cast<size_t>(n_threads);
            const size_t hi_b = (static_cast<size_t>(t + 1) * n_lbl) / static_cast<size_t>(n_threads);
            workers.emplace_back([&, lo_b, hi_b]() {
                for (size_t b = lo_b; b < hi_b; ++b) computeOne(b);
            });
        }
        for (auto& th : workers) th.join();
    } else {
        for (size_t b = 0; b < n_lbl; ++b) computeOne(b);
    }
#else
    (void)threads;
    for (size_t b = 0; b < n_lbl; ++b) computeOne(b);
#endif

    return results;
}

} // namespace tools
} // namespace fia
