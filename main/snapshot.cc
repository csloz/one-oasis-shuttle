// /snapshot endpoint: serve the current display canvas as a PNG.
//
// The canvas is the panel's raw 2 bpp DTM1 layout (4 px/byte, leftmost
// pixel in bits 7-6), which matches PNG's MSB-first sample order — so
// scanlines go into a palette-mode PNG (bit depth 2) verbatim. IDAT uses
// stored (uncompressed) deflate blocks: no zlib dependency, ~30 kB on the
// wire, instant to generate.

#include "snapshot.h"

#include <stddef.h>
#include <stdint.h>
#include <string>

#include "esp_http_server.h"
#include "esp_log.h"
#include "shuttle_display.h"

namespace {

constexpr const char* kTag = "shuttle.snapshot";

// Running CRC-32 (IEEE 802.3, reflected poly 0xEDB88320); bitwise on
// purpose — the image is small and this avoids a table or a dependency.
uint32_t Crc32Update(uint32_t crc, const void* data, size_t len) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    while (len--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) {
            crc = (crc & 1) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return crc;
}

uint32_t Adler32(const uint8_t* data, size_t len) {
    uint32_t s1 = 1;
    uint32_t s2 = 0;
    for (size_t i = 0; i < len; i++) {
        s1 = (s1 + data[i]) % 65521;
        s2 = (s2 + s1) % 65521;
    }
    return (s2 << 16) | s1;
}

void PngPutU32(std::string* out, uint32_t v) {
    out->push_back(static_cast<char>((v >> 24) & 0xFF));
    out->push_back(static_cast<char>((v >> 16) & 0xFF));
    out->push_back(static_cast<char>((v >> 8) & 0xFF));
    out->push_back(static_cast<char>(v & 0xFF));
}

// Append a PNG chunk: length, type, data, then CRC over type+data.
void PngChunk(std::string* out, const char type[4], const std::string& data) {
    PngPutU32(out, static_cast<uint32_t>(data.size()));
    const size_t mark = out->size();
    out->append(type, 4);
    out->append(data);
    const uint32_t crc = Crc32Update(0xFFFFFFFFu, out->data() + mark,
                                     out->size() - mark) ^
                        0xFFFFFFFFu;
    PngPutU32(out, crc);
}

std::string EncodeCanvasPng(const uint8_t* canvas) {
    constexpr int kW = ColorCanvas::kWidth;
    constexpr int kH = ColorCanvas::kHeight;
    constexpr int kStride = ColorCanvas::kStride;

    // Raw IDAT payload: one filter byte (0 = None) + the row verbatim.
    std::string raw;
    raw.reserve(static_cast<size_t>(kH) * (kStride + 1));
    for (int y = 0; y < kH; y++) {
        raw.push_back('\0');
        raw.append(reinterpret_cast<const char*>(
                       canvas + static_cast<size_t>(y) * kStride),
                   static_cast<size_t>(kStride));
    }
    // 400x300 @ 2 bpp -> 30300 B raw: fits one stored deflate block
    // (65535 B limit per block).

    std::string png;
    static const char kSig[8] = {
        static_cast<char>(0x89), 'P', 'N', 'G',
        static_cast<char>(0x0D), static_cast<char>(0x0A),
        static_cast<char>(0x1A), static_cast<char>(0x0A)};
    png.append(kSig, sizeof(kSig));

    std::string ihdr;
    PngPutU32(&ihdr, static_cast<uint32_t>(kW));
    PngPutU32(&ihdr, static_cast<uint32_t>(kH));
    ihdr.push_back('\x02');  // bit depth: 2
    ihdr.push_back('\x03');  // colour type: palette
    ihdr.push_back('\x00');  // compression: deflate
    ihdr.push_back('\x00');  // filter method: adaptive
    ihdr.push_back('\x00');  // interlace: none
    PngChunk(&png, "IHDR", ihdr);

    // PLTE indexed by the panel colour codes: 0=black 1=white 2=yellow
    // 3=red.
    static const uint8_t kPlte[12] = {
        0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xCC, 0x00, 0xC0, 0x39,
        0x2B};
    PngChunk(&png, "PLTE", std::string(reinterpret_cast<const char*>(kPlte),
                                       sizeof(kPlte)));

    std::string idat;
    idat.push_back('\x78');  // zlib header: deflate, 32 KiB window
    idat.push_back('\x01');
    const uint32_t raw_len = static_cast<uint32_t>(raw.size());
    idat.push_back('\x01');  // BFINAL=1, BTYPE=00 (stored block)
    idat.push_back(static_cast<char>(raw_len & 0xFF));
    idat.push_back(static_cast<char>((raw_len >> 8) & 0xFF));
    const uint32_t nlen = (~raw_len) & 0xFFFFu;
    idat.push_back(static_cast<char>(nlen & 0xFF));
    idat.push_back(static_cast<char>((nlen >> 8) & 0xFF));
    idat.append(raw);
    const uint32_t adler =
        Adler32(reinterpret_cast<const uint8_t*>(raw.data()), raw.size());
    idat.push_back(static_cast<char>((adler >> 24) & 0xFF));
    idat.push_back(static_cast<char>((adler >> 16) & 0xFF));
    idat.push_back(static_cast<char>((adler >> 8) & 0xFF));
    idat.push_back(static_cast<char>(adler & 0xFF));
    PngChunk(&png, "IDAT", idat);
    PngChunk(&png, "IEND", std::string());
    return png;
}

esp_err_t HandlerSnapshot(httpd_req_t* req) {
    const uint8_t* canvas = ShuttleDisplayCanvas();
    if (canvas == nullptr) {
        // IDF 6.x httpd has no 503 code; 500 + message says it all.
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                            "display not rendered yet");
        return ESP_OK;
    }
    const std::string png = EncodeCanvasPng(canvas);
    httpd_resp_set_type(req, "image/png");
    return httpd_resp_send(req, png.c_str(),
                           static_cast<ssize_t>(png.size()));
}

}  // namespace

void ShuttleSnapshotRegister(httpd_handle_t server) {
    const httpd_uri_t snapshot_uri = {"/snapshot", HTTP_GET, HandlerSnapshot,
                                      nullptr};
    if (httpd_register_uri_handler(server, &snapshot_uri) != ESP_OK) {
        ESP_LOGE(kTag, "failed to register /snapshot");
    }
}