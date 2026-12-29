#pragma once

#include "desktop.hpp"

struct GLFWwindow;

namespace viewer {

// 窗口与字体由 main 中的 Environment 持有。交互和离屏回放共用同一个帧入口，
// 保证拾取、输入缩放、绘制和错误处理走相同的路径。
struct Application {
    GLFWwindow* window;
    const Fonts& fonts;
    Desktop desktop;
    Renderer renderer;
    std::filesystem::path pending;

    Application(GLFWwindow* window, const Fonts& fonts, const std::filesystem::path& executable);
    ~Application();

    static void dropped(GLFWwindow* window, int count, const char** paths);
    void frame(int width, int height, double dt, const Input* scripted = nullptr);
    void run();
};

// 仅 --smoke 使用，由 tests/viewer_smoke.cpp 实现。
void inject(const Input& script, ImVec2 original, ImVec2 logical);
void smoke(Application& app, const std::filesystem::path& dir);

}  // namespace viewer
