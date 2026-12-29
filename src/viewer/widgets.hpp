#pragma once

#include "camera.hpp"
#include "pd/material.hpp"

#include <imgui.h>
#include <cstdio>
#include <string>

namespace viewer {

struct Fonts {
    ImFont *body{}, *bold{}, *digits{};
    void load();
};

namespace ui {

using U = ImU32;
inline constexpr U ink = IM_COL32(234,241,249,255);
inline constexpr U subtle = IM_COL32(158,178,201,255);
inline constexpr U soft = IM_COL32(129,151,178,255);
inline constexpr U panel = IM_COL32(18,26,40,255);
inline constexpr U border = IM_COL32(42,57,76,255);
inline constexpr U track = IM_COL32(50,66,87,255);
inline constexpr U over = IM_COL32(40,56,76,255);
inline constexpr U accent = IM_COL32(85,224,202,255);
inline constexpr U on_accent = IM_COL32(8,39,44,255);
inline constexpr U sample[] = {IM_COL32(77,224,213,255), IM_COL32(255,177,89,255)};
inline constexpr U warning = IM_COL32(255,119,128,255);
inline constexpr const char* names[] = {"形状恢复","体积保持","应变限制","两项叠加","自定义"};
inline constexpr const char* models[] = {"方块","波纹柱","拱桥","齿轮","工字梁","外部模型"};
inline constexpr const char* scenes[] = {"压缩","拉伸","剪切","扭转","落地","压头","拖动"};

template <typename... Args>
std::string fmt(const char* pattern, Args... args) {
    char buf[128]{};
    std::snprintf(buf,sizeof(buf),pattern,args...);
    return buf;
}

int preset(const pd::Parameters& material);

// 当前帧的绘图列表和字体由 ImGui 持有。每个桌面实例独立绑定自己的绘制上下文。
struct Canvas {
    ImDrawList* draw{};
    Fonts font;

    void fill(Rect r, U color, float corner = 0) const;
    void outline(Rect r, U color, float corner = 0) const;
    void line(float x, float y, float u, float v, U color, float width = 1) const;
    void card(Rect r) const;
    void dot(float x, float y, float radius, U color) const;
    void text(float x, float y, const std::string& s, U c = ink, float sz = 16,
              ImFont* face = nullptr, float align = 0) const;
    void label(Rect r, const std::string& s, U c = ink, float sz = 16, ImFont* face = nullptr) const;
};

}  // namespace ui
}  // namespace viewer
