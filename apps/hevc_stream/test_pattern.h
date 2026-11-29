#pragma once

// ============================================================================
// TestPatternSource - 1920x1080 I420 test pattern with real motion
// ============================================================================
// The background (colour bars) is built once; each frame only restores the
// background and draws a handful of moving elements, which keeps generation
// cheap enough to feed a 60 fps capture loop.
// ============================================================================

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace on {

inline uint8_t clamp_u8(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

class TestPatternSource {
public:
    TestPatternSource(int width, int height)
        : width_(width), height_(height),
          y_(static_cast<size_t>(width) * height),
          u_(static_cast<size_t>(width / 2) * (height / 2)),
          v_(static_cast<size_t>(width / 2) * (height / 2)),
          base_y_(y_.size()), base_u_(u_.size()), base_v_(v_.size()) {
        build_background();
    }

    int width() const { return width_; }
    int height() const { return height_; }
    size_t frame_size() const { return y_.size() + u_.size() + v_.size(); }

    void generate(uint64_t index, std::vector<uint8_t>& out) {
        rebuild(index);
        out.resize(frame_size());
        std::memcpy(out.data(), y_.data(), y_.size());
        std::memcpy(out.data() + y_.size(), u_.data(), u_.size());
        std::memcpy(out.data() + y_.size() + u_.size(), v_.data(), v_.size());
    }

    void generate_into(uint64_t index, uint8_t* dst) {
        rebuild(index);
        std::memcpy(dst, y_.data(), y_.size());
        std::memcpy(dst + y_.size(), u_.data(), u_.size());
        std::memcpy(dst + y_.size() + u_.size(), v_.data(), v_.size());
    }

private:
    void fill_y(int x, int y, int w, int h, uint8_t value) {
        const int x0 = std::max(0, x);
        const int y0 = std::max(0, y);
        const int x1 = std::min(width_, x + w);
        const int y1 = std::min(height_, y + h);
        for (int row = y0; row < y1; ++row) {
            std::memset(y_.data() + static_cast<size_t>(row) * width_ + x0, value,
                        static_cast<size_t>(x1 - x0));
        }
    }

    void fill_uv(int x, int y, int w, int h, uint8_t uu, uint8_t vv) {
        const int cw = width_ / 2;
        const int ch = height_ / 2;
        const int x0 = std::max(0, x / 2);
        const int y0 = std::max(0, y / 2);
        const int x1 = std::min(cw, (x + w) / 2);
        const int y1 = std::min(ch, (y + h) / 2);
        for (int row = y0; row < y1; ++row) {
            std::memset(u_.data() + static_cast<size_t>(row) * cw + x0, uu,
                        static_cast<size_t>(x1 - x0));
            std::memset(v_.data() + static_cast<size_t>(row) * cw + x0, vv,
                        static_cast<size_t>(x1 - x0));
        }
    }

    void box(int x, int y, int w, int h, uint8_t yy, uint8_t uu, uint8_t vv,
             int border) {
        if (border > 0) {
            fill_y(x, y, w, h, 16);
            fill_uv(x, y, w, h, 128, 128);
        }
        fill_y(x + border, y + border, w - 2 * border, h - 2 * border, yy);
        fill_uv(x + border, y + border, w - 2 * border, h - 2 * border, uu, vv);
    }

    void build_background() {
        // 7 vertical colour bars (YUV limited range)
        static const uint8_t bar_y[7] = {235, 210, 170, 145, 106, 81, 41};
        static const uint8_t bar_u[7] = {128, 16, 166, 54, 202, 90, 240};
        static const uint8_t bar_v[7] = {128, 146, 16, 34, 222, 240, 110};
        const int bar_w = width_ / 7;
        for (int b = 0; b < 7; ++b) {
            const int x0 = b * bar_w;
            const int x1 = (b == 6) ? width_ : (b + 1) * bar_w;
            for (int y = 0; y < height_; ++y) {
                std::memset(y_.data() + static_cast<size_t>(y) * width_ + x0, bar_y[b],
                            static_cast<size_t>(x1 - x0));
            }
            const int cw = width_ / 2;
            for (int y = 0; y < height_ / 2; ++y) {
                std::memset(u_.data() + static_cast<size_t>(y) * cw + x0 / 2, bar_u[b],
                            static_cast<size_t>(x1 / 2 - x0 / 2));
                std::memset(v_.data() + static_cast<size_t>(y) * cw + x0 / 2, bar_v[b],
                            static_cast<size_t>(x1 / 2 - x0 / 2));
            }
        }

        // Dark strip at the bottom for the progress bar
        const int strip_y = height_ * 9 / 10;
        fill_y(0, strip_y, width_, height_ - strip_y, 20);
        fill_uv(0, strip_y, width_, height_ - strip_y, 128, 128);

        base_y_ = y_;
        base_u_ = u_;
        base_v_ = v_;
    }

    void rebuild(uint64_t index) {
        // Restore background (fast: one large copy per plane)
        std::memcpy(y_.data(), base_y_.data(), y_.size());
        std::memcpy(u_.data(), base_u_.data(), u_.size());
        std::memcpy(v_.data(), base_v_.data(), v_.size());

        const int w = width_;
        const int h = height_;
        const double t = static_cast<double>(index);

        // 1) Large white box moving horizontally with a bounce
        const int box_w = w / 5;
        const int box_h = h / 5;
        const int travel = std::max(1, w - box_w);
        const int period = travel * 2;
        int bx = static_cast<int>(std::fmod(t * 9.0, static_cast<double>(period)));
        if (bx > travel) bx = period - bx;
        const int by = h / 4;
        box(bx, by, box_w, box_h, 235, 128, 128, 4);

        // 2) Inner block moving inside the white box (strong local motion)
        const int inner_w = box_w / 3;
        const int inner_h = box_h / 3;
        const int ix = bx + 2 * (inner_w / 2) +
                       static_cast<int>(std::fmod(t * 5.0, std::max(1.0, box_w - 2.0 * inner_w)));
        const int iy = by + 2 * (inner_h / 2) +
                       static_cast<int>(std::fmod(t * 3.0, std::max(1.0, box_h - 2.0 * inner_h)));
        box(ix, iy, inner_w, inner_h, 81, 90, 240, 2);  // red

        // 3) Vertical green bar sweeping across the frame
        const int bar_w2 = w / 80;
        const int sx = static_cast<int>(std::fmod(t * 13.0, static_cast<double>(w)));
        box(sx, 0, bar_w2, h * 9 / 10, 145, 54, 34, 0);  // green

        // 4) Checkerboard patch that changes every frame (defeats prediction)
        const int patch = 96;
        const int px = static_cast<int>(std::fmod(t * 17.0, static_cast<double>(w - patch)));
        const int py = static_cast<int>(std::fmod(t * 11.0, static_cast<double>(h * 8 / 10 - patch)));
        for (int yy = 0; yy < patch; yy += 8) {
            for (int xx = 0; xx < patch; xx += 8) {
                const bool on = (((xx / 8) + (yy / 8) + static_cast<int>(index)) & 1) != 0;
                fill_y(px + xx, py + yy, 8, 8, on ? 235 : 16);
                fill_uv(px + xx, py + yy, 8, 8, 128, 128);
            }
        }

        // 5) Bottom progress bar: sweeps every 2 seconds
        const int strip_y = h * 9 / 10;
        const int strip_h = h - strip_y;
        const int progress = static_cast<int>(std::fmod(t, 120.0) / 120.0 * w);
        fill_y(0, strip_y, progress, strip_h, 210);
        fill_uv(0, strip_y, progress, strip_h, 16, 146);  // yellow
    }

    int width_;
    int height_;
    std::vector<uint8_t> y_, u_, v_;
    std::vector<uint8_t> base_y_, base_u_, base_v_;
};

}  // namespace on
