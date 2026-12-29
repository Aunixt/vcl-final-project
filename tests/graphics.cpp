#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <array>
#include <iostream>

namespace {

// A hidden window need not have a drawable back buffer. Use our own color buffer
// so the two samples are independent of screen scaling and window visibility.
bool check_frame() {
    constexpr int size = 128;
    GLuint framebuffer = 0, color = 0;
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glGenRenderbuffers(1, &color);
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, size, size);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    const bool ready = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

    std::array<unsigned char, 4> center{}, corner{};
    if (ready) {
        glViewport(0, 0, size, size);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);

        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::GetIO().DisplaySize = ImVec2(size, size);
        ImGui::GetIO().DisplayFramebufferScale = ImVec2(1, 1);
        ImGui::NewFrame();
        ImGui::GetBackgroundDrawList()->AddRectFilled(
            ImVec2(24, 24), ImVec2(104, 104), IM_COL32(0, 255, 255, 255));
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glReadPixels(64, 64, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, center.data());
        glReadPixels(4, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, corner.data());
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteRenderbuffers(1, &color);
    return ready && glGetError() == GL_NO_ERROR
        && center == std::array<unsigned char, 4>{0, 255, 255, 255}
        && corner == std::array<unsigned char, 4>{0, 0, 0, 255};
}

bool check_context(GLFWwindow* window) {
    glfwMakeContextCurrent(window);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))
        || !GLAD_GL_VERSION_3_3) {
        std::cerr << "OpenGL 3.3 is required\n";
        return false;
    }
    std::cout << "Renderer: " << glGetString(GL_RENDERER)
              << "\nOpenGL: " << glGetString(GL_VERSION) << '\n';
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    const bool platform = ImGui_ImplGlfw_InitForOpenGL(window, true);
    const bool renderer = platform && ImGui_ImplOpenGL3_Init("#version 330 core");
    const bool ok = renderer && check_frame();
    if (renderer) ImGui_ImplOpenGL3_Shutdown();
    if (platform) ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    return ok;
}

}  // namespace

int main() {
    glfwSetErrorCallback([](int code, const char* message) {
        std::cerr << "GLFW " << code << ": " << message << '\n';
    });
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* window = glfwCreateWindow(128, 128, "D5 graphics check", nullptr, nullptr);
    const bool ok = window && check_context(window);
    if (window) glfwDestroyWindow(window);
    glfwTerminate();
    std::cout << (ok ? "PASS" : "FAIL") << "  Hidden OpenGL and ImGui render/readback\n";
    return ok ? 0 : 1;
}
