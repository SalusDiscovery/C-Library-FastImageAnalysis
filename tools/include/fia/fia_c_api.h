#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Opaque handle representing one configured IComputer instance + its latest ResultPacket buffer.
typedef struct FiaHandle FiaHandle;

// Memory helpers for zero-copy RGBA frame transfers across WASM / FFI boundaries.
void* fia_alloc(size_t num_bytes);
void  fia_free(void* ptr);

// Instantiate & destroy a specific computer (one factory per compiled WASM/library module).
FiaHandle* fia_lfa_create(void);
void       fia_destroy(FiaHandle* handle);

// Hot-reload JSON configuration. Returns 1 on success, 0 on error (read via fia_last_error).
int         fia_configure(FiaHandle* handle, const char* json_config);
const char* fia_last_error(FiaHandle* handle);

// Clear temporal tracking & burst accumulation state between samples.
void fia_reset(FiaHandle* handle);

// Run analysis on an oriented RGBA8 pixel buffer.
// vector_mode: 0 = None (use binary fia_result_vector_* side-channel), 1 = Downsampled JSON, 2 = Full JSON.
// Returns pointer to null-terminated JSON ResultPacket (`schema_version: "1.0"`), valid until next call.
const char* fia_compute_rgba(FiaHandle* handle,
                             const uint8_t* rgba_ptr,
                             int width,
                             int height,
                             uint32_t frame_index,
                             double timestamp_ms,
                             int vector_mode,
                             int max_vector_points);

// Quantify the pose-registered burst average of recent sharp, valid canonical patches.
// max_frames <= 0 uses all buffered frames.
const char* fia_compute_burst_average(FiaHandle* handle,
                                      int max_frames,
                                      int vector_mode,
                                      int max_vector_points);

int fia_burst_frame_count(FiaHandle* handle);

// Zero-copy binary Float32Array side-channel accessors for the latest ResultPacket's `vectors`.
int          fia_result_vector_count(FiaHandle* handle);
const char*  fia_result_vector_name(FiaHandle* handle, int index);
int          fia_result_vector_length(FiaHandle* handle, int index);
const float* fia_result_vector_ptr(FiaHandle* handle, int index);

#ifdef __cplusplus
} // extern "C"
#endif
