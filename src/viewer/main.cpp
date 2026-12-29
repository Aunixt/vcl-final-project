#include "desktop.hpp"
#include "files.hpp"
#include "pd/models.hpp"

#include <GLFW/glfw3.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <chrono>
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

// Feed test input at the GLFW/ImGui boundary. The same key bindings, scaling,
// button transitions and mouse capture rules are exercised in both modes.
void inject(const Input& script, ImVec2 original, ImVec2 logical) {
    auto& io=ImGui::GetIO();
    io.ConfigInputTrickleEventQueue=false;
    io.AddMousePosEvent(float(script.mouse.x())*original.x/logical.x,
                        float(script.mouse.y())*original.y/logical.y);
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, script.held);
    io.AddMouseButtonEvent(ImGuiMouseButton_Right, script.rotating);
    if (script.wheel!=0) io.AddMouseWheelEvent(0,script.wheel);
    io.AddKeyEvent(ImGuiKey_Space,script.play);
    io.AddKeyEvent(ImGuiKey_N,script.next);
    io.AddKeyEvent(ImGuiKey_R,script.reset);
    io.AddKeyEvent(ImGuiKey_W,script.wire);
    io.AddKeyEvent(ImGuiKey_J,script.heat);
    io.AddKeyEvent(ImGuiKey_F,script.home);
}

struct Application {
    Environment& env;
    Desktop desktop;
    Renderer renderer;
    std::filesystem::path pending;
    explicit Application(Environment& environment,const std::filesystem::path& executable)
        : env(environment), desktop(pd::model_directory(executable)) {
        glfwSetWindowUserPointer(env.window,this);
        glfwSetDropCallback(env.window,dropped);
    }

    ~Application() {
        glfwSetDropCallback(env.window,nullptr);
        glfwSetWindowUserPointer(env.window,nullptr);
    }

    static void dropped(GLFWwindow* window,int count,const char** paths) {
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

    void frame(int width,int height,double dt,const Input* scripted=nullptr) {
        if (!pending.empty()) {
            desktop.import_file(pending);
            pending.clear();
            dt=0;
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        auto& io=ImGui::GetIO();
        const auto original=io.DisplaySize;
        const float scale=std::min(width/1120.f,height/740.f);
        const float ui=std::min(scale,std::max(1.0f,std::min(width/1520.f,height/960.f)));
        io.DisplaySize={width/ui,height/ui};
        io.DisplayFramebufferScale={ui,ui};
        if (scripted) inject(*scripted,original,io.DisplaySize);
        ImGui::NewFrame();
        const auto input=read_input(original,io.DisplaySize);
        renderer.begin(width,height,ui,ui);
        desktop.frame(renderer,env.fonts,input,dt);
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        renderer.finish(!scripted);
        if (!scripted) glfwSwapBuffers(env.window);
    }

    void run() {
        double last=glfwGetTime();
        while (!glfwWindowShouldClose(env.window)) {
            glfwPollEvents();
            int w=0,h=0;
            glfwGetFramebufferSize(env.window,&w,&h);
            if (w==0 || h==0 || glfwGetWindowAttrib(env.window,GLFW_ICONIFIED)) {
                glfwWaitEventsTimeout(0.1);
                last=glfwGetTime();
                continue;
            }
            const double now=glfwGetTime();
            frame(w,h,now-last);
            last=now;
        }
    }
};

// Replay the same logical input consumed by the live desktop. This does not
// depend on OS focus, a visible back buffer or the user's mouse position.
void smoke(Application& app,const std::filesystem::path& dir) {
    std::filesystem::create_directories(dir);
    auto& ui=app.desktop;
    auto& pair=ui.pair;
    auto& gl=app.renderer;
    const Layout layout(1440,900);
    const auto check=[](bool pass,const char* message) {
        if (!pass) throw std::runtime_error(message);
    };
    const auto frame=[&](Input input=Input{},double dt=0.0,int w=1440,int h=900) {
        glfwPollEvents();
        app.frame(w,h,dt,&input);
        if (!ui.error.empty()) throw std::runtime_error(ui.error);
    };
    const auto click=[&](double x,double y) {
        frame({.mouse={x,y},.click=true,.held=true});
        frame();
    };
    const auto select=[&](pd::Scene mode) {
        const auto p=layout.tab(int(mode)).center();
        click(p.x(),p.y());
        check(pair.scene()==mode && pair.latest().step==0,"Scene selection");
    };
    const auto save=[&](const char* name){ gl.save(dir/name); };
    // Exercise presentation to the native GLFW back buffer as well as readback.
    glfwPollEvents();
    app.frame(1440,900,0);
    frame();
    check(gl.edge_count()==604,"Incorrect number of unique tetrahedral edges");
    const auto& bar=layout.transport;
    click(bar.x+30,bar.y+21);
    check(!ui.playing,"Pause");
    click(bar.x+80,bar.y+24);
    check(pair.latest().step==1,"Single step");
    click(bar.x+144,bar.y+24);
    check(pair.latest().step==0,"Reset");
    frame({.play=true});
    auto start = std::chrono::steady_clock::now();
    for (int i=0;i<48;++i) frame({},1.0/30);
    glFinish();
    const double elapsed=std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now()-start).count();
    check(pair.latest().step==48 && pair.latest().samples[1].width>1.1,"Compression timeline");
    save("comparison.bmp");
    const auto normal=gl.pixels();
    for (int k=0;k<2;++k) {
        const auto& r=layout.scenes[k];
        int count=0;
        for (int y=int(r.y+55);y<int(r.y+r.h-50);++y) {
            for (int x=int(r.x+10);x<int(r.x+r.w-10);++x) {
                const int off=4*((899-y)*1440+x);
                const int b=normal[off],g=normal[off+1],red=normal[off+2];
                count+=k==0 ? (g>100 && g>red+60) : (red>110 && red>b+75);
            }
        }
        check(count>12000,"Insufficient colored surface pixels");
    }
    click(layout.coloring().x+17,layout.coloring().y+15);
    const auto heat=gl.pixels();
    int changed=0;
    for (int y=210; y<500; ++y) for (int x=120;x<420;++x) {
        const int off=4*((899-y)*1440+x);
        changed+=int(heat[off+2])-int(normal[off+2])>65;
    }
    check(ui.heatmap && changed>10000,"Volume coloring");
    save("volume.bmp");
    frame({.wire=true});
    check(ui.edges==Edges::all,"Full wireframe");
    frame({},0,1120,740);
    save("wireframe.bmp");
    frame({.wire=true,.heat=true});
    check(ui.edges==Edges::none && !ui.heatmap,"Solid mode");
    frame();
    frame({.wire=true});
    check(ui.edges==Edges::surface,"Surface mode");
    for (int i=0;i<56;++i) frame({},1.0/30);
    check(pair.latest().step==104 && pair.history().size()==105,"Rebound history");
    click(layout.graph.x+365,layout.graph.y+26);
    check(ui.metric==Metric::elastic,"Curve selection");
    save("rebound.bmp");
    frame({},1.0/30);
    frame({},1.0/30);
    frame({},1.0/30);
    frame({},1.0/30);
    frame({},1.0/30);
    check(pair.latest().step==1,"Loop");
    const auto& r=layout.panel;
    click(r.x+51,r.y+67);
    click(r.x+r.w-63,r.y+149);
    click(r.x+105,r.y+r.h-192);
    check(ui.active==0 && pair.solver(0).parameters()==pd::compression_samples()[3].material,
          "Material preset and apply");
    const float row=(r.h-392)/6;
    click(r.x+r.w*0.7,r.y+179+row-15);
    click(r.x+95,r.y+r.h-192);
    check(pair.solver(0).parameters().stiffness>100,"Stiffness slider");
    select(pd::Scene::free_drag);
    check(pair.scene()==pd::Scene::free_drag,"Free motion mode");
    const V2 mouse=View(ui.camera,layout.scenes[0]).project({0.13,0.67,0.5});
    frame({.mouse=mouse,.click=true,.held=true});
    check(pair.grab().has_value(),"Mouse picking");
    for (int i=0;i<8;++i) frame({.mouse=mouse+V2(40,-35),.held=true},1.0/30);
    check((pair.solver(1).state().positions-pair.mesh().vertices()).norm()>0.1,"Linked grab");
    save("drag.bmp");
    frame();
    check(!pair.grab(),"Mouse release");
    frame({.mouse=mouse,.orbit=true,.rotating=true});
    frame({.mouse=mouse+V2(-45,15),.rotating=true});
    frame({.mouse=mouse,.wheel=1});
    check(ui.camera.zoom>1 && ui.camera.yaw>0.9,"Camera controls");
    frame({.home=true});
    check(ui.camera.zoom==1 && ui.camera.yaw==Camera{}.yaw,"Camera reset");
    frame({.play=true},0,900,590);
    check(!ui.playing,"Keyboard pause");
    const Layout small(ImGui::GetIO().DisplaySize.x,ImGui::GetIO().DisplaySize.y);
    const auto before=pair.latest().step;
    frame({.mouse={small.transport.x+90,small.transport.y+24},.held=true},0,900,590);
    check(pair.latest().step==before+1,"Small-window mouse scaling");
    frame({},0,900,590);
    save("compact.bmp");
    click(layout.panel.x+40,layout.panel.y+layout.panel.h-94);
    check(!ui.linked,"Independent drag switch");
    click(layout.panel.x+layout.panel.w-37,layout.panel.y+layout.panel.h-132);
    check(ui.iterations==20,"Iteration selector");
    frame({.reset=true});
    check(ui.pair.latest().step==0 && !ui.playing,"Paused reset");
    // Restore the reference materials and five local/global iterations.
    click(r.x+58,r.y+65);
    click(r.x+57,r.y+112);
    click(r.x+95,r.y+r.h-192);
    click(r.x+94+1.5*(r.w-110)/4,r.y+r.h-130);
    check(ui.iterations==5 && pair.solver(0).parameters()==pd::compression_samples()[0].material,
          "Restore reference settings");
    const auto simulate=[&](int steps) {
        for (int i=0;i<steps;++i) ui.advance();
        frame();
    };
    select(pd::Scene::stretch);
    simulate(48);
    check(std::abs(pair.latest().samples[0].height-1.22)<1e-10,"Stretch height");
    save("stretch.bmp");
    select(pd::Scene::shear);
    simulate(48);
    check(pair.solver(0).state().positions.col(0).maxCoeff()>=0.849,"Shear offset");
    save("shear.bmp");
    select(pd::Scene::twist);
    click(r.x+r.w/2,r.y+26);
    simulate(48);
    check(pair.solver(1).state().positions.col(0).maxCoeff()>0.7,"Twist angle");
    save("twist.bmp");
    select(pd::Scene::drop);
    check(ui.metric==Metric::contact,"Contact curve selected");
    simulate(26);
    check(pair.latest().samples[0].contacts==25 && pair.latest().samples[0].contact_force>30,
          "Floor reaction");
    save("drop.bmp");
    const auto marked=gl.pixels();
    click(r.x+32,r.y+r.h-267);
    const auto unmarked=gl.pixels();
    int markers=0;
    for (int y=315;y<525;++y) for (int x=90;x<455;++x) {
        const int offset=4*((899-y)*1440+x);
        if (marked[offset+2]>215 && unmarked[offset+2]<130) ++markers;
    }
    check(markers>200,"Toggle contact overlay");
    click(r.x+32,r.y+r.h-267);
    frame({.heat=true},0,1120,740);
    save("drop-small.bmp");
    frame();
    const float pitch=std::min(71.f,(r.h-447)/4);
    click(r.x+18+(r.w-36)*0.25,r.y+148+pitch-14);
    click(r.x+r.w-75,r.y+r.h-195);
    check(pair.latest().step==0 && std::abs(pair.loading().drop_height-0.15)<1e-8,
          "Loading controls and reset");
    click(r.x+48,r.y+r.h-195);
    click(r.x+r.w-75,r.y+r.h-195);
    check(pair.loading()==pd::Loading{},"Default loading");
    select(pd::Scene::indentation);
    simulate(45);
    check(pair.contact(1).points.size()==5 && std::abs(pair.latest().samples[1].contact_force-6.9796771)<1e-4,
          "Sphere indentation");
    save("indentation.bmp");
    frame({.heat=true});
    save("indenter-solid.bmp");
    const View lens(ui.camera,layout.scenes[0],0.83,2.45);
    const auto center=lens.project(pair.obstacle(45).origin-0.23*lens.up);
    check(lens.pick(pair.mesh(),pair.solver(0).state().positions,center).has_value(),
          "Missing surface behind indenter");
    frame({.mouse=center,.click=true,.held=true});
    check(!pair.grab(),"Opaque indenter occludes picking");
    frame();
    simulate(32);
    check(pair.contact(0).points.empty() && pair.contact(1).points.empty(),"Indenter withdrawal");
    // Measure full timelines with input, PD solves, rendering and MSAA resolve.
    // The final fence includes queued GPU work but not screenshot encoding.
    frame({.play=true});
    for (const auto mode:{pd::Scene::drop,pd::Scene::indentation}) {
        select(mode);
        glFinish();
        start=std::chrono::steady_clock::now();
        double peak=0;
        for (int i=0;i<pd::CompressionRig::total_steps;++i) {
            frame({},1.0/30);
            peak=std::max(peak,pair.latest().samples[1].contact_force);
        }
        glFinish();
        const double ms=std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-start).count();
        check(pair.finished() && peak>8,"Collision scene playback or contact curve");
        std::cout << (mode==pd::Scene::drop ? "Drop" : "Indenter") << "  "
                  << pd::CompressionRig::total_steps << " frames, "
                  << ms/pd::CompressionRig::total_steps << " ms/frame, peak B " << peak << '\n';
    }
    click(bar.x+30,bar.y+21);
    check(!ui.playing && pair.finished() && pair.history().size()==pd::CompressionRig::total_steps+1,
          "Pausing on the final frame discarded the trial");
    frame({.play=true});
    check(ui.playing && pair.latest().step==0 && pair.history().size()==1,"Restart after final pause");
    frame();
    frame({.play=true});
    check(!ui.playing,"Pause restarted trial");
    click(r.x+40,r.y+r.h-94);
    check(ui.linked,"Restore linked comparison");
    const auto model=[&](int k,int nodes,int cells,int edges) {
        const V2 p=layout.model_button(k).center();
        click(p.x(),p.y());
        if (!ui.import_error.empty()) throw std::runtime_error(ui.import_error);
        check(ui.model()==k && pair.latest().step==0 && pair.history().size()==1 &&
              pair.mesh().vertices().rows()==nodes && int(pair.mesh().elements().size())==cells &&
              (edges==0 || int(gl.edge_count())==edges),"Model switch did not replace topology");
        check(pair.solver(1).parameters()==pd::compression_samples()[1].material,"Lost material on switch");
    };
    const auto replay=[&](const char* title) {
        click(bar.x+30,bar.y+21);
        glFinish();
        const auto start_time=std::chrono::steady_clock::now();
        for (int i=0;i<48;++i) frame({},1.0/30);
        glFinish();
        const auto ms=std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-start_time).count();
        click(bar.x+30,bar.y+21);
        check(pair.latest().step==48 && !ui.playing && pair.latest().samples[0].min_j>0 &&
              pair.latest().samples[1].min_j>0,"Playback on imported mesh");
        std::cout<<title<<"  48 frames, "<<ms/48<<" ms/frame\n";
    };
    select(pd::Scene::compression);
    model(1,275,960,1426);
    replay("Bellows compression");
    save("bellows.bmp");
    frame({.wire=true});
    check(ui.edges==Edges::all,"Mesh wire toggle");
    save("bellows-wire.bmp");
    frame();
    frame({.wire=true});
    frame();
    save("bellows-solid.bmp");
    // The model tab uses the same controls as the production inspector.
    const double options_y=r.y+158+4.8*std::min(41.f,(r.h-542)/5);
    const auto smooth=gl.pixels();
    click(r.x+32,options_y+51);
    const auto flat=gl.pixels();
    int changed_normals=0;
    for (int y=232;y<512;y+=2) for (int x=115;x<440;x+=2) {
        int off=4*((899-y)*1440+x);
        if (std::abs(int(smooth[off+1])-int(flat[off+1]))>3) ++changed_normals;
    }
    check(changed_normals>300,"Smooth shading unchanged");
    click(r.x+32,options_y+51);
    click(r.x+32,options_y+15);
    save("anchors.bmp");
    click(r.x+32,options_y+15);
    select(pd::Scene::shear);
    model(2,225,672,1080);
    replay("Arch shear");
    save("arch.bmp");
    frame({.wire=true,.heat=true});
    save("arch-volume.bmp");
    frame();
    frame({.wire=true,.heat=true});
    frame();
    frame({.wire=true});
    check(ui.edges==Edges::none && !ui.heatmap,"Restore solid view");
    select(pd::Scene::twist);
    model(3,480,1440,2336);
    replay("Gear twist");
    save("gear.bmp");
    frame({.wire=true});
    save("gear-surface.bmp");
    frame({},0,900,590);
    save("gear-small.bmp");
    frame();
    select(pd::Scene::compression);
    model(4,280,888,0);
    replay("OBJ compression");
    save("beam.bmp");
    const auto picked=layout.scenes[0].center();
    frame({.mouse=picked,.click=true,.held=true});
    check(pair.grab() && pair.scene()==pd::Scene::free_drag,"Pick on voxelized mesh");
    for (int i=0;i<5;++i) frame({.mouse=picked+V2(18,-12),.held=true},1.0/30);
    frame();
    click(bar.x+30,bar.y+21);
    check(!ui.playing && !pair.grab(),"Release on voxelized mesh");
    const auto drop=[&](const std::filesystem::path& path) {
        const auto bytes=path.u8string();
        const std::string utf8(bytes.begin(),bytes.end());
        const char* p=utf8.c_str();
        Application::dropped(app.env.window,1,&p);
        frame();
    };
    drop(ui.assets()/"arch.mesh");
    check(ui.import_error.empty() && ui.model()==5 && gl.edge_count()==1080,"Drop Medit file");
    simulate(3);
    const auto prior=pair.rig().mesh();
    drop(ui.assets()/"missing.mesh");
    check(!ui.import_error.empty() && pair.rig().mesh()==prior && pair.latest().step==3 &&
          gl.edge_count()==1080,"Invalid import changed active simulation");
    save("import-error.bmp");
    drop(ui.assets()/"beam.obj");
    check(ui.import_error.empty() && pair.mesh().elements().size()==888,"Drop OBJ file");
    click(r.x+r.w-124,r.y+r.h-265);
    click(r.x+110,r.y+r.h-207);
    check(pair.mesh().elements().size()!=888 && pair.latest().step==0,"OBJ resolution control");
    click(r.x+32,options_y+88);
    check(!pair.loading().guard_orientation && pair.latest().step==0,"Disable orientation correction");
    click(r.x+32,options_y+88);
    check(pair.loading().guard_orientation,"Restore orientation correction");
    model(0,125,384,604);
    std::cout<<"PASS  Model swaps, new wire topology, shading, imported drag, file drop and rollback\n";
    check(glGetError()==GL_NO_ERROR,"OpenGL error during readback");
    std::cout << "PASS  604 edges, comparison, wireframe, J coloring, controls, plots, drag and resize\n"
              << "PASS  Stretch, shear, twist, drop, indentation, load settings and contact curves\n"
              << "48 full offscreen frames with one physics step each, " << elapsed/48 << " ms/frame\n";
}

}  // namespace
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
        viewer::Application app(env,args[0]);
        if (load) app.pending=args[2];
        if (test) viewer::smoke(app,args[2]);
        else app.run();
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << '\n';
        return 1;
    }
}
