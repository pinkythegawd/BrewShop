// BrewShop - image_decode.cpp
// Shared PNG/JPEG -> linear RGBA8888 decoder.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#include "image_decode.hpp"

#include "logger.hpp"

#include <csetjmp>
#include <cstring>

#include <png.h>
#include <jpeglib.h>

namespace bsw {

namespace {

// ---- libpng ----------------------------------------------------------------

struct PngIo {
    const uint8_t* data;
    size_t size;
    size_t pos;
};

void PngReadFn(png_structp png, png_bytep dst, png_size_t count)
{
    PngIo* io = (PngIo*)png_get_io_ptr(png);
    if (!io || io->pos + count > io->size) {
        png_error(png, "truncated PNG");
        return;
    }
    memcpy(dst, io->data + io->pos, count);
    io->pos += count;
}

void PngErrorFn(png_structp, png_const_charp msg)
{
    Logger::Error("libpng: %s", msg);
}

void PngWarnFn(png_structp, png_const_charp) {}

bool DecodePng(const std::vector<uint8_t>& data, u32* outW, u32* outH,
               std::vector<uint8_t>* outRgba)
{
    if (data.size() < 8 || png_sig_cmp(data.data(), 0, 8) != 0)
        return false;

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png)
        return false;
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_read_struct(&png, nullptr, nullptr);
        return false;
    }

    PngIo io{data.data(), data.size(), 0};

    if (setjmp(png_jmpbuf(png))) { // NOLINT(cert-env33-c)
        png_destroy_read_struct(&png, &info, nullptr);
        return false;
    }

    png_set_error_fn(png, nullptr, PngErrorFn, PngWarnFn);
    png_set_read_fn(png, &io, PngReadFn);
    png_read_info(png, info);

    png_uint_32 w = png_get_image_width(png, info);
    png_uint_32 h = png_get_image_height(png, info);
    if (w == 0 || h == 0 || w > 512 || h > 512) {
        png_destroy_read_struct(&png, &info, nullptr);
        Logger::Error("PNG dimensions rejected (%ux%u)", (unsigned)w, (unsigned)h);
        return false;
    }

    // Normalize every colour type into 8-bit RGBA.
    png_byte colorType = png_get_color_type(png, info);
    png_byte bitDepth = png_get_bit_depth(png, info);
    if (colorType == PNG_COLOR_TYPE_PALETTE)
        png_set_palette_to_rgb(png);
    if (colorType == PNG_COLOR_TYPE_GRAY && bitDepth < 8)
        png_set_expand(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS))
        png_set_tRNS_to_alpha(png);
    if (bitDepth == 16)
        png_set_strip_16(png);
    if (colorType == PNG_COLOR_TYPE_RGB || colorType == PNG_COLOR_TYPE_GRAY)
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER);
    if (colorType == PNG_COLOR_TYPE_GRAY)
        png_set_gray_to_rgb(png);
    png_read_update_info(png, info);

    if (png_get_rowbytes(png, info) != (size_t)w * 4) {
        png_destroy_read_struct(&png, &info, nullptr);
        Logger::Error("PNG: unexpected row layout after transforms");
        return false;
    }

    outRgba->assign((size_t)w * 4 * h, 0);
    png_bytep row = (png_bytep)outRgba->data();

    for (png_uint_32 y = 0; y < h; ++y) {
        // Read each row directly into its slot of the linear RGBA buffer.
        png_read_row(png, row, nullptr);
        row += (size_t)w * 4;
    }
    png_read_end(png, info);
    png_destroy_read_struct(&png, &info, nullptr);

    *outW = (u32)w;
    *outH = (u32)h;
    return true;
}

// ---- libjpeg ---------------------------------------------------------------

struct JpegErrorMgr {
    struct jpeg_error_mgr pub;
    jmp_buf env;
};

void JpegErrorExit(j_common_ptr info)
{
    JpegErrorMgr* err = (JpegErrorMgr*)info->err;
    char msg[JMSG_LENGTH_MAX];
    (*info->err->format_message)(info, msg);
    Logger::Error("libjpeg: %s", msg);
    longjmp(err->env, 1); // NOLINT(cert-env33-c)
}

bool DecodeJpeg(const std::vector<uint8_t>& data, u32* outW, u32* outH,
                std::vector<uint8_t>* outRgba)
{
    jpeg_decompress_struct cinfo{};
    JpegErrorMgr jerr{};

    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = JpegErrorExit;

    if (setjmp(jerr.env)) { // NOLINT(cert-env33-c)
        jpeg_destroy_decompress(&cinfo);
        return false;
    }

    jpeg_create_decompress(&cinfo);
    jpeg_mem_src(&cinfo, const_cast<unsigned char*>(data.data()),
                 (unsigned long)data.size());
    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }
    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);

    if (cinfo.output_width == 0 || cinfo.output_width > 512 ||
        cinfo.output_height == 0 || cinfo.output_height > 512) {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }

    const u32 w = cinfo.output_width;
    const u32 h = cinfo.output_height;
    outRgba->assign((size_t)w * 4 * h, 0xFF);

    std::vector<uint8_t> row((size_t)w * 3);
    while (cinfo.output_scanline < cinfo.output_height) {
        uint8_t* rows[1] = { row.data() };
        jpeg_read_scanlines(&cinfo, rows, 1);
        uint32_t y = cinfo.output_scanline - 1;
        uint8_t* dst = outRgba->data() + ((size_t)y * w) * 4;
        for (u32 x = 0; x < w; ++x) {
            dst[x * 4 + 0] = row[x * 3 + 0];
            dst[x * 4 + 1] = row[x * 3 + 1];
            dst[x * 4 + 2] = row[x * 3 + 2];
            dst[x * 4 + 3] = 0xFF;
        }
    }

    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);

    *outW = w;
    *outH = h;
    return true;
}

} // namespace

bool DecodeImage(const std::vector<uint8_t>& data, u32* outW, u32* outH,
                 std::vector<uint8_t>* outRgba)
{
    if (data.size() >= 8 && png_sig_cmp(data.data(), 0, 8) == 0)
        return DecodePng(data, outW, outH, outRgba);
    if (data.size() >= 2 && data[0] == 0xFF && data[1] == 0xD8)
        return DecodeJpeg(data, outW, outH, outRgba);
    Logger::Error("Unsupported image format (expected PNG or JPEG)");
    return false;
}

} // namespace bsw
