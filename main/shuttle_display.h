// 4-color (BWRY) display for the NOTE4C: a 2bpp color canvas + the shuttle
// board layout, painted through zectrix_epd_refresh_full_4color_2bpp.
#pragma once

#include <cstddef>
#include <cstdint>
#include <time.h>

#include "esp_err.h"
#include "shuttle_power.h"
#include "shuttle_schedule.h"
#include "zectrix_epd.h"

// Panel color codes (SSD2683 2bpp BWRY): 00=black 01=white 10=yellow 11=red.
enum ShuttleColor : uint8_t {
    S_BLACK = 0,
    S_WHITE = 1,
    S_YELLOW = 2,
    S_RED = 3,
};

// 400x300 canvas, 2 bits per pixel, 4 pixels per byte, leftmost pixel in
// bits 7-6 — the panel's DTM1 layout verbatim (no conversion at refresh).
class ColorCanvas {
public:
    static constexpr int kWidth = 400;
    static constexpr int kHeight = 300;
    static constexpr int kStride = 100;  // 400 px * 2 bpp / 8
    static constexpr size_t kBytes = static_cast<size_t>(kStride) * kHeight;

    ColorCanvas();
    ~ColorCanvas();
    ColorCanvas(const ColorCanvas&) = delete;
    ColorCanvas& operator=(const ColorCanvas&) = delete;

    bool valid() const { return px_ != nullptr; }
    uint8_t* data() { return px_; }
    const uint8_t* data() const { return px_; }

    void Clear(uint8_t code = S_WHITE);
    void Pixel(int x, int y, uint8_t code);
    void FillRect(int x, int y, int width, int height, uint8_t code);
    void HLine(int x, int y, int width, uint8_t code);
    void Text(int x, int y, const char* text, int scale, uint8_t code);
    void TextRight(int right_x, int y, const char* text, int scale,
                   uint8_t code);
    void TextCentered(int y, const char* text, int scale, uint8_t code);
    int TextWidth(const char* text, int scale) const;

private:
    uint8_t* px_ = nullptr;
};

struct BoardState {
    bool time_valid = false;
    char time_str[12] = "--:--";  // "09:42"
    char date_str[20] = "";       // "Sat 19 Dec"
    struct tm now = {};           // local time the schedule math used
    ScheduleNext next;
    char ip[24] = "";
    bool wifi = false;
    ShuttlePowerState pwr;
    char updated_str[8] = "--:--";
};

void ShuttleDisplayInit(zectrix_epd_handle_t epd);
void ShuttleDisplaySetFlip(bool flip);

// Draw the board into the internal canvas (no panel traffic).
void ShuttleRenderBoard(const BoardState& state);
// Push the canvas to the panel: one 4-color full refresh (>10 s, ends in
// deep sleep with the image retained). Applies the 180° flip when set.
esp_err_t ShuttleDisplayPaint();

// Boot/status screens.
void ShuttleRenderSplash(const char* line1, const char* line2,
                         const char* line3);

// Current canvas contents for the web /snapshot endpoint (2 bpp DTM1
// layout, kStride bytes per row). nullptr until the first render. No
// locking: a snapshot taken mid-repaint may tear — fine for a status
// image.
const uint8_t* ShuttleDisplayCanvas();
