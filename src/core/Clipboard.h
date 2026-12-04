#pragma once

#include "core/Image.h"

#include <string>

namespace ie {
namespace clipboard {

void setImage(const Image& img);
bool getImage(Image& out);
bool hasImage();

void setText(const std::string& utf8);
bool getText(std::string& out);
bool hasText();

/* 文字层的原生剪贴板载荷：除了位图，额外放一份「这是文字层」的私有格式，
   这样在自己的窗口里 Ctrl+C / Ctrl+V 还能贴回可编辑的文字，而不是一张图。
   别的软件读不到这个私有格式，只能拿到 DIB（行为不变）。 */
struct TextClip {
    std::string text;
    std::string font;
    std::string name;
    float x = 0.0f, y = 0.0f;
    int size = 64;
    float lineSpacing = 6.0f;
    float opacity = 1.0f;
    unsigned char rgba[4] = {0, 0, 0, 255};
    float xf[9] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};

    bool strokeOn = false;
    float strokeWidth = 3.0f;
    int strokePos = 1;
    float strokeOpacity = 100.0f;
    float strokeColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};

    bool shadowOn = false;
    float shadowDist = 6.0f;
    float shadowSize = 8.0f;
    float shadowAngle = 135.0f;
    float shadowOpacity = 100.0f;
    float shadowColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};

    bool overlayOn = false;
    float overlayOpacity = 100.0f;
    float overlayColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};
};

void setTextLayer(const TextClip& tc);
bool getTextLayer(TextClip& out);
bool hasTextLayer();

}
}
