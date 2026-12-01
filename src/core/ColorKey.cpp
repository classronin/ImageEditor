#include "core/ColorKey.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <vector>

namespace ie {

namespace {

const int kBandDepth = 3;      /* 过渡带宽度（px）：背景区往外这么多像素按反合成处理 */
const float kHueWindow = 25.0f;  /* 与背景色同一色相的范围（度）：洋红偏暗、发灰的阴影也算背景 */
const float kSatMin = 0.28f;     /* 低于这个饱和度（灰、白、黑）不按色相判背景 */
const float kValMin = 0.12f;     /* 太黑的像素没有可信色相 */
const float kResidMax = 45.0f / 255.0f;  /* 反合成残差超过它说明像素根本不是混色，保持不透明 */
const float kAlphaFloor = 0.35f;         /* α 太小时前景色无法反解（除法放大），直接判背景 */

inline float channelOf(uint32_t v, int i) { return (float)((v >> (8 * i)) & 0xffu) / 255.0f; }

inline uint32_t packRGB(float r, float g, float b)
{
    return ((uint32_t)std::lround(std::clamp(r, 0.0f, 1.0f) * 255.0f)) |
           ((uint32_t)std::lround(std::clamp(g, 0.0f, 1.0f) * 255.0f) << 8) |
           ((uint32_t)std::lround(std::clamp(b, 0.0f, 1.0f) * 255.0f) << 16);
}

/* 色相（度）与饱和度：背景往往不是一块严格同色的平面，暗部、阴影里的洋红会偏深，
   距离一下子超过容差，但色相没变——这就是"三角里那块没清掉"的来源 */
inline void hueSatVal(float r, float g, float b, float& hue, float& sat, float& val)
{
    const float mx = std::max(r, std::max(g, b));
    const float mn = std::min(r, std::min(g, b));
    const float diff = mx - mn;
    val = mx;
    sat = mx > 1e-4f ? diff / mx : 0.0f;
    if (diff <= 1e-4f) {
        hue = 0.0f;
        return;
    }
    if (mx == r) hue = std::fmod(60.0f * (g - b) / diff + 360.0f, 360.0f);
    else if (mx == g) hue = 60.0f * (b - r) / diff + 120.0f;
    else hue = 60.0f * (r - g) / diff + 240.0f;
}

inline float hueDelta(float a, float b)
{
    float d = std::fabs(a - b);
    return d > 180.0f ? 360.0f - d : d;
}

}

bool colorKeyGuessBackground(const Image& img, float outRGB[3])
{
    if (!outRGB || img.empty()) return false;
    const int w = img.width(), h = img.height();
    if (w < 1 || h < 1) return false;
    const uint32_t* px = img.pixels();

    std::vector<uint8_t> rs, gs, bs;
    const int e = std::min(4, std::min(w, h) / 2);
    for (int y = 0; y < h; ++y) {
        for (int k = 0; k < 2; ++k) {
            const int x = k == 0 ? 0 : w - 1;
            const bool edgeRow = (y < e) || (y >= h - e);
            if (!edgeRow && y != 0 && y != h - 1) continue;
            const uint32_t v = px[(size_t)y * (size_t)w + (size_t)x];
            rs.push_back((uint8_t)(v & 0xffu));
            gs.push_back((uint8_t)((v >> 8) & 0xffu));
            bs.push_back((uint8_t)((v >> 16) & 0xffu));
        }
    }
    if (e > 0) {
        for (int x = 0; x < w; ++x) {
            for (int k = 0; k < 2; ++k) {
                const int y = k == 0 ? 0 : h - 1;
                if (x >= e && x < w - e && x != 0 && x != w - 1) continue;
                const uint32_t v = px[(size_t)y * (size_t)w + (size_t)x];
                rs.push_back((uint8_t)(v & 0xffu));
                gs.push_back((uint8_t)((v >> 8) & 0xffu));
                bs.push_back((uint8_t)((v >> 16) & 0xffu));
            }
        }
    }
    if (rs.empty()) return false;
    auto median = [](std::vector<uint8_t>& v) {
        std::nth_element(v.begin(), v.begin() + (long)v.size() / 2, v.end());
        return (float)v[v.size() / 2] / 255.0f;
    };
    outRGB[0] = median(rs);
    outRGB[1] = median(gs);
    outRGB[2] = median(bs);
    return true;
}

bool colorKeyToAlpha(Image& img, const float bgRGB[3], int tolerance)
{
    if (img.empty() || !bgRGB) return false;
    const int w = img.width(), h = img.height();
    if (w <= 0 || h <= 0) return false;
    const size_t n = (size_t)w * (size_t)h;

    const float B[3] = {std::clamp(bgRGB[0], 0.0f, 1.0f), std::clamp(bgRGB[1], 0.0f, 1.0f),
                        std::clamp(bgRGB[2], 0.0f, 1.0f)};
    const float t0 = std::clamp((float)tolerance / 255.0f, 2.0f / 255.0f, 60.0f / 255.0f);
    const float t0sq = t0 * t0;

    /* 第一遍：RGB 距离平方（不开方），加上与背景色同色相的判定。
       纯色底的暗部/阴影会偏离 B，但色相不变，所以两路一起判才算"整片清掉" */
    float hb = 0.0f, sb = 0.0f, vb = 0.0f;
    hueSatVal(B[0], B[1], B[2], hb, sb, vb);
    uint32_t* px = img.pixels();
    std::vector<float> d2(n);
    std::vector<uint8_t> isBg(n, 0);
    size_t bgCount = 0;
    for (size_t i = 0; i < n; ++i) {
        const float r = channelOf(px[i], 0), g = channelOf(px[i], 1), b = channelOf(px[i], 2);
        const float dr = r - B[0], dg = g - B[1], db = b - B[2];
        d2[i] = dr * dr + dg * dg + db * db;
        bool bg = d2[i] <= t0sq;
        if (!bg && sb >= kSatMin) {
            float hh = 0.0f, ss = 0.0f, vv = 0.0f;
            hueSatVal(r, g, b, hh, ss, vv);
            bg = hueDelta(hh, hb) <= kHueWindow && ss >= kSatMin && vv >= kValMin;
        }
        isBg[i] = bg ? 1 : 0;
        if (bg) ++bgCount;
    }
    if (bgCount == 0) return false;   /* 没有一处像背景色：参数或选色不对，不做改动 */
    if (bgCount == n) {
        for (size_t i = 0; i < n; ++i) px[i] = packRGB(B[0], B[1], B[2]);
        return true;
    }

    /* 第二遍：只从「贴着主体的背景像素」出发，往外记深度 1..k，BFS 的规模就是过渡带本身 */
    std::vector<int16_t> depth(n, -1);
    std::deque<int> q;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = (size_t)y * (size_t)w + (size_t)x;
            if (!isBg[i]) continue;
            const bool edge = (x > 0 && !isBg[i - 1]) || (x + 1 < w && !isBg[i + 1]) ||
                              (y > 0 && !isBg[i - (size_t)w]) || (y + 1 < h && !isBg[i + (size_t)w]);
            if (!edge) continue;
            depth[i] = 0;
            q.push_back((int)i);
        }
    }

    const int dx[4] = {-1, 1, 0, 0};
    const int dy[4] = {0, 0, -1, 1};
    while (!q.empty()) {
        const int p = q.front();
        q.pop_front();
        const int d = depth[(size_t)p];
        if (d >= kBandDepth) continue;
        const int x = p % w, y = p / w;
        for (int k = 0; k < 4; ++k) {
            const int nx = x + dx[k], ny = y + dy[k];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            const size_t np = (size_t)ny * (size_t)w + (size_t)nx;
            if (depth[np] >= 0) continue;
            depth[np] = (int16_t)(d + 1);
            q.push_back((int)np);
        }
    }

    /* 干净前景色 F：从「挨着过渡带的核像素」出发，向过渡带传播最近的颜色。
       只播种边界上的核，BFS 规模就是过渡带本身，不用把 150 万核像素全塞进队列 */
    std::vector<uint8_t> seen(n, 0);
    std::vector<float> F(n * 3, 0.0f);
    bool anyCore = false;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = (size_t)y * (size_t)w + (size_t)x;
            if (isBg[i] || depth[i] > 0) continue;
            const bool touchesBand =
                (x > 0 && depth[i - 1] > 0) || (x + 1 < w && depth[i + 1] > 0) ||
                (y > 0 && depth[i - (size_t)w] > 0) || (y + 1 < h && depth[i + (size_t)w] > 0);
            if (!touchesBand) continue;
            seen[i] = 1;
            F[i * 3 + 0] = channelOf(px[i], 0);
            F[i * 3 + 1] = channelOf(px[i], 1);
            F[i * 3 + 2] = channelOf(px[i], 2);
            q.push_back((int)i);
            anyCore = true;
        }
    }
    while (!q.empty()) {
        const int p = q.front();
        q.pop_front();
        const int x = p % w, y = p / w;
        for (int k = 0; k < 4; ++k) {
            const int nx = x + dx[k], ny = y + dy[k];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            const size_t np = (size_t)ny * (size_t)w + (size_t)nx;
            if (seen[np] || isBg[np]) continue;
            seen[np] = 1;
            F[np * 3 + 0] = F[(size_t)p * 3 + 0];
            F[np * 3 + 1] = F[(size_t)p * 3 + 1];
            F[np * 3 + 2] = F[(size_t)p * 3 + 2];
            q.push_back((int)np);
        }
    }

    /* 没有核（主体比过渡带还窄）：退回「典型前景距离」做分母，
       细线自身距离大 → α≈1，真正的混色像素仍按比例半透明 */
    float fallbackT = std::max(6.0f / 255.0f, t0 * 3.0f);
    if (!anyCore) {
        std::vector<float> fgDist;
        fgDist.reserve(n - bgCount);
        for (size_t i = 0; i < n; ++i)
            if (!isBg[i]) fgDist.push_back(std::sqrt(d2[i]));
        if (!fgDist.empty()) {
            std::nth_element(fgDist.begin(), fgDist.begin() + (long)fgDist.size() / 2, fgDist.end());
            fallbackT = std::max(t0 * 2.0f, fgDist[fgDist.size() / 2]);
        }
    }

    for (size_t i = 0; i < n; ++i) {
        uint32_t v = px[i];
        const int a0 = (int)((v >> 24) & 0xffu);
        if (a0 < 255) continue;   /* 已经有透明度的像素不参与：重复执行不会越抠越薄 */

        float c[3] = {channelOf(v, 0), channelOf(v, 1), channelOf(v, 2)};
        float alpha;
        if (isBg[i]) {
            alpha = 0.0f;
        } else if (depth[i] <= 0) {
            alpha = 1.0f;   /* 远离背景：原样保留，内部像素一个都不碰 */
        } else {
            const float w0 = F[i * 3 + 0] - B[0];
            const float w1 = F[i * 3 + 1] - B[1];
            const float w2 = F[i * 3 + 2] - B[2];
            const float den = w0 * w0 + w1 * w1 + w2 * w2;
            const float v0 = c[0] - B[0], v1 = c[1] - B[1], v2 = c[2] - B[2];
            if (anyCore && den > 1e-6f) {
                const float a = std::clamp((v0 * w0 + v1 * w1 + v2 * w2) / den, 0.0f, 1.0f);
                /* 残差检验：C 是否真的落在 B→F 这条线上。不在就说明它是纯前景色，
                   不是混色——不能拿它去反解，否则除法会放大出绿色之类的脏色 */
                const float rr = c[0] - (a * F[i * 3 + 0] + (1.0f - a) * B[0]);
                const float rg = c[1] - (a * F[i * 3 + 1] + (1.0f - a) * B[1]);
                const float rb = c[2] - (a * F[i * 3 + 2] + (1.0f - a) * B[2]);
                alpha = std::sqrt(rr * rr + rg * rg + rb * rb) <= kResidMax ? a : 1.0f;
            } else {
                alpha = std::clamp(std::sqrt(d2[i]) / fallbackT, 0.0f, 1.0f);
            }
            if (alpha < kAlphaFloor) alpha = 0.0f;
        }

        if (alpha <= 0.004f) {
            c[0] = B[0];
            c[1] = B[1];
            c[2] = B[2];   /* 全透明处颜色统一成背景色，缩放时不漏边 */
        } else if (alpha < 0.996f) {
            const float inv = 1.0f / alpha;
            for (int k = 0; k < 3; ++k) c[k] = std::clamp(B[k] + (c[k] - B[k]) * inv, 0.0f, 1.0f);
        }

        const int outA = (int)std::lround(alpha * (float)a0);
        px[i] = ((uint32_t)std::clamp(outA, 0, 255) << 24) | packRGB(c[0], c[1], c[2]);
    }
    return true;
}

}
