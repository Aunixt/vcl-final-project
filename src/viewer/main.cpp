#include "application.hpp"
#include "files.hpp"
#include "pd/models.hpp"

#include <GLFW/glfw3.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace viewer {
namespace {

struct Environment {
    GLFWwindow* window{};
    bool platform{}, backend{};
    Fonts fonts;

    void init(bool test) {
        glfwSetErrorCallback([](int code,const char* msg){ std::cerr << code << " " << msg << '\n'; });
        if (!glfwInit()) throw std::runtime_error("GLFW initialization failed");
        glfwWindowHint(GLFW_VISIBLE, test ? GLFW_FALSE : GLFW_TRUE);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
        glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
        int x=0,y=0,w=1520,h=1000;
        if (auto* monitor=glfwGetPrimaryMonitor()) glfwGetMonitorWorkarea(monitor,&x,&y,&w,&h);
        window=glfwCreateWindow(test ? 1440 : std::min(w-48,1440),
                                test ? 900 : std::min(h-76,900),
                                "D5   |   弹性体实验室   -   Projective Dynamics",nullptr,nullptr);
        if (!window) throw std::runtime_error("OpenGL 3.3 window unavailable");
        glfwSetWindowSizeLimits(window,900,590,GLFW_DONT_CARE,GLFW_DONT_CARE);
        glfwMakeContextCurrent(window);
        glfwSwapInterval(test ? 0 : 1);
        if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) ||
            !GLAD_GL_VERSION_3_3) throw std::runtime_error("OpenGL 3.3 required");
        std::cout << "Renderer: " << glGetString(GL_RENDERER) << "\nOpenGL: "
                  << glGetString(GL_VERSION) << std::endl;
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename=nullptr;
        ImGui::GetIO().LogFilename=nullptr;
        fonts.load();
        platform=ImGui_ImplGlfw_InitForOpenGL(window,true);
        backend=platform && ImGui_ImplOpenGL3_Init("#version 330 core");
        if (!backend) throw std::runtime_error("ImGui backend failed");
    }

    ~Environment() {
        if (backend) ImGui_ImplOpenGL3_Shutdown();
        if (platform) ImGui_ImplGlfw_Shutdown();
        if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
        if (window) glfwDestroyWindow(window);
        glfwTerminate();
    }
};

Input read_input(const ImVec2& original,const ImVec2& logical) {
    const auto& io=ImGui::GetIO();
    Input input;
    if (!io.WantCaptureMouse && original.x>0 && original.y>0 && ImGui::IsMousePosValid()) {
        input.mouse={double(io.MousePos.x)*logical.x/original.x,
                     double(io.MousePos.y)*logical.y/original.y};
        input.click=ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        input.held=ImGui::IsMouseDown(ImGuiMouseButton_Left);
        input.orbit=ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        input.rotating=ImGui::IsMouseDown(ImGuiMouseButton_Right);
        input.wheel=io.MouseWheel;
    }
    if (!io.WantCaptureKeyboard) {
        input.play=ImGui::IsKeyPressed(ImGuiKey_Space,false);
        input.next=ImGui::IsKeyPressed(ImGuiKey_N,false);
        input.reset=ImGui::IsKeyPressed(ImGuiKey_R,false);
        input.wire=ImGui::IsKeyPressed(ImGuiKey_W,false);
        input.heat=ImGui::IsKeyPressed(ImGuiKey_J,false);
        input.home=ImGui::IsKeyPressed(ImGuiKey_F,false);
    }
    return input;
}

}  // namespace

Application::Application(GLFWwindow* handle, const Fonts& loaded_fonts,
                         const std::filesystem::path& executable)
    : window(handle), fonts(loaded_fonts), desktop(pd::model_directory(executable)) {
    glfwSetWindowUserPointer(window,this);
    glfwSetDropCallback(window,dropped);
}

Application::~Application() {
    glfwSetDropCallback(window,nullptr);
    glfwSetWindowUserPointer(window,nullptr);
}

void Application::dropped(GLFWwindow* window,int count,const char** paths) {
    auto* app=static_cast<Application*>(glfwGetWindowUserPointer(window));
    if (count<1 || !app) return;
    // Copy the UTF-8 path before GLFW releases the event. Do all parsing
    // and solver construction at the frame boundary on the main thread.
    try {
        const std::string bytes(paths[0]);
        app->pending=std::u8string(bytes.begin(),bytes.end());
    } catch (const std::exception&) {
        app->desktop.import_error="Cannot decode filename";
    }
}

void Application::frame(int width, int height, double dt, const Input* scripted) {
    if (!pending.empty()) {
        desktop.import_file(pending);
        pending.clear();
        dt=0;
    }
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    auto& io=ImGui::GetIO();
    const auto original=io.DisplaySize;
    // 使用逻辑像素布局小窗口。鼠标拾取与帧缓冲绘制共用这一次缩放。
    const float scale=std::min(width/1120.f,height/740.f);
    const float ui=std::min(scale,std::max(1.0f,std::min(width/1520.f,height/960.f)));
    io.DisplaySize={width/ui,height/ui};
    io.DisplayFramebufferScale={ui,ui};
    if (scripted) inject(*scripted,original,io.DisplaySize);
    ImGui::NewFrame();
    const auto input=read_input(original,io.DisplaySize);
    renderer.begin(width,height,ui,ui);
    desktop.frame(renderer,fonts,input,dt);
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    renderer.finish(!scripted);
    if (!scripted) glfwSwapBuffers(window);
}

void Application::run() {
    double last=glfwGetTime();
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        int w=0,h=0;
        glfwGetFramebufferSize(window,&w,&h);
        if (w==0 || h==0 || glfwGetWindowAttrib(window,GLFW_ICONIFIED)) {
            glfwWaitEventsTimeout(0.1);
            last=glfwGetTime();
            continue;
        }
        const double now=glfwGetTime();
        frame(w,h,now-last);
        last=now;
    }
}

}  // namespace viewer

int main(int argc,char** argv) {
    try {
        const auto args=viewer::arguments(argc,argv);
        const bool test=args.size()==3 && args[1]=="--smoke";
        const bool load=args.size()==3 && args[1]=="--mesh";
        if (args.size()!=1 && !test && !load) {
            throw std::invalid_argument("Usage: pd_viewer [--mesh model | --smoke output-directory]");
        }
        viewer::Environment env;
        env.init(test);
        viewer::Application app(env.window,env.fonts,args[0]);
        if (load) app.pending=args[2];
        if (test) viewer::smoke(app,args[2]);
        else app.run();
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << '\n';
        return 1;
    }
}
