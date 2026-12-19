#pragma once

#include "fia/tools/types.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace fia_r {

// Zero-dependency baseline uncompressed TIFF reader & writer supporting:
//   - 8-bit uint (1, 3, or 4 samples/pixel)
//   - 16-bit uint (read -> ImageF32)
//   - 32-bit signed int (SampleFormat = 2 -> LabelImageI32)
//   - 32-bit IEEE float (SampleFormat = 3 -> ImageF32)
// Fully compatible with ImageJ / Fiji / Python tifffile / R tiff.

struct TiffReadResult {
    bool ok = false;
    std::string error;
    int width = 0;
    int height = 0;
    int samples_per_pixel = 1;
    int bits_per_sample = 8;
    int sample_format = 1; // 1=uint, 2=int, 3=ieee float
    std::vector<uint8_t> raw_bytes;
};

namespace detail {

inline uint16_t readU16(const uint8_t* p, bool le) {
    return le ? static_cast<uint16_t>(p[0] | (p[1] << 8))
              : static_cast<uint16_t>((p[0] << 8) | p[1]);
}

inline uint32_t readU32(const uint8_t* p, bool le) {
    return le ? (static_cast<uint32_t>(p[0]) |
                 (static_cast<uint32_t>(p[1]) << 8) |
                 (static_cast<uint32_t>(p[2]) << 16) |
                 (static_cast<uint32_t>(p[3]) << 24))
              : ((static_cast<uint32_t>(p[0]) << 24) |
                 (static_cast<uint32_t>(p[1]) << 16) |
                 (static_cast<uint32_t>(p[2]) << 8) |
                 static_cast<uint32_t>(p[3]));
}

inline void appendU16LE(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

inline void appendU32LE(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

inline void appendIfdEntry(std::vector<uint8_t>& buf, uint16_t tag, uint16_t type,
                           uint32_t count, uint32_t val_or_off) {
    appendU16LE(buf, tag);
    appendU16LE(buf, type);
    appendU32LE(buf, count);
    appendU32LE(buf, val_or_off);
}

inline bool writeTiffRaw(const std::string& path,
                         int width, int height,
                         int samples_per_pixel,
                         int bits_per_sample,
                         int sample_format,
                         const uint8_t* pixels,
                         size_t num_bytes,
                         std::string& err) {
    if (width <= 0 || height <= 0 || !pixels || num_bytes == 0) {
        err = "Cannot write empty TIFF image";
        return false;
    }
    const bool multi_chan = (samples_per_pixel > 1);
    // IFD starts immediately at offset 8
    // Tags (must be sorted ascending by tag ID per TIFF 6.0 spec!):
    //   256 ImageWidth
    //   257 ImageLength
    //   258 BitsPerSample
    //   259 Compression (1 = uncompressed)
    //   262 PhotometricInterpretation (1 = BlackIsZero, 2 = RGB)
    //   273 StripOffsets
    //   277 SamplesPerPixel
    //   278 RowsPerStrip
    //   279 StripByteCounts
    //   284 PlanarConfiguration (1 = Chunky)
    //   338 ExtraSamples (only if samples_per_pixel == 4: 2 = Unassociated alpha)
    //   339 SampleFormat (1=uint, 2=int, 3=float)
    const uint16_t n_entries = (samples_per_pixel == 4) ? 12 : 11;
    const uint32_t ifd_offset = 8;
    const uint32_t ifd_size = 2 + n_entries * 12 + 4;
    uint32_t extra_offset = ifd_offset + ifd_size;

    uint32_t bps_offset = 0;
    uint32_t sf_offset = 0;
    std::vector<uint8_t> extra_data;
    if (multi_chan) {
        bps_offset = extra_offset;
        for (int c = 0; c < samples_per_pixel; ++c) {
            appendU16LE(extra_data, static_cast<uint16_t>(bits_per_sample));
        }
        sf_offset = extra_offset + static_cast<uint32_t>(extra_data.size());
        for (int c = 0; c < samples_per_pixel; ++c) {
            appendU16LE(extra_data, static_cast<uint16_t>(sample_format));
        }
    }
    const uint32_t pixel_offset = extra_offset + static_cast<uint32_t>(extra_data.size());
    const uint16_t photometric = (samples_per_pixel >= 3) ? 2 : 1;

    std::vector<uint8_t> hdr;
    hdr.reserve(pixel_offset);
    // Header: II (little endian), magic 42, IFD offset 8
    hdr.push_back('I');
    hdr.push_back('I');
    appendU16LE(hdr, 42);
    appendU32LE(hdr, ifd_offset);

    appendU16LE(hdr, n_entries);
    appendIfdEntry(hdr, 256, 4, 1, static_cast<uint32_t>(width));
    appendIfdEntry(hdr, 257, 4, 1, static_cast<uint32_t>(height));
    if (multi_chan) {
        appendIfdEntry(hdr, 258, 3, static_cast<uint32_t>(samples_per_pixel), bps_offset);
    } else {
        appendIfdEntry(hdr, 258, 3, 1, static_cast<uint32_t>(bits_per_sample));
    }
    appendIfdEntry(hdr, 259, 3, 1, 1); // Uncompressed
    appendIfdEntry(hdr, 262, 3, 1, photometric);
    appendIfdEntry(hdr, 273, 4, 1, pixel_offset);
    appendIfdEntry(hdr, 277, 3, 1, static_cast<uint32_t>(samples_per_pixel));
    appendIfdEntry(hdr, 278, 4, 1, static_cast<uint32_t>(height));
    appendIfdEntry(hdr, 279, 4, 1, static_cast<uint32_t>(num_bytes));
    appendIfdEntry(hdr, 284, 3, 1, 1); // Chunky
    if (samples_per_pixel == 4) {
        appendIfdEntry(hdr, 338, 3, 1, 2); // Unassociated alpha
    }
    if (multi_chan) {
        appendIfdEntry(hdr, 339, 3, static_cast<uint32_t>(samples_per_pixel), sf_offset);
    } else {
        appendIfdEntry(hdr, 339, 3, 1, static_cast<uint32_t>(sample_format));
    }
    appendU32LE(hdr, 0); // Next IFD = 0
    hdr.insert(hdr.end(), extra_data.begin(), extra_data.end());

    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) {
        err = "Failed to open TIFF file for writing: " + path;
        return false;
    }
    ofs.write(reinterpret_cast<const char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
    ofs.write(reinterpret_cast<const char*>(pixels), static_cast<std::streamsize>(num_bytes));
    if (!ofs.good()) {
        err = "Failed writing TIFF pixel payload: " + path;
        return false;
    }
    return true;
}

} // namespace detail

inline bool writeTiffF32(const std::string& path, const fia::ImageF32& img, std::string& err) {
    return detail::writeTiffRaw(path, img.width, img.height, 1, 32, 3,
                                reinterpret_cast<const uint8_t*>(img.data.data()),
                                img.data.size() * sizeof(float), err);
}

inline bool writeTiffI32(const std::string& path, const fia::LabelImageI32& lbl, std::string& err) {
    return detail::writeTiffRaw(path, lbl.width, lbl.height, 1, 32, 2,
                                reinterpret_cast<const uint8_t*>(lbl.data.data()),
                                lbl.data.size() * sizeof(int32_t), err);
}

inline bool writeTiffU8(const std::string& path, const fia::ImageU8& img, std::string& err) {
    return detail::writeTiffRaw(path, img.width, img.height, img.channels(), 8, 1,
                                img.data.data(), img.data.size(), err);
}

inline bool writeTiffMask(const std::string& path, const fia::MaskU8& mask, std::string& err) {
    std::vector<uint8_t> scaled(mask.size(), 0);
    for (size_t i = 0; i < mask.size(); ++i) scaled[i] = mask.data[i] ? 255 : 0;
    return detail::writeTiffRaw(path, mask.width, mask.height, 1, 8, 1,
                                scaled.data(), scaled.size(), err);
}

inline TiffReadResult readTiffBaseline(const std::string& path) {
    TiffReadResult res;
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) {
        res.error = "Cannot open TIFF file: " + path;
        return res;
    }
    const std::streamsize fsize = ifs.tellg();
    if (fsize < 16) {
        res.error = "File too small to be a valid TIFF: " + path;
        return res;
    }
    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(fsize));
    if (!ifs.read(reinterpret_cast<char*>(buf.data()), fsize)) {
        res.error = "Failed reading TIFF file: " + path;
        return res;
    }

    bool le = true;
    if (buf[0] == 'I' && buf[1] == 'I') le = true;
    else if (buf[0] == 'M' && buf[1] == 'M') le = false;
    else {
        res.error = "Invalid TIFF byte order marker";
        return res;
    }
    if (detail::readU16(buf.data() + 2, le) != 42) {
        res.error = "Not a classic TIFF (magic != 42)";
        return res;
    }
    const uint32_t ifd_off = detail::readU32(buf.data() + 4, le);
    if (ifd_off + 2 > buf.size()) {
        res.error = "Corrupt TIFF IFD offset";
        return res;
    }
    const uint16_t n_entries = detail::readU16(buf.data() + ifd_off, le);

    int compression = 1;
    int planar = 1;
    std::vector<uint32_t> strip_offsets;
    std::vector<uint32_t> strip_counts;

    auto readTagValues = [&](uint16_t type, uint32_t count, const uint8_t* entry_val_ptr) -> std::vector<uint32_t> {
        std::vector<uint32_t> vals;
        const size_t elem_sz = (type == 3) ? 2 : (type == 4 ? 4 : 1);
        const size_t total = static_cast<size_t>(count) * elem_sz;
        const uint8_t* src = entry_val_ptr;
        if (total > 4) {
            const uint32_t off = detail::readU32(entry_val_ptr, le);
            if (off + total > buf.size()) return vals;
            src = buf.data() + off;
        }
        vals.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            if (type == 3) vals.push_back(detail::readU16(src + i * 2, le));
            else if (type == 4) vals.push_back(detail::readU32(src + i * 4, le));
            else vals.push_back(src[i]);
        }
        return vals;
    };

    for (uint16_t i = 0; i < n_entries; ++i) {
        const size_t e_off = static_cast<size_t>(ifd_off) + 2 + static_cast<size_t>(i) * 12;
        if (e_off + 12 > buf.size()) break;
        const uint16_t tag = detail::readU16(buf.data() + e_off, le);
        const uint16_t type = detail::readU16(buf.data() + e_off + 2, le);
        const uint32_t count = detail::readU32(buf.data() + e_off + 4, le);
        const auto vals = readTagValues(type, count, buf.data() + e_off + 8);
        if (vals.empty()) continue;

        switch (tag) {
            case 256: res.width = static_cast<int>(vals[0]); break;
            case 257: res.height = static_cast<int>(vals[0]); break;
            case 258: res.bits_per_sample = static_cast<int>(vals[0]); break;
            case 259: compression = static_cast<int>(vals[0]); break;
            case 273: strip_offsets = vals; break;
            case 277: res.samples_per_pixel = static_cast<int>(vals[0]); break;
            case 279: strip_counts = vals; break;
            case 284: planar = static_cast<int>(vals[0]); break;
            case 339: res.sample_format = static_cast<int>(vals[0]); break;
            default: break;
        }
    }

    if (compression != 1 && compression != 32773) {
        res.error = "Only uncompressed (1) and PackBits (32773) baseline TIFFs are supported by fia_tiff (compression=" +
                    std::to_string(compression) + ")";
        return res;
    }
    if (planar != 1) {
        res.error = "Only chunky (PlanarConfiguration=1) TIFFs are supported";
        return res;
    }
    if (res.width <= 0 || res.height <= 0 || strip_offsets.empty()) {
        res.error = "Missing TIFF geometry or strip data";
        return res;
    }

    const size_t bpp = static_cast<size_t>(res.bits_per_sample / 8);
    const size_t expected = static_cast<size_t>(res.width) * static_cast<size_t>(res.height) *
                            static_cast<size_t>(res.samples_per_pixel) * bpp;
    res.raw_bytes.reserve(expected);

    for (size_t s = 0; s < strip_offsets.size(); ++s) {
        const uint32_t off = strip_offsets[s];
        const size_t cnt = (s < strip_counts.size())
            ? static_cast<size_t>(strip_counts[s])
            : (expected > res.raw_bytes.size() ? expected - res.raw_bytes.size() : 0);
        if (static_cast<size_t>(off) + cnt > buf.size()) {
            res.error = "TIFF strip extends past end of file";
            return res;
        }
        if (compression == 1) {
            res.raw_bytes.insert(res.raw_bytes.end(), buf.begin() + off, buf.begin() + off + cnt);
        } else {
            // TIFF 6.0 PackBits (compression == 32773) RLE decode per strip
            const uint8_t* sp = buf.data() + off;
            size_t pos = 0;
            while (pos < cnt && res.raw_bytes.size() < expected) {
                const int8_t n = static_cast<int8_t>(sp[pos++]);
                if (n >= 0) {
                    const size_t lit = static_cast<size_t>(n) + 1;
                    if (pos + lit > cnt) break;
                    res.raw_bytes.insert(res.raw_bytes.end(), sp + pos, sp + pos + lit);
                    pos += lit;
                } else if (n != -128) {
                    const size_t rep = static_cast<size_t>(1 - static_cast<int>(n));
                    if (pos >= cnt) break;
                    const uint8_t val = sp[pos++];
                    res.raw_bytes.insert(res.raw_bytes.end(), rep, val);
                }
            }
        }
    }

    if (res.raw_bytes.size() < expected) {
        res.error = "Incomplete TIFF pixel data";
        return res;
    }
    res.raw_bytes.resize(expected);

    // Byte-swap multi-byte samples if file is big-endian (host is little-endian on x86/arm64)
    if (!le && bpp > 1) {
        for (size_t i = 0; i < res.raw_bytes.size(); i += bpp) {
            std::reverse(res.raw_bytes.begin() + i, res.raw_bytes.begin() + i + bpp);
        }
    }

    res.ok = true;
    return res;
}

} // namespace fia_r
