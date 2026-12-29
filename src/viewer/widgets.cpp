#include "desktop.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace viewer {
namespace ui {

void Canvas::fill(Rect r, U color, float corner) const {
    draw->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},color,corner);
}
void Canvas::outline(Rect r, U color, float corner) const {
    draw->AddRect({r.x,r.y},{r.x+r.w,r.y+r.h},color,corner);
}
void Canvas::line(float x,float y,float u,float v,U color,float width) const {
    draw->AddLine({x,y},{u,v},color,width);
}
void Canvas::card(Rect r) const {
    fill(r,panel,10);
    outline(r,border,10);
}
void Canvas::text(float x,float y,const std::string& s,U c,float sz,
          ImFont* face,float align) const {
    if (!face) face = font.body;
    if (face!=font.digits) sz *= 1.12f;
    auto extent = face->CalcTextSizeA(sz,10000,0,s.c_str());
    draw->AddText(face,sz,{std::round(x-extent.x*align),std::round(y-sz/2)},c,s.c_str());
}
void Canvas::label(Rect r,const std::string& s,U c,float sz, ImFont* face) const {
    text(r.x+r.w/2,r.y+r.h/2,s,c,sz,face,0.5f);
}
void Canvas::dot(float x, float y, float radius, U c) const {
    draw->AddCircleFilled({x,y},radius,c,20);
}
int preset(const pd::Parameters& p) {
    const auto list = pd::compression_samples();
    for (int i=0;i<4;++i) if (list[i].material == p) return i;
    return 4;
}

}  // namespace ui
using namespace ui;

void Fonts::load() {
    auto& io = ImGui::GetIO();
    const char* win = std::getenv("WINDIR");
    const std::string dir = std::string(win ? win : "C:/Windows") + "/Fonts/";
    const auto paths = {dir+"msyh.ttc",dir+"simhei.ttf",
        std::string("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc")};
    std::string path;
    for (const auto& p : paths) if (std::filesystem::exists(p)) { path=p; break; }
    if (path.empty()) throw std::runtime_error("Install Microsoft YaHei or Noto Sans CJK");
    // 字体图集稍后才读取字形范围，存储需要跨过 load() 调用。
    static ImVector<ImWchar> ranges;
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
    builder.AddText("°·×–。一三上下与两个中为主义代件伸似位住体作使例保修停元光入全关具内击切则刚初制前剪力加动升半单压原参双变叠可右合同后向品四回固圆地块型复外大失头夹始字定实室容宽导将小局工左差已平并应底度开弹当形径循心性恢成或扭护拉拖拱持按换接控提摩撤播操擦支放数文料新方施旋无时显暂曲最材松柱标样格框桥梁模正步每比水求沿法波深滑滚点照物状独环球生用由留的着矩示离积移空立系素纹线绕缩网置翻联腾自色落行表规视角解触认记请败越转轮轴载运近迭退速部释重钮键长闭限面顶项验高默鼠齿，");
    builder.BuildRanges(&ranges);
    ImFontConfig config;
    config.OversampleH = 1;
    config.OversampleV = 1;
    body = io.Fonts->AddFontFromFileTTF(path.c_str(),19,&config,ranges.Data);
    std::string strong = dir+"msyhbd.ttc";
    if (!std::filesystem::exists(strong)) strong = path;
    bold = io.Fonts->AddFontFromFileTTF(strong.c_str(),22,&config,ranges.Data);
    const auto number = dir+"segoeuisb.ttf";
    digits = std::filesystem::exists(number) ? io.Fonts->AddFontFromFileTTF(number.c_str(),22) : bold;
    if (!body || !bold || !digits) throw std::runtime_error("Cannot load UI fonts");
}

Layout::Layout(float w, float h) {
    const float side = std::clamp(w*0.225f,278.f,342.f);
    const float left = w - 48 - side;
    panel = {w-18-side,80,side,h-96};
    tools = {18,80,left,52};
    const float gh = std::clamp(h*0.244f,176.f,268.f);
    graph = {18,h-16-gh,left,gh};
    transport = {18,graph.y-68,left,56};
    const float sw = (left-12)*0.5f;
    for (int i=0;i<2;++i) scenes[i]={18+i*(sw+12),144,sw,transport.y-156};
}

Rect Layout::model_button(int i) const {
    const float pitch=std::min(83.f,(panel.x+panel.w+18-805)/6);
    return {242+i*pitch,15,pitch-5,34};
}

Rect Layout::tab(int i) const {
    const float pitch=std::clamp((tools.w-505)/7,42.f,62.f);
    return {tools.x+10+pitch*i,tools.y+9,pitch-4,34};
}

Rect Layout::coloring() const {
    return {tab(7).x+6,tools.y+9,105,34};
}

// 坐标均使用逻辑像素。回放直接取相同控件的矩形，避免窗口缩放时点击旧坐标。
float Layout::model_pitch() const { return std::min(41.f, (panel.h-542)/5); }
float Layout::load_pitch() const { return std::min(71.f, (panel.h-447)/4); }

Rect Layout::model_option(int row) const {
    const float pitch = model_pitch();
    return {panel.x+18, panel.y+158+4.8f*pitch+36*row, panel.w-36, 33};
}

Rect Layout::load_slider(int row) const {
    const float pitch = load_pitch();
    return {panel.x+18, panel.y+148+pitch*row, panel.w-36, pitch-3};
}

Rect Layout::material_slider(int row) const {
    const float pitch = (panel.h-392)/6;
    return {panel.x+18, panel.y+179+pitch*row, panel.w-36, pitch-4};
}

bool Desktop::button(Rect r,const char* name,bool selected,int key) {
    const bool hover = r.contains(input_.mouse);
    hand_ |= hover;
    U active = key < 0 ? accent : sample[key];
    canvas_.fill(r,selected ? (key == 1 ? IM_COL32(70,52,36,255) : IM_COL32(23,62,68,255)) :
         hover ? over : IM_COL32(28,39,56,255),6);
    if (selected || hover) canvas_.outline(r,selected ? (active & 0x7fffffffu) : track,6);
    canvas_.label(r,name,selected ? active : hover ? ink : subtle,15,selected ? canvas_.font.bold : canvas_.font.body);
    return hover && input_.click;
}

bool Desktop::option(Rect r,const char* name,bool enabled) {
    const bool hover = r.contains(input_.mouse);
    hand_ |= hover;
    const float cy = r.y+r.h/2;
    canvas_.fill({r.x,cy-9,32,18},enabled ? accent : track,10);
    canvas_.dot(r.x+(enabled ? 23 : 9),cy,6,enabled ? on_accent : ink);
    canvas_.text(r.x+40,cy,name,hover || enabled ? ink : subtle,15);
    return hover && input_.click;
}

void Desktop::slider(int id,Rect r,const char* name,double& v,double lo,double hi) {
    const float y = r.y+r.h-11;
    const bool hover = Rect{r.x-4,y-11,r.w+8,22}.contains(input_.mouse);
    // 按下后锁定滑块，直到松开鼠标。移出滑槽仍可拖到区间端点。
    if (hover && input_.click) slider_ = id;
    const bool held = slider_ == id;
    hand_ |= hover || held;
    if (held) {
        const double t = std::clamp((input_.mouse.x()-r.x)/r.w,0.0,1.0);
        const double step = hi <= 2 ? 0.01 : 1;
        v = std::clamp(std::round((lo+(hi-lo)*t)/step)*step,lo,hi);
    }
    const float ly=y-std::min(29.0f,r.h-21);
    canvas_.text(r.x,ly,name,subtle,15);
    canvas_.text(r.x+r.w,ly,fmt(hi <= 2 ? "%.2f" : "%.0f", v),ink,17,canvas_.font.digits,1);
    const U tint = id>=6 ? accent : sample[active];
    const float pos = r.w*float((v-lo)/(hi-lo));
    canvas_.fill({r.x,y-2,r.w,4},track,2);
    if (pos>0) canvas_.fill({r.x,y-2,pos,4},tint,2);
    canvas_.dot(r.x+pos,y,held || hover ? 7 : 5,tint);
    canvas_.dot(r.x+pos,y,2,ink);
}

}  // namespace viewer
