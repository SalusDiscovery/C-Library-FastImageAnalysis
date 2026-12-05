#include "fia/tools/result.hpp"

#include <cmath>
#include <cstdio>
#include <sstream>

namespace fia {

const char* statusStateToString(StatusState s) {
    switch (s) {
        case StatusState::Searching: return "searching";
        case StatusState::Degraded:  return "degraded";
        case StatusState::Tracking:  return "tracking";
        case StatusState::Locked:    return "locked";
        case StatusState::Error:     return "error";
    }
    return "error";
}

const char* overlayKindToString(OverlayPrimitive::Kind k) {
    switch (k) {
        case OverlayPrimitive::Kind::Line:     return "line";
        case OverlayPrimitive::Kind::Rect:     return "rect";
        case OverlayPrimitive::Kind::Polygon:  return "polygon";
        case OverlayPrimitive::Kind::Circle:   return "circle";
        case OverlayPrimitive::Kind::Point:    return "point";
        case OverlayPrimitive::Kind::Polyline: return "polyline";
        case OverlayPrimitive::Kind::Text:     return "text";
    }
    return "line";
}

OverlayPrimitive OverlayPrimitive::makeLine(float x1, float y1, float x2, float y2,
                                            std::string role, std::string color,
                                            float stroke_width, bool dashed,
                                            std::string label) {
    OverlayPrimitive p;
    p.kind = Kind::Line;
    p.role = std::move(role);
    p.color_hex = std::move(color);
    p.stroke_width = stroke_width;
    p.dashed = dashed;
    p.label = std::move(label);
    p.coords = {x1, y1, x2, y2};
    return p;
}

OverlayPrimitive OverlayPrimitive::makeRect(float x, float y, float w, float h,
                                            std::string role, std::string color,
                                            float stroke_width, bool dashed,
                                            std::string label) {
    OverlayPrimitive p;
    p.kind = Kind::Rect;
    p.role = std::move(role);
    p.color_hex = std::move(color);
    p.stroke_width = stroke_width;
    p.dashed = dashed;
    p.label = std::move(label);
    p.coords = {x, y, w, h};
    return p;
}

OverlayPrimitive OverlayPrimitive::makePolygon(std::vector<Point2f> pts,
                                               std::string role, std::string color,
                                               float stroke_width, bool dashed,
                                               std::string label) {
    OverlayPrimitive p;
    p.kind = Kind::Polygon;
    p.role = std::move(role);
    p.color_hex = std::move(color);
    p.stroke_width = stroke_width;
    p.dashed = dashed;
    p.label = std::move(label);
    p.coords.reserve(pts.size() * 2);
    for (const auto& pt : pts) {
        p.coords.push_back(pt.x);
        p.coords.push_back(pt.y);
    }
    return p;
}

OverlayPrimitive OverlayPrimitive::makeCircle(float cx, float cy, float r,
                                              std::string role, std::string color,
                                              float stroke_width, bool dashed,
                                              std::string label) {
    OverlayPrimitive p;
    p.kind = Kind::Circle;
    p.role = std::move(role);
    p.color_hex = std::move(color);
    p.stroke_width = stroke_width;
    p.dashed = dashed;
    p.label = std::move(label);
    p.coords = {cx, cy, r};
    return p;
}

OverlayPrimitive OverlayPrimitive::makePoint(float x, float y,
                                             std::string role, std::string color,
                                             std::string label) {
    OverlayPrimitive p;
    p.kind = Kind::Point;
    p.role = std::move(role);
    p.color_hex = std::move(color);
    p.label = std::move(label);
    p.coords = {x, y};
    return p;
}

OverlayPrimitive OverlayPrimitive::makeText(float x, float y, std::string text,
                                            std::string role, std::string color) {
    OverlayPrimitive p;
    p.kind = Kind::Text;
    p.role = std::move(role);
    p.color_hex = std::move(color);
    p.label = std::move(text);
    p.coords = {x, y};
    return p;
}

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

namespace {

void appendNumber(std::string& out, double val, int decimals) {
    if (!std::isfinite(val)) {
        out += "null";
        return;
    }
    char buf[64];
    if (decimals <= 0) {
        std::snprintf(buf, sizeof(buf), "%.0f", val);
    } else {
        std::snprintf(buf, sizeof(buf), "%.*f", decimals, val);
    }
    // Strip trailing zeros after decimal point for compact JSON
    std::string s(buf);
    if (decimals > 0 && s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    out += s;
}

std::vector<float> downsampleSeries(const std::vector<float>& src, int max_points) {
    const int n = static_cast<int>(src.size());
    if (max_points <= 0 || n <= max_points) return src;
    std::vector<float> dst(static_cast<size_t>(max_points));
    if (max_points == 1) {
        dst[0] = src[0];
        return dst;
    }
    const double step = static_cast<double>(n - 1) / static_cast<double>(max_points - 1);
    for (int i = 0; i < max_points; ++i) {
        double pos = i * step;
        int idx0 = static_cast<int>(pos);
        int idx1 = (idx0 + 1 < n) ? (idx0 + 1) : (n - 1);
        float t = static_cast<float>(pos - idx0);
        dst[static_cast<size_t>(i)] = src[static_cast<size_t>(idx0)] * (1.0f - t) +
                                      src[static_cast<size_t>(idx1)] * t;
    }
    return dst;
}

} // namespace

std::string toJson(const ResultPacket& packet,
                   VectorSerializeMode vector_mode,
                   int max_vector_points,
                   int vector_decimals) {
    std::string out;
    out.reserve(1024);

    out += "{\"schema_version\":\"";
    out += jsonEscape(packet.schema_version);
    out += "\",\"meta\":{\"analyzer_id\":\"";
    out += jsonEscape(packet.analyzer_id);
    out += "\",\"analyzer_version\":\"";
    out += jsonEscape(packet.analyzer_version);
    out += "\",\"frame_index\":";
    out += std::to_string(packet.frame_index);
    out += ",\"timestamp_ms\":";
    appendNumber(out, packet.timestamp_ms, 2);
    out += ",\"elapsed_ms\":";
    appendNumber(out, packet.elapsed_ms, 3);
    out += ",\"width\":";
    out += std::to_string(packet.width);
    out += ",\"height\":";
    out += std::to_string(packet.height);
    out += "},\"status\":{\"state\":\"";
    out += statusStateToString(packet.status.state);
    out += "\",\"ok\":";
    out += packet.status.ok ? "true" : "false";
    out += ",\"stable\":";
    out += packet.status.stable ? "true" : "false";
    out += ",\"confidence\":";
    appendNumber(out, packet.status.confidence, 4);
    out += ",\"codes\":[";
    for (size_t i = 0; i < packet.status.codes.size(); ++i) {
        if (i > 0) out.push_back(',');
        out.push_back('"');
        out += jsonEscape(packet.status.codes[i]);
        out.push_back('"');
    }
    out += "],\"message\":\"";
    out += jsonEscape(packet.status.message);
    out += "\"},\"data\":";
    out += packet.data_json.empty() ? "null" : packet.data_json;

    if (!packet.overlays.empty()) {
        out += ",\"overlays\":[";
        for (size_t i = 0; i < packet.overlays.size(); ++i) {
            const auto& ov = packet.overlays[i];
            if (i > 0) out.push_back(',');
            out += "{\"kind\":\"";
            out += overlayKindToString(ov.kind);
            out += "\",\"role\":\"";
            out += jsonEscape(ov.role);
            out += "\",\"color\":\"";
            out += jsonEscape(ov.color_hex);
            out += "\",\"stroke_width\":";
            appendNumber(out, ov.stroke_width, 2);
            out += ",\"dashed\":";
            out += ov.dashed ? "true" : "false";
            if (!ov.label.empty()) {
                out += ",\"label\":\"";
                out += jsonEscape(ov.label);
                out.push_back('"');
            }
            out += ",\"coords\":[";
            for (size_t j = 0; j < ov.coords.size(); ++j) {
                if (j > 0) out.push_back(',');
                appendNumber(out, ov.coords[j], 2);
            }
            out += "]}";
        }
        out.push_back(']');
    }

    if (vector_mode != VectorSerializeMode::None && !packet.vectors.empty()) {
        out += ",\"vectors\":{";
        for (size_t i = 0; i < packet.vectors.size(); ++i) {
            if (i > 0) out.push_back(',');
            const auto& series = packet.vectors[i];
            out.push_back('"');
            out += jsonEscape(series.name);
            out += "\":[";
            std::vector<float> tmp;
            const std::vector<float>* ptr = &series.values;
            if (vector_mode == VectorSerializeMode::Downsampled && max_vector_points > 0 &&
                static_cast<int>(series.values.size()) > max_vector_points) {
                tmp = downsampleSeries(series.values, max_vector_points);
                ptr = &tmp;
            }
            for (size_t j = 0; j < ptr->size(); ++j) {
                if (j > 0) out.push_back(',');
                appendNumber(out, (*ptr)[j], vector_decimals);
            }
            out.push_back(']');
        }
        out.push_back('}');
    }

    out.push_back('}');
    return out;
}

} // namespace fia
