// Standalone, resource-limited Image Gallery decoder. No daemon linkage.
#include <libheif/heif.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <jpeglib.h>

namespace {
constexpr int MaxSide = 16384;
constexpr std::int64_t MaxPixels = 64000000;
constexpr int PreviewSide = 896;
constexpr unsigned long MaxOutput = 256 * 1024;
constexpr int FullscreenSide = 3840;
constexpr unsigned long FullscreenOutput = 2 * 1024 * 1024;

bool validSize(int width, int height) {
    return width > 0 && height > 0 && width <= MaxSide && height <= MaxSide &&
        static_cast<std::int64_t>(width) * height <= MaxPixels;
}
bool ok(const char* operation, heif_error error) {
    if (error.code == heif_error_Ok) return true;
    std::fprintf(stderr, "HEIF %s failed: code=%d subcode=%d message=%s\n",
                 operation, static_cast<int>(error.code),
                 static_cast<int>(error.subcode), error.message ? error.message : "unknown");
    return false;
}
}

int main(int argc, char** argv) {
    const bool fullscreen = argc == 3 && std::strcmp(argv[2], "--fullscreen") == 0;
    if (argc != 2 && !fullscreen) return 1;
    const int side = fullscreen ? FullscreenSide : PreviewSide;
    const unsigned long outputBudget = fullscreen ? FullscreenOutput : MaxOutput;
    // Explicitly initialize the library so dynamically packaged decoder
    // plugins are loaded as well as built-in codecs.
    if (!ok("init", heif_init(nullptr))) return 1;
    struct LibraryLifetime { ~LibraryLifetime() { heif_deinit(); } } library;
    if (std::strcmp(argv[1], "--decoder-info") == 0) {
        std::printf("LIBHEIF_VERSION=%s\nHEVC_DECODER=%s\n",
                    heif_get_version(),
                    heif_have_decoder_for_format(heif_compression_HEVC)
                        ? "AVAILABLE" : "UNAVAILABLE");
        return 0;
    }
    std::unique_ptr<heif_context, decltype(&heif_context_free)> context(
        heif_context_alloc(), heif_context_free);
    if (!context) return 1;
    heif_context_set_maximum_image_size_limit(context.get(), MaxSide);
    heif_context_set_max_decoding_threads(context.get(), 1);
    if (!ok("read", heif_context_read_from_file(context.get(), argv[1], nullptr))) return 1;
    heif_image_handle* rawHandle = nullptr;
    if (!ok("primary image", heif_context_get_primary_image_handle(context.get(), &rawHandle))) return 1;
    std::unique_ptr<heif_image_handle, decltype(&heif_image_handle_release)> handle(
        rawHandle, heif_image_handle_release);
    if (!validSize(heif_image_handle_get_width(handle.get()),
                   heif_image_handle_get_height(handle.get()))) return 1;
    heif_image* rawImage = nullptr;
    // Decode the primary image, including its grid and rotation/mirroring
    // transforms. Never enumerate auxiliary images or expose metadata.
    if (!ok("decode", heif_decode_image(handle.get(), &rawImage, heif_colorspace_RGB,
                              heif_chroma_interleaved_RGB, nullptr))) return 1;
    std::unique_ptr<heif_image, decltype(&heif_image_release)> image(rawImage, heif_image_release);
    int width = heif_image_get_width(image.get(), heif_channel_interleaved);
    int height = heif_image_get_height(image.get(), heif_channel_interleaved);
    if (!validSize(width, height)) return 1;
    const int longest = std::max(width, height);
    if (longest > side) {
        width = std::max(1, width * side / longest);
        height = std::max(1, height * side / longest);
        heif_image* scaled = nullptr;
        if (!ok("scale", heif_image_scale_image(image.get(), &scaled, width, height, nullptr))) return 1;
        image.reset(scaled);
    }
    int stride = 0;
    const auto* pixels = heif_image_get_plane_readonly(image.get(), heif_channel_interleaved, &stride);
    if (!pixels || stride < width * 3) return 1;
    // The helper runs in a separate process with CPU, memory, wall-clock
    // and output limits. Emit exactly one bounded JPEG, without metadata.
    for (int quality : {90, 80, 65, 50, 35}) {
        if (!fullscreen && quality == 90) continue;
        jpeg_compress_struct jpeg{};
        jpeg_error_mgr errors{};
        jpeg.err = jpeg_std_error(&errors);
        jpeg_create_compress(&jpeg);
        unsigned char* output = nullptr;
        unsigned long bytes = 0;
        jpeg_mem_dest(&jpeg, &output, &bytes);
        jpeg.image_width = width;
        jpeg.image_height = height;
        jpeg.input_components = 3;
        jpeg.in_color_space = JCS_RGB;
        jpeg_set_defaults(&jpeg);
        jpeg_set_quality(&jpeg, quality, TRUE);
        jpeg_start_compress(&jpeg, TRUE);
        while (jpeg.next_scanline < jpeg.image_height) {
            JSAMPROW row = const_cast<JSAMPROW>(pixels +
                static_cast<std::size_t>(jpeg.next_scanline) * stride);
            jpeg_write_scanlines(&jpeg, &row, 1);
        }
        jpeg_finish_compress(&jpeg);
        jpeg_destroy_compress(&jpeg);
        std::unique_ptr<unsigned char, decltype(&std::free)> buffer(output, std::free);
        if (bytes > 0 && bytes <= outputBudget)
            return std::fwrite(buffer.get(), 1, bytes, stdout) == bytes &&
                std::fflush(stdout) == 0 ? 0 : 1;
    }
    return 1;
}
