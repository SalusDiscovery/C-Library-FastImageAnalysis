#include "fia/fia_c_api.h"

#include "fia/computers/lfa_computer.hpp"

#include <cstdlib>
#include <memory>
#include <string>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define FIA_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define FIA_EXPORT
#endif

struct FiaHandle {
    std::unique_ptr<fia::computers::LfaComputer> computer;
    fia::ResultPacket last_packet;
    std::string last_json;
    std::string last_error;
};

namespace {

fia::VectorSerializeMode toVectorMode(int m) {
    if (m == 1) return fia::VectorSerializeMode::Downsampled;
    if (m == 2) return fia::VectorSerializeMode::Full;
    return fia::VectorSerializeMode::None;
}

} // namespace

extern "C" {

FIA_EXPORT void* fia_alloc(size_t num_bytes) {
    return std::malloc(num_bytes > 0 ? num_bytes : 1);
}

FIA_EXPORT void fia_free(void* ptr) {
    std::free(ptr);
}

FIA_EXPORT FiaHandle* fia_lfa_create(void) {
    auto* h = new FiaHandle();
    h->computer = std::make_unique<fia::computers::LfaComputer>();
    return h;
}

FIA_EXPORT void fia_destroy(FiaHandle* handle) {
    delete handle;
}

FIA_EXPORT int fia_configure(FiaHandle* handle, const char* json_config) {
    if (!handle || !handle->computer) return 0;
    handle->last_error.clear();
    const std::string_view sv = json_config ? std::string_view(json_config) : std::string_view{};
    return handle->computer->configure(sv, handle->last_error) ? 1 : 0;
}

FIA_EXPORT const char* fia_last_error(FiaHandle* handle) {
    if (!handle) return "Null handle";
    return handle->last_error.c_str();
}

FIA_EXPORT void fia_reset(FiaHandle* handle) {
    if (!handle || !handle->computer) return;
    handle->computer->reset();
    handle->last_packet = {};
    handle->last_json.clear();
}

FIA_EXPORT const char* fia_compute_rgba(FiaHandle* handle,
                                        const uint8_t* rgba_ptr,
                                        int width,
                                        int height,
                                        uint32_t frame_index,
                                        double timestamp_ms,
                                        int vector_mode,
                                        int max_vector_points) {
    if (!handle || !handle->computer) {
        return "{\"schema_version\":\"1.0\",\"status\":{\"state\":\"error\",\"ok\":false,\"stable\":false,\"codes\":[\"NULL_HANDLE\"],\"message\":\"Invalid handle\"},\"data\":null}";
    }

    fia::ImageView view;
    view.data = rgba_ptr;
    view.width = width;
    view.height = height;
    view.stride_bytes = width * 4;
    view.format = fia::PixelFormat::RGBA8;

    fia::FrameMeta meta;
    meta.frame_index = static_cast<uint64_t>(frame_index);
    meta.timestamp_ms = timestamp_ms;

    handle->last_packet = handle->computer->compute(view, meta);
    handle->last_json = fia::toJson(
        handle->last_packet,
        toVectorMode(vector_mode),
        max_vector_points > 0 ? max_vector_points : 256,
        2);
    return handle->last_json.c_str();
}

FIA_EXPORT const char* fia_compute_burst_average(FiaHandle* handle,
                                                 int max_frames,
                                                 int vector_mode,
                                                 int max_vector_points) {
    if (!handle || !handle->computer) {
        return "{\"schema_version\":\"1.0\",\"status\":{\"state\":\"error\",\"ok\":false,\"stable\":false,\"codes\":[\"NULL_HANDLE\"],\"message\":\"Invalid handle\"},\"data\":null}";
    }

    handle->last_packet = handle->computer->computeRegisteredBurstAverage(max_frames);
    handle->last_json = fia::toJson(
        handle->last_packet,
        toVectorMode(vector_mode),
        max_vector_points > 0 ? max_vector_points : 256,
        2);
    return handle->last_json.c_str();
}

FIA_EXPORT int fia_burst_frame_count(FiaHandle* handle) {
    if (!handle || !handle->computer) return 0;
    return handle->computer->bufferedBurstFrames();
}

FIA_EXPORT int fia_result_vector_count(FiaHandle* handle) {
    if (!handle) return 0;
    return static_cast<int>(handle->last_packet.vectors.size());
}

FIA_EXPORT const char* fia_result_vector_name(FiaHandle* handle, int index) {
    if (!handle || index < 0 || static_cast<size_t>(index) >= handle->last_packet.vectors.size()) {
        return "";
    }
    return handle->last_packet.vectors[static_cast<size_t>(index)].name.c_str();
}

FIA_EXPORT int fia_result_vector_length(FiaHandle* handle, int index) {
    if (!handle || index < 0 || static_cast<size_t>(index) >= handle->last_packet.vectors.size()) {
        return 0;
    }
    return static_cast<int>(handle->last_packet.vectors[static_cast<size_t>(index)].values.size());
}

FIA_EXPORT const float* fia_result_vector_ptr(FiaHandle* handle, int index) {
    if (!handle || index < 0 || static_cast<size_t>(index) >= handle->last_packet.vectors.size()) {
        return nullptr;
    }
    const auto& vec = handle->last_packet.vectors[static_cast<size_t>(index)].values;
    return vec.empty() ? nullptr : vec.data();
}

} // extern "C"
