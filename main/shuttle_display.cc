#include "shuttle_display.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "version.h"
#include "zectrix_ascii_font_8x16.h"

namespace {

constexpr const char* kTag = "shuttle.disp";

// Layout constants (400x300 panel).
constexpr int kBannerH = 60;     // yellow/black/red hero band
constexpr int kHeaderY = 60;     // black route strip
constexpr int kHeaderH = 24;
constexpr int kGridY = 88;       // timetable grid top (route-name header row)
constexpr int kRowH = 19;        // per-row cell pitch
constexpr int kGridCols = 3;     // one column per route (panel shows 3)
constexpr int kColX[kGridCols] = {10, 142, 274};
constexpr int kColW = 124;
constexpr int kGridMaxRows = 8;  // departure rows under each route header
constexpr int kFootnoteY = 262;
constexpr int kDividerY = 278;
constexpr int kStatusY = 281;

ColorCanvas* g_canvas = nullptr;
zectrix_epd_handle_t g_epd = nullptr;
bool g_flip = false;

uint8_t RevBits2bpp(uint8_t b) {
    return static_cast<uint8_t>(((b & 0xFC) >> 6) | ((b & 0x30) >> 2) |
                                ((b & 0x0C) << 2) | ((b & 0x03) << 6));
}

// 180-degree rotation of the packed 2bpp frame, in place: reverse the byte
// stream AND reverse the 2-bit code order per byte, so pixel (x, y) lands at
// (W-1-x, H-1-y). Same math note4-bus uses for its gray4 flip.
void RotateFrame2bpp180(uint8_t* frame) {
    const size_t n = ColorCanvas::kBytes;
    for (size_t i = 0; i < n / 2; i++) {
        const uint8_t tmp = RevBits2bpp(frame[i]);
        frame[i] = RevBits2bpp(frame[n - 1 - i]);
        frame[n - 1 - i] = tmp;
    }
}

// Largest text scale (<= max_scale) whose width fits max_w (panel lesson:
// never paint data-derived strings at a fixed scale — they overflow).
int FitScale(const char* s, int max_scale, int max_w) {
    int sc = max_scale;
    while (sc > 1 && g_canvas->TextWidth(s, sc) > max_w) {
        sc--;
    }
    return sc;
}

// Night mode: nothing left today and the next service is a future day —
// the board shows that day's schedule, then deep-sleeps until its first bus
// (see NightSleepIfDue in shuttle_main.cc).
bool NightMode(const BoardState& st) {
    return !st.next.found_today && st.next.found_future;
}

void RenderBanner(const BoardState& st) {
    ColorCanvas& c = *g_canvas;
    const bool ok = st.next.found_today;
    const bool future = st.next.found_future;

    if (!ok && !future) {
        c.FillRect(0, 0, ColorCanvas::kWidth, kBannerH, S_RED);
        c.TextCentered(8, "SCHEDULE UNAVAILABLE", 1, S_WHITE);
        c.TextCentered(32, "CHECK CONFIG AT THE WEB PORTAL", 1, S_WHITE);
        return;
    }

    c.FillRect(0, 0, ColorCanvas::kWidth, kBannerH, S_YELLOW);
    if (ok) {
        c.Text(10, 6, "NEXT FROM ONE OASIS", 1, S_BLACK);
        char time_str[12];
        ScheduleMinuteString(st.next.minute, time_str, sizeof(time_str));
        char big[24];
        std::snprintf(big, sizeof(big), "%s %s", time_str,
                      ScheduleRouteName(st.next.route_index));
        c.Text(10, 24, big, FitScale(big, 2, 240), S_BLACK);

        char right[40];
        if (st.next.minutes_until <= 0) {
            std::snprintf(right, sizeof(right), "BOARDING NOW");
        } else if (st.next.minutes_until == 1) {
            std::snprintf(right, sizeof(right), "IN 1 MIN");
        } else {
            std::snprintf(right, sizeof(right), "IN %d MIN",
                          st.next.minutes_until);
        }
        c.TextRight(392, 28, right, 1, S_BLACK);
        if (st.next.then_minute >= 0) {
            char then_str[12];
            ScheduleMinuteString(st.next.then_minute, then_str,
                                 sizeof(then_str));
            char then_line[40];
            std::snprintf(then_line, sizeof(then_line), "THEN %s %s",
                          then_str,
                          ScheduleRouteName(st.next.then_route_index));
            c.TextRight(392, 44, then_line, 1, S_BLACK);
        }
    } else {
        // Nothing left today: point at the first service of a future day.
        c.Text(10, 6, "NO MORE SERVICE TODAY", 1, S_BLACK);
        char first_str[12];
        ScheduleMinuteString(st.next.future_minute, first_str,
                             sizeof(first_str));
        char line[56];
        const char* rname = ScheduleRouteName(st.next.future_route_index);
        if (st.next.days_ahead == 1) {
            std::snprintf(line, sizeof(line), "FIRST %s %s TOMORROW",
                          first_str, rname);
        } else {
            std::snprintf(line, sizeof(line), "FIRST %s %s IN %d DAYS",
                          first_str, rname, st.next.days_ahead);
        }
        c.Text(10, 24, line, FitScale(line, 2, 380), S_BLACK);
    }
}

void RenderHeader(const BoardState& st) {
    ColorCanvas& c = *g_canvas;
    c.FillRect(0, kHeaderY, ColorCanvas::kWidth, kHeaderH, S_BLACK);
    c.Text(8, kHeaderY + 4, "ALL ROUTES FROM ONE OASIS", 1, S_WHITE);
    if (st.time_valid) {
        char right[40];
        if (NightMode(st)) {
            // Night board: the columns show the next service day — label
            // the header with that day instead of the stale clock.
            struct tm future = st.now;
            future.tm_mday += st.next.days_ahead;
            mktime(&future);
            std::strftime(right, sizeof(right), "%a %d %b", &future);
        } else {
            std::snprintf(right, sizeof(right), "%s %s", st.time_str,
                          st.date_str);
        }
        c.TextRight(392, kHeaderY + 4, right, 1, S_WHITE);
    } else {
        c.TextRight(392, kHeaderY + 4, "NO TIME SYNC", 1, S_YELLOW);
    }
}

void RenderGrid(const BoardState& st) {
    ColorCanvas& c = *g_canvas;
    const int routes = ScheduleRouteCount();
    if (routes > kGridCols) {
        ESP_LOGW(kTag, "%d routes loaded; panel shows %d columns", routes,
                 kGridCols);
    }
    const int shown = std::min(routes, kGridCols);
    const bool night = NightMode(st);
    for (int r = 0; r < shown; r++) {
        const int x = kColX[r];
        // Route-name header: yellow bar, black text.
        c.FillRect(x - 4, kGridY - 2, kColW, kRowH - 1, S_YELLOW);
        c.Text(x, kGridY, ScheduleRouteName(r), 1, S_BLACK);

        // Remaining departures today — or, at night, the next service
        // day's runs (the board sleeps until its first bus).
        ShuttleDeparture ups[kGridMaxRows];
        int n = 0;
        if (night) {
            ScheduleComputeDayAhead(r, &st.now, st.next.days_ahead, ups,
                                    kGridMaxRows, &n);
        } else {
            ScheduleComputeUpcoming(r, &st.now, ups, kGridMaxRows, &n);
        }
        for (int i = 0; i < n; i++) {
            const int y = kGridY + (i + 1) * kRowH;
            const ShuttleDeparture& d = ups[i];

            char time_str[12];
            ScheduleMinuteString(d.minute, time_str, sizeof(time_str));

            // Highlight the overall next bus (by night, the future first
            // bus). Match by minute: the upcoming list skips runs that
            // already left, so indices differ from the full-day schedule.
            const bool hl =
                night
                    ? (r == st.next.future_route_index &&
                       d.minute == st.next.future_minute)
                    : (st.next.found_today && r == st.next.route_index &&
                       d.minute == st.next.minute);
            if (hl) {
                c.FillRect(x - 4, y - 2, kColW, kRowH - 1, S_YELLOW);
            }
            int cursor = x;
            c.Text(cursor, y, time_str, 1, S_BLACK);
            cursor += c.TextWidth(time_str, 1) + 6;
            if (d.code[0] != '\0') {
                c.Text(cursor, y, d.code, 1, S_BLACK);
                cursor += c.TextWidth(d.code, 1) + 4;
            }
            if (d.flags != 0) {
                c.Text(cursor, y, "*", 1, S_RED);
            }
        }
        if (n == 0) {
            c.Text(x, kGridY + kRowH,
                   night ? "NO SERVICE" : "NO MORE TODAY", 1, S_BLACK);
        }
    }
}

void RenderFooter(const BoardState& st) {
    ColorCanvas& c = *g_canvas;
    c.Text(8, kFootnoteY, "*SPECIALS 07:15 07:20 21:30: ONE-WAY ONLY", 1,
           S_RED);
    c.HLine(0, kDividerY, ColorCanvas::kWidth, S_BLACK);

    char left[64];
    if (st.wifi && st.ip[0] != '\0') {
        std::snprintf(left, sizeof(left), "IP %s", st.ip);
    } else {
        std::snprintf(left, sizeof(left), "WIFI DOWN");
    }
    if (st.pwr.valid) {
        char batt[16];
        if (st.pwr.full) {
            std::snprintf(batt, sizeof(batt), " BAT %u%%F", st.pwr.percent);
        } else if (st.pwr.charging) {
            std::snprintf(batt, sizeof(batt), " BAT %u%%+", st.pwr.percent);
        } else {
            std::snprintf(batt, sizeof(batt), " BAT %u%%", st.pwr.percent);
        }
        std::strncat(left, batt, sizeof(left) - strlen(left) - 1);
    }
    c.Text(8, kStatusY, left, FitScale(left, 1, 220), S_BLACK);

    char right[40];
    std::snprintf(right, sizeof(right), "UPD %s  v%s", st.updated_str,
                  SHUTTLE_VERSION);
    c.TextRight(392, kStatusY, right, 1, S_BLACK);
}

}  // namespace

// ---------- ColorCanvas ----------

ColorCanvas::ColorCanvas() {
    px_ = static_cast<uint8_t*>(heap_caps_malloc(kBytes, MALLOC_CAP_8BIT));
    if (px_ == nullptr) {
        ESP_LOGE(kTag, "canvas alloc failed (%zu bytes)", kBytes);
        return;
    }
    Clear(S_WHITE);
}

ColorCanvas::~ColorCanvas() {
    if (px_ != nullptr) {
        heap_caps_free(px_);
    }
}

void ColorCanvas::Clear(uint8_t code) {
    if (px_ == nullptr) return;
    // Uniform fill: every 2-bit slot holds the code -> byte = code * 0x55
    // (0x00 black, 0x55 white, 0xAA yellow, 0xFF red — matches the panel's
    // DTM1 encoding; the driver's OTP-white base uses the same 0x55).
    const uint8_t pattern = static_cast<uint8_t>((code & 3) * 0x55);
    std::memset(px_, pattern, kBytes);
}

void ColorCanvas::Pixel(int x, int y, uint8_t code) {
    if (px_ == nullptr || x < 0 || x >= kWidth || y < 0 || y >= kHeight) {
        return;
    }
    uint8_t& byte = px_[static_cast<size_t>(y) * kStride + x / 4];
    const uint8_t shift = static_cast<uint8_t>(6 - 2 * (x % 4));
    byte = static_cast<uint8_t>(((byte & ~(0x03u << shift)) |
                                ((code & 3) << shift)));
}

void ColorCanvas::FillRect(int x, int y, int width, int height,
                           uint8_t code) {
    const int left = std::max(0, x);
    const int top = std::max(0, y);
    const int right = std::min(kWidth, x + width);
    const int bottom = std::min(kHeight, y + height);
    if (px_ == nullptr) return;
    for (int py = top; py < bottom; ++py) {
        uint8_t* row = px_ + static_cast<size_t>(py) * kStride;
        for (int px = left; px < right; ++px) {
            const uint8_t shift = static_cast<uint8_t>(6 - 2 * (px % 4));
            row[px / 4] = static_cast<uint8_t>((row[px / 4] & ~(0x03u << shift)) |
                                               ((code & 3) << shift));
        }
    }
}

void ColorCanvas::HLine(int x, int y, int width, uint8_t code) {
    FillRect(x, y, width, 1, code);
}

void ColorCanvas::Text(int x, int y, const char* text, int scale,
                       uint8_t code) {
    if (text == nullptr || scale <= 0 || px_ == nullptr) {
        return;
    }
    int cursor_x = x;
    for (const unsigned char* cursor =
             reinterpret_cast<const unsigned char*>(text);
         *cursor != '\0'; ++cursor) {
        unsigned char ch = *cursor;
        if (ch < 0x20 || ch > 0x7e) {
            ch = '?';
        }
        const size_t gi = ch - 0x20;
        const uint16_t* glyph = kZectrixAsciiFont8x16[gi];
        const int glyph_width = kZectrixAsciiFontWidths[gi];
        for (int row = 0; row < 16; ++row) {
            for (int column = 0; column < glyph_width; ++column) {
                if ((glyph[row] & (1U << (15 - column))) != 0) {
                    FillRect(cursor_x + column * scale, y + row * scale,
                             scale, scale, code);
                }
            }
        }
        cursor_x += glyph_width * scale;
    }
}

int ColorCanvas::TextWidth(const char* text, int scale) const {
    if (text == nullptr) return 0;
    int width = 0;
    for (const unsigned char* cursor =
             reinterpret_cast<const unsigned char*>(text);
         *cursor != '\0'; ++cursor) {
        unsigned char ch = *cursor;
        if (ch < 0x20 || ch > 0x7e) {
            ch = '?';
        }
        width += kZectrixAsciiFontWidths[ch - 0x20];
    }
    return width * scale;
}

void ColorCanvas::TextRight(int right_x, int y, const char* text, int scale,
                            uint8_t code) {
    Text(right_x - TextWidth(text, scale), y, text, scale, code);
}

void ColorCanvas::TextCentered(int y, const char* text, int scale,
                               uint8_t code) {
    Text((kWidth - TextWidth(text, scale)) / 2, y, text, scale, code);
}

// ---------- board ----------

void ShuttleDisplayInit(zectrix_epd_handle_t epd) {
    g_epd = epd;
    if (g_canvas == nullptr) {
        g_canvas = new ColorCanvas();
    }
}

void ShuttleDisplaySetFlip(bool flip) {
    g_flip = flip;
}

void ShuttleRenderBoard(const BoardState& state) {
    if (g_canvas == nullptr || !g_canvas->valid()) {
        return;
    }
    g_canvas->Clear(S_WHITE);
    RenderBanner(state);
    RenderHeader(state);
    RenderGrid(state);
    RenderFooter(state);
}

esp_err_t ShuttleDisplayPaint() {
    if (g_epd == nullptr || g_canvas == nullptr || !g_canvas->valid()) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t* frame = g_canvas->data();
    if (g_flip) {
        RotateFrame2bpp180(frame);
    }
    const int64_t t0 = esp_timer_get_time();
    const esp_err_t err = zectrix_epd_refresh_full_4color_2bpp(
        g_epd, frame, ColorCanvas::kBytes);
    ESP_LOGI(kTag, "4-color full refresh: %lld ms (%s)%s",
             static_cast<long long>((esp_timer_get_time() - t0) / 1000),
             err == ESP_OK ? "ok" : esp_err_to_name(err),
             g_flip ? " [flipped]" : "");
    return err;
}

void ShuttleRenderSplash(const char* line1, const char* line2,
                         const char* line3) {
    if (g_canvas == nullptr || !g_canvas->valid()) {
        return;
    }
    ColorCanvas& c = *g_canvas;
    c.Clear(S_WHITE);
    c.FillRect(0, 0, ColorCanvas::kWidth, 64, S_BLACK);
    c.TextCentered(22, line1, FitScale(line1, 2, 376), S_WHITE);
    if (line2 != nullptr && line2[0] != '\0') {
        c.TextCentered(110, line2, FitScale(line2, 2, 376), S_BLACK);
    }
    if (line3 != nullptr && line3[0] != '\0') {
        c.TextCentered(150, line3, 1, S_BLACK);
    }
    c.TextCentered(270, "v" SHUTTLE_VERSION, 1, S_BLACK);
}

const uint8_t* ShuttleDisplayCanvas() {
    if (g_canvas == nullptr || !g_canvas->valid()) {
        return nullptr;
    }
    return g_canvas->data();
}
