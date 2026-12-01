#pragma once

#include "core/Image.h"

namespace ie {

/* 纯色背景 → 透明。
   与 matting 的分工：不做 trimap、不解线性系统，逐像素直接反解合成方程
   C = αF + (1-α)B。B 由调用方给（分格图用法可先用 colorKeyGuessBackground 取边框众数），
   过渡带里 F 取最近的不透明像素颜色，于是 α = <C-B, F-B> / |F-B|²，
   颜色再按 F = (C - (1-α)B)/α 还原——背景色是被"减掉"的，不是被"猜"出来的。

   tolerance 是背景抖动容差（0..255 的欧氏距离）：
   距离 <= tolerance 直接判背景（α=0）；背景区往外 3 px 的过渡带按反合成求 α；
   更里面一律 α=1，颜色不动。 */
bool colorKeyToAlpha(Image& img, const float bgRGB[3], int tolerance);

/* 猜背景色：图层四边 4 px 的逐通道中位数。
   比"取左上角一点"稳，单像素噪点/暗边不会把整张图带偏。 */
bool colorKeyGuessBackground(const Image& img, float outRGB[3]);

}
