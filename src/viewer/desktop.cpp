#include "desktop.hpp"
#include "files.hpp"
#include "pd/models.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace viewer {
using namespace ui;
namespace {

ImVec2 xy(const V2& p) { return {float(p.x()),float(p.y())}; }

}  // namespace

Desktop::Desktop(std::filesystem::path assets) : assets_(std::move(assets)) {}

void Desktop::reset(pd::Scene scene) {
    pair.reset(scene);
    accumulator_ = 0;
    smoothed_ms_ = 0;
    error.clear();
}

void Desktop::toggle() {
    // 在循环末帧按暂停时保留完整曲线，下一次播放才从头开始。
    if (!playing && pair.finished()) reset(pair.scene());
    playing = !playing;
    accumulator_ = 0;
}

void Desktop::advance() {
    if (pair.finished()) reset(pair.scene());
    pair.advance(iterations);
    const double last = pair.elapsed_ms();
    smoothed_ms_ = smoothed_ms_ == 0 ? last : 0.85*smoothed_ms_ + 0.15*last;
    if (pair.finished() && !loop) playing = false;
}

void Desktop::home() {
    camera={};
    if (model_==2) {camera.yaw=0.35; camera.pitch=0.27;}
    if (model_==3) {camera.yaw=0.45; camera.pitch=0.61;}
}

void Desktop::switch_to(int index,const std::filesystem::path& source) {
    try {
        // 先让场景装配两个求解器。只有替换成功后才切换文件名、面板和相机。
        pair.replace_mesh(index==0 ? pd::CompressionRig{} : pd::load_model(source,resolution_));
        model_=index;
        source_=source;
        applied_resolution_=resolution_;
        active_panel_=Panel::model;
        accumulator_=smoothed_ms_=0;
        slider_=-1;
        turning_=false;
        error.clear();
        import_error.clear();
        home();
    } catch (const std::exception& e) {
        import_error=e.what();
    }
}

void Desktop::import_file(const std::filesystem::path& path) {
    if (!path.empty()) switch_to(5,path);
}

void Desktop::model_bar(const Layout& layout) {
    const float width=layout.panel.x+layout.panel.w+18;
    canvas_.fill({0,0,width,64},IM_COL32(15,22,34,255));
    const char* files[]={"","bellows.mesh","arch.mesh","gear.mesh","beam.obj"};
    for (int i=0;i<5;++i) {
        if (button(layout.model_button(i),models[i],model_==i)) {
            switch_to(i,i==0 ? std::filesystem::path{} : assets_/files[i]);
        }
    }
    if (button(layout.model_button(5),"导入",model_==5)) {
        try { import_file(choose_model_file()); }
        catch (const std::exception& e) { import_error=e.what(); }
    }
    if (width>1420) canvas_.text(751,32,"支持文件拖入",soft,14);
}

void Desktop::header(float width) {
    canvas_.line(0,63,width,63,border);
    ImVec2 logo[]={{36,13},{53,22},{53,42},{36,51},{19,42},{19,22}};
    canvas_.draw->AddPolyline(logo,6,accent,ImDrawFlags_Closed,2);
    canvas_.line(19,22,36,32,accent,2);
    canvas_.line(36,32,53,22,accent,2);
    canvas_.line(36,32,36,51,accent,2);
    canvas_.line(19,42,36,32,accent,1.4f);
    canvas_.line(36,13,36,32,accent,1.4f);
    canvas_.text(68,31,"弹性体实验室",ink,23,canvas_.font.bold);
    canvas_.line(226,21,226,44,track);
    canvas_.text(width-558,32,fmt("%d 顶点  /  %d 四面体",int(pair.mesh().vertices().rows()),
                           int(pair.mesh().elements().size())),subtle,14);
    canvas_.text(width-350,32,fmt("双样品  %.2f ms", smoothed_ms_),ink,15);
    canvas_.text(width-204,32,fmt("%.0f FPS",fps_),subtle,16,canvas_.font.digits);
    canvas_.dot(width-87,32,4,playing ? accent : sample[1]);
    canvas_.text(width-74,32,playing ? "运行中" : "已暂停",playing ? accent : sample[1],15);
}

void Desktop::tools(const Layout& layout) {
    const Rect r=layout.tools;
    canvas_.card(r);
    const float y=r.y+9, end=r.x+r.w-10;
    for (int i=0;i<7;++i) {
        const auto mode=pd::Scene(i);
        if (button(layout.tab(i),scenes[i],pair.scene()==mode)) {
            reset(mode);
            loads_=pair.loading();
            if (pair.collision_scene()) { metric=Metric::contact; active_panel_=Panel::loading; }
            else if (mode==pd::Scene::stretch || mode==pd::Scene::shear || mode==pd::Scene::twist) metric=Metric::elastic;
            else metric=Metric::volume;
            if (mode==pd::Scene::free_drag) active_panel_=Panel::material;
        }
    }
    const auto heat=layout.coloring();
    if (option(heat,"体积着色",heatmap)) heatmap = !heatmap;
    const char* titles[]={"实体","表面线","全线框"};
    for (int i=0;i<3;++i) {
        if (button({end-270+61*i,y,57,34},titles[i],int(edges)==i)) edges = Edges(i);
    }
    if (button({end-82,y,82,34},"复位视角")) home();
    if (heatmap) {
        const float l=heat.x+heat.w+5, span=end-281-l;
        for (int i=0;i<96;++i) {
            const auto c = volume_color(0.65+0.7*i/95.0);
            canvas_.fill({l+i*span/96,y+5,span/96+1,7},ImGui::ColorConvertFloat4ToU32({c.x(),c.y(),c.z(),1}));
        }
        canvas_.text(l,y+23,"0.65",subtle,13);
        canvas_.text(l+span/2,y+23,span<100 ? "1" : "J = 1",ink,13,nullptr,0.5f);
        canvas_.text(l+span,y+23,"1.35",subtle,13,nullptr,1);
    }
}

View Desktop::view(Rect r) const {
    const auto& ext=pair.rig().extents();
    const double diagonal=std::hypot(ext.x(),ext.z());
    const double width=std::max(2.1,diagonal+0.60);
    const double extra=std::max(0.,diagonal-std::sqrt(2.))*std::sin(camera.pitch);
    const auto frame=[&](double y,double extent,double x=0.) {
        return View(camera,r,y,extent+extra,x,width);
    };
    switch (pair.scene()) {
        case pd::Scene::indentation: return frame(0.83,2.45);
        case pd::Scene::drop: {
            const double x=0.5*(pair.solver(0).state().positions.col(0).mean()+
                                pair.solver(1).state().positions.col(0).mean());
            return frame(0.72,2.38+std::max(0.,pair.loading().drop_height-0.36),
                         x-std::clamp(x,-0.25,0.25));
        }
        case pd::Scene::stretch: return frame(0.57,2.12);
        case pd::Scene::shear: return frame(0.5,2.04,0.15);
        default: return frame(0.46,1.87);
    }
}

std::optional<Hit> Desktop::pick(const View& v,int i) const {
    // 压头遮住的三角形对用户不可见，即使射线与之相交也不能选中。
    auto hit=v.pick(pair.mesh(),pair.solver(i).state().positions,input_.mouse);
    if (hit && pair.scene()==pd::Scene::indentation) {
        const auto tip=pair.obstacle(int(pair.latest().step));
        if (v.occluded(input_.mouse,hit->depth,tip.origin,tip.radius)) return {};
    }
    return hit;
}

void Desktop::draw_sample(Renderer& renderer,const View& view,int i) {
    const Rect r=view.rect;
    const float x=r.x+16, y=r.y+15, right=r.x+r.w-16;
    const auto& read=pair.latest().samples[i];
    const auto hit=!turning_ && !pair.grab() ?
        pick(view,i) : std::optional<Hit>{};
    // 三维场景先经过深度测试，再将接触点、固定点与读数叠加到此视口。
    renderer.scene(pair,i,view,edges,heatmap,hit ? hit->face : -1,smooth_);
    canvas_.draw->PushClipRect({r.x,r.y},{r.x+r.w,r.y+r.h},true);
    if (anchors_) {
        const auto& solver=pair.solver(i);
        for (int id:solver.fixed_vertices()) {
            const auto point=xy(view.project(solver.state().positions.row(id).transpose()));
            const U c=pair.rig().top(id) ? IM_COL32(255,222,101,255) : IM_COL32(132,175,255,255);
            canvas_.dot(point.x,point.y,4,IM_COL32(18,24,42,225));
            canvas_.dot(point.x,point.y,2.7f,c);
        }
    }
    canvas_.fill({x,y,27,27},sample[i],6);
    canvas_.label({x,y,27,27},i==0 ? "A" : "B",on_accent,17,canvas_.font.digits);
    canvas_.text(x+38,y+13,names[preset(pair.solver(i).parameters())],ink,18,canvas_.font.bold);
    if (read.inverted || read.fallbacks) {
        canvas_.text(right,y+13,fmt("翻转 %d  回退 %d",read.inverted,int(read.fallbacks)),warning,15,nullptr,1);
    } else if (hit) {
        const int e=pair.mesh().boundary()[hit->face].element;
        canvas_.text(right,y+13,fmt("单元 %d   J %.3f",e,pair.volumes(i)[e]),ink,14,nullptr,1);
        hand_=true;
        const ImVec2 m=xy(input_.mouse);
        canvas_.draw->AddCircle(m,6,ink,16,1.5f);
    } else if (read.corrections) {
        canvas_.text(right,y+13,fmt("修正 %d   J %.2f",read.corrections,read.min_j),sample[1],14,nullptr,1);
    } else {
        canvas_.text(right,y+13,fmt("最小 J   %.3f",read.min_j),subtle,15,nullptr,1);
    }
    if (pair.collision_scene()) {
        if (markers_) {
            const auto& q=pair.solver(i).state().positions;
            for (const auto& p : pair.contact(i).points) {
                const ImVec2 pos=xy(view.project(q.row(p.vertex).transpose()));
                const float radius=2.f+2.2f*std::sqrt(float(std::min(p.reaction,4.0)));
                canvas_.dot(pos.x,pos.y,radius+3,IM_COL32(255,97,81,70));
                canvas_.dot(pos.x,pos.y,radius+1,IM_COL32(74,27,42,225));
                canvas_.dot(pos.x,pos.y,radius,IM_COL32(255,99,92,255));
                canvas_.dot(pos.x,pos.y,1.2f,IM_COL32(255,246,205,255));
            }
        }
        if (r.w>=480 || (!hit && !read.inverted && !read.fallbacks)) {
            const auto description=fmt(r.w<480 ? "%d 点  F %.2f" : "%d 点    法向力  %.2f",
                                       read.contacts,read.contact_force);
            const float cx=r.x+0.525f*r.w;
            const float width=r.w<480 ? 108.f : 164.f;
            canvas_.fill({cx-width/2,y+1,width,26},IM_COL32(35,48,66,230),6);
            canvas_.dot(cx-width/2+11,y+14,3,read.contacts ? warning : soft);
            canvas_.text(cx+6,y+13,description,ink,14,nullptr,0.5f);
        }
    }
    if (const auto& g=pair.grab(); g && (g->linked || g->sample==i)) {
        auto at=xy(view.project(pair.point(i,g->face,g->weights)));
        auto to=xy(view.project(g->origin[i]+g->offset));
        canvas_.draw->AddLine(at,to,ink,2);
        canvas_.draw->AddCircle(to,7,ink,24,2);
        canvas_.dot(at.x,at.y,4,sample[i]);
    }
    const V2 o(r.x+45,r.y+r.h-83);
    const U colors[]={IM_COL32(245,112,113,255),IM_COL32(120,220,166,255),IM_COL32(109,163,255,255)};
    for (int j=0;j<3;++j) {
        const V2 axis(view.right[j],-view.up[j]);
        const auto p=xy(o+axis*23);
        canvas_.draw->AddLine(xy(o),p,colors[j],1.6f);
        const auto name=xy(o+axis*35);
        canvas_.text(name.x,name.y,std::string(1,char('X'+j)),colors[j],12,canvas_.font.digits,0.5f);
    }
    canvas_.dot(o.x(),o.y(),2,ink);
    const float cy=r.y+r.h-23;
    canvas_.fill({r.x,cy-22,r.w,45},IM_COL32(16,25,39,236));
    canvas_.line(r.x,cy-22,r.x+r.w,cy-22,border);
    const double values[]={read.volume, read.height, read.width};
    const char* labels[]={"体积比",pair.scene()==pd::Scene::drop ? "顶面 Y" : "高度比","宽度比"};
    for (int k=0;k<3;++k) {
        const float l=r.x+r.w/3*k;
        if (k>0) canvas_.line(l,cy-9,l,cy+9,border);
        canvas_.text(l+r.w/6-4,cy,labels[k],subtle,14,nullptr,1);
        canvas_.text(l+r.w/6+4,cy,fmt("%.3f",values[k]),k==0 ? sample[i] : ink,17,canvas_.font.digits);
    }
    canvas_.outline(r,border,5);
    canvas_.draw->PopClipRect();
}

void Desktop::interact(const Layout& layout) {
    const auto& in=input_;
    if (in.home) home();
    if (in.wire) edges=Edges((int(edges)+1)%3);
    if (in.heat) heatmap=!heatmap;
    if (in.reset) reset(pair.scene());
    if (in.play) toggle();
    if (in.next) {playing=false;advance();}
    if (!in.held) {pair.release();slider_=-1;}
    if (!in.rotating) turning_=false;
    for (int i=0;i<2;++i) {
        Rect r=layout.scenes[i];
        if (!r.contains(in.mouse) || in.mouse.y() >= r.y+r.h-45) continue;
        if (!import_error.empty() && in.mouse.y()>=r.y+52 && in.mouse.y()<r.y+90) continue;
        if (in.orbit && !pair.grab()) turning_=true;
        if (!pair.grab()) camera.scroll(in.wheel);
        if (in.click && !turning_ && in.mouse.y()>r.y+43) {
            const auto hit=pick(view(r),i);
            if (hit && pair.pick(i,hit->face,hit->weights,linked)) {
                active=i;
                anchor_=in.mouse;
                playing=true;
                accumulator_=0;
                error.clear();
            }
        }
    }
    if (turning_ && !in.orbit) camera.rotate(in.mouse-last_);
    if (const auto& g=pair.grab()) {
        // 保存命中时的重心坐标。后续鼠标位移始终相对按下点，避免逐帧积分漂移。
        pair.move(view(layout.scenes[g->sample]).displacement(in.mouse-anchor_));
    }
    last_=in.mouse;
}

// 物理步长固定，慢放只缩放累计的墙钟时间。每帧限制补算次数，避免长耗时
// 事件（如移动窗口）之后持续追赶旧帧，同时保留不足一个时间步的余量。
void Desktop::tick(double dt) {
    if (!playing) {
        accumulator_=0;
        return;
    }
    constexpr double speeds[]={0.25,0.5,1.0};
    constexpr int max_steps=4;
    const double h=pair.solver(0).parameters().time_step;
    accumulator_+=std::min(dt,0.2)*speeds[speed_];
    for (int steps=0; accumulator_>=h && steps<max_steps && playing; ++steps) {
        accumulator_-=h;
        advance();
    }
    if (accumulator_>=h) accumulator_=std::fmod(accumulator_,h);
}

void Desktop::frame(Renderer& renderer,const Fonts& fonts,const Input& input,double dt) {
    canvas_={ImGui::GetForegroundDrawList(),fonts};
    input_=input;
    hand_=false;
    const auto display=ImGui::GetIO().DisplaySize;
    const Layout layout(display.x,display.y);
    fps_=ImGui::GetIO().Framerate;
    try {
        // 先处理所有输入与参数更改，再推进同一物理时刻的双样品并绘图。
        model_bar(layout);
        interact(layout);
        tools(layout);
        inspector(layout);
        transport(layout.transport);
        tick(dt);
    } catch (const std::exception& e) {
        playing=false;
        pair.release();
        error=e.what();
    }
    header(display.x);
    progress(layout.transport);
    for (int i=0;i<2;++i) draw_sample(renderer,view(layout.scenes[i]),i);
    graph(layout.graph);
    if (!error.empty() || !import_error.empty()) {
        const auto& a=layout.scenes[0];
        const bool file=error.empty();
        const auto msg=file ? "导入失败，已保留原模型   "+import_error : "求解已暂停，请重置   "+error;
        canvas_.fill({a.x+6,a.y+52,layout.tools.w-12,38},IM_COL32(87,28,42,250),5);
        canvas_.draw->PushClipRect({a.x+14,a.y+52},{a.x+layout.tools.w-88,a.y+90},true);
        canvas_.text(a.x+18,a.y+71,msg,ink,15);
        canvas_.draw->PopClipRect();
        if (file && button({a.x+layout.tools.w-76,a.y+56,64,30},"关闭")) import_error.clear();
    }
    if (turning_ || pair.grab()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    else if (hand_) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
}

}  // namespace viewer
