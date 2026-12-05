#pragma once

#include "fia/tools/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace fia {

enum class StatusState : uint8_t {
    Searching = 0,
    Degraded = 1,
    Tracking = 2,
    Locked = 3,
    Error = 4
};

const char* statusStateToString(StatusState s);

// Rich, extensible status block (serializes as JSON object / R list).
struct AnalysisStatus {
    StatusState state = StatusState::Searching;
    bool ok = false;                     // True only when `data_json` is valid/quantifiable
    bool stable = false;                 // True when temporally steady across frames (auto-capture ready)
    float confidence = 0.0f;             // 0.0 .. 1.0
    std::vector<std::string> codes;      // Machine-readable flags, e.g. ["GLARE_SATURATED", "TOO_FAR"]
    std::string message;                 // Human-readable live coaching or error message
};

// Standardized geometric ROI primitive in oriented sensor pixel coordinates (top-left origin).
struct OverlayPrimitive {
    enum class Kind : uint8_t {
        Line = 0,     // coords: [x1, y1, x2, y2]
        Rect = 1,     // coords: [x, y, width, height]
        Polygon = 2,  // coords: [x1, y1, x2, y2, ...]
        Circle = 3,   // coords: [cx, cy, radius]
        Point = 4,    // coords: [x, y]
        Polyline = 5, // coords: [x1, y1, x2, y2, ...]
        Text = 6      // coords: [x, y]
    };

    Kind kind = Kind::Line;
    std::string role;          // Semantic tag: "strip_box", "scan_band", "control_line", "test_line", etc.
    std::string label;         // Optional display text
    std::string color_hex = "#22c55e";
    float stroke_width = 2.0f;
    bool dashed = false;
    std::vector<float> coords;

    static OverlayPrimitive makeLine(float x1, float y1, float x2, float y2,
                                     std::string role, std::string color = "#ef4444",
                                     float stroke_width = 2.0f, bool dashed = false,
                                     std::string label = "");

    static OverlayPrimitive makeRect(float x, float y, float w, float h,
                                     std::string role, std::string color = "#22c55e",
                                     float stroke_width = 2.0f, bool dashed = false,
                                     std::string label = "");

    static OverlayPrimitive makePolygon(std::vector<Point2f> pts,
                                        std::string role, std::string color = "#22c55e",
                                        float stroke_width = 2.0f, bool dashed = false,
                                        std::string label = "");

    static OverlayPrimitive makeCircle(float cx, float cy, float r,
                                       std::string role, std::string color = "#38bdf8",
                                       float stroke_width = 2.0f, bool dashed = false,
                                       std::string label = "");

    static OverlayPrimitive makePoint(float x, float y,
                                      std::string role, std::string color = "#ef4444",
                                      std::string label = "");

    static OverlayPrimitive makeText(float x, float y, std::string text,
                                     std::string role, std::string color = "#ffffff");
};

const char* overlayKindToString(OverlayPrimitive::Kind k);

// Named 1D numeric series (transferred as binary Float32Array across WASM/Worker,
// or optionally serialized/downsampled to JSON for Shiny/logging).
struct NamedSeries {
    std::string name;
    std::vector<float> values;
};

// Minimal Universal Result Packet (`schema_version: "1.0"`).
// Required blocks: meta, status, data. Optional host-accelerated blocks: overlays, vectors.
struct ResultPacket {
    std::string schema_version = "1.0";

    // meta
    std::string analyzer_id;
    std::string analyzer_version;
    uint64_t frame_index = 0;
    double timestamp_ms = 0.0;
    double elapsed_ms = 0.0;
    int width = 0;
    int height = 0;

    // status (rich object)
    AnalysisStatus status;

    // data (100% analyzer-specific JSON object string, or "null" when !status.ok)
    std::string data_json = "null";

    // optional host-accelerated blocks
    std::vector<OverlayPrimitive> overlays;
    std::vector<NamedSeries> vectors;
};

enum class VectorSerializeMode : uint8_t {
    None = 0,
    Downsampled = 1,
    Full = 2
};

// Serialize a ResultPacket to compact, valid JSON (`schema_version: "1.0"`).
std::string toJson(const ResultPacket& packet,
                   VectorSerializeMode vector_mode = VectorSerializeMode::None,
                   int max_vector_points = 256,
                   int vector_decimals = 2);

// Escape a string for safe JSON embedding (without surrounding quotes).
std::string jsonEscape(const std::string& s);

} // namespace fia
