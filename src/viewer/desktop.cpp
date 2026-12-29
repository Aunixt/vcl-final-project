#include "desktop.hpp"
#include "files.hpp"
#include "pd/models.hpp"

#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace viewer {
namespace {

using U = ImU32;
constexpr U ink = IM_COL32(234,241,249,255);
constexpr U subtle = IM_COL32(158,178,201,255);
constexpr U soft = IM_COL32(129,151,178,255);
constexpr U panel = IM_COL32(18,26,40,255);
constexpr U border = IM_COL32(42,57,76,255);
constexpr U track = IM_COL32(50,66,87,255);
constexpr U over = IM_COL32(40,56,76,255);
constexpr U accent = IM_COL32(85,224,202,255);
constexpr U on_accent = IM_COL32(8,39,44,255);
constexpr U sample[] = {IM_COL32(77,224,213,255), IM_COL32(255,177,89,255)};
constexpr U warning = IM_COL32(255,119,128,255);
constexpr const char* names[] = {"形状恢复","体积保持","应变限制","两项叠加","自定义"};
constexpr const char* metrics[] = {"体积比","高度比","中部宽度","恢复力","接触力"};
constexpr const char* models[] = {"方块","波纹柱","拱桥","齿轮","工字梁","外部模型"};
constexpr const char* scenes[] = {"压缩","拉伸","剪切","扭转","落地","压头","拖动"};
constexpr double speeds[] = {0.25,0.5,1.0};

ImDrawList* draw;
Fonts font;

template <typename... Args>
std::string fmt(const char* pattern, Args... args) {
    char buf[128]{};
    std::snprintf(buf,sizeof(buf),pattern,args...);
    return buf;
}

ImVec2 xy(const V2& p) { return {float(p.x()),float(p.y())}; }

void fill(Rect r, U color, float corner = 0) {
    draw->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},color,corner);
}
void outline(Rect r, U color, float corner = 0) {
    draw->AddRect({r.x,r.y},{r.x+r.w,r.y+r.h},color,corner);
}
void line(float x,float y,float u,float v,U color,float width=1) {
    draw->AddLine({x,y},{u,v},color,width);
}
void card(Rect r) {
    fill(r,panel,10);
    outline(r,border,10);
}
void text(float x,float y,const std::string& s,U c=ink,float sz=16,
          ImFont* face=nullptr,float align=0) {
    if (!face) face = font.body;
    if (face!=font.digits) sz *= 1.12f;
    auto extent = face->CalcTextSizeA(sz,10000,0,s.c_str());
    draw->AddText(face,sz,{std::round(x-extent.x*align),std::round(y-sz/2)},c,s.c_str());
}
void label(Rect r,const std::string& s,U c=ink,float sz=16, ImFont* face=nullptr) {
    text(r.x+r.w/2,r.y+r.h/2,s,c,sz,face,0.5f);
}
void dot(float x, float y, float radius, U c) {
    draw->AddCircleFilled({x,y},radius,c,20);
}
int preset(const pd::Parameters& p) {
    const auto list = pd::compression_samples();
    for (int i=0;i<4;++i) if (list[i].material == p) return i;
    return 4;
}
double value(const pd::Reading& reading,int metric,pd::Scene scene) {
    switch (metric) {
        case 1: return reading.height;
        case 2: return reading.width;
        case 3:
            if (scene==pd::Scene::twist) return reading.torque;
            if (scene==pd::Scene::shear) return reading.shear;
            return reading.force;
        case 4: return reading.contact_force;
        default: return reading.volume;
    }
}

}  // namespace

void Fonts::load() {
    auto& io = ImGui::GetIO();
    const char* win = std::getenv("WINDIR");
    const std::string dir = std::string(win ? win : "C:/Windows") + "/Fonts/";
    const auto paths = {dir+"msyh.ttc",dir+"simhei.ttf",
        std::string("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc")};
    std::string path;
    for (const auto& p : paths) if (std::filesystem::exists(p)) { path=p; break; }
    if (path.empty()) throw std::runtime_error("Install Microsoft YaHei or Noto Sans CJK");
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

void Desktop::reset(pd::Scene scene) {
    pair.reset(scene);
    accumulator_ = 0;
    smoothed_ms_ = 0;
    error.clear();
}

void Desktop::toggle() {
    if (pair.finished()) reset(pair.scene());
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

bool Desktop::button(Rect r,const char* name,bool selected,int key) {
    const bool hover = r.contains(input_->mouse);
    hand_ |= hover;
    U active = key < 0 ? accent : sample[key];
    fill(r,selected ? (key == 1 ? IM_COL32(70,52,36,255) : IM_COL32(23,62,68,255)) :
         hover ? over : IM_COL32(28,39,56,255),6);
    if (selected || hover) outline(r,selected ? (active & 0x7fffffffu) : track,6);
    label(r,name,selected ? active : hover ? ink : subtle,15,selected ? font.bold : font.body);
    return hover && input_->click;
}

bool Desktop::option(Rect r,const char* name,bool enabled) {
    const bool hover = r.contains(input_->mouse);
    hand_ |= hover;
    const float cy = r.y+r.h/2;
    fill({r.x,cy-9,32,18},enabled ? accent : track,10);
    dot(r.x+(enabled ? 23 : 9),cy,6,enabled ? on_accent : ink);
    text(r.x+40,cy,name,hover || enabled ? ink : subtle,15);
    return hover && input_->click;
}

void Desktop::slider(int id,Rect r,const char* name,double& v,double lo,double hi) {
    const float y = r.y+r.h-11;
    const bool hover = Rect{r.x-4,y-11,r.w+8,22}.contains(input_->mouse);
    if (hover && input_->click) slider_ = id;
    const bool held = slider_ == id;
    hand_ |= hover || held;
    if (held) {
        const double t = std::clamp((input_->mouse.x()-r.x)/r.w,0.0,1.0);
        const double step = hi <= 2 ? 0.01 : 1;
        v = std::clamp(std::round((lo+(hi-lo)*t)/step)*step,lo,hi);
    }
    const float ly=y-std::min(29.0f,r.h-21);
    text(r.x,ly,name,subtle,15);
    text(r.x+r.w,ly,fmt(hi <= 2 ? "%.2f" : "%.0f", v),ink,17,font.digits,1);
    const U tint = id>=6 ? accent : sample[active];
    const float pos = r.w*float((v-lo)/(hi-lo));
    fill({r.x,y-2,r.w,4},track,2);
    if (pos>0) fill({r.x,y-2,pos,4},tint,2);
    dot(r.x+pos,y,held || hover ? 7 : 5,tint);
    dot(r.x+pos,y,2,ink);
}

Desktop::Desktop(std::filesystem::path assets) : assets_(std::move(assets)) {}

Rect Layout::model_button(int i) const {
    const float pitch=std::min(83.f,(panel.x+panel.w+18-805)/6);
    return {242+i*pitch,15,pitch-5,34};
}

void Desktop::home() {
    camera={};
    if (model_==2) {camera.yaw=0.35; camera.pitch=0.27;}
    if (model_==3) {camera.yaw=0.45; camera.pitch=0.61;}
}

void Desktop::switch_to(int index,const std::filesystem::path& source) {
    try {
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
    fill({0,0,width,64},IM_COL32(15,22,34,255));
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
    if (width>1420) text(751,32,"支持文件拖入",soft,14);
}

void Desktop::model_details(Rect r) {
    const float x=r.x+18,w=r.w-36,y=r.y,foot=r.y+r.h;
    const auto& rig=pair.rig();
    const auto& mesh=pair.mesh();
    const bool voxel=pd::is_obj(source_);
    const int base=int(rig.fixed(pd::CompressionRig::total_steps).size());
    const int crown=int(rig.fixed(0).size())-base;
    text(x,y+75,models[model_],ink,19,font.bold);
    text(x+w,y+75,voxel ? "体素近似" : "四面体网格",accent,14,nullptr,1);
    draw->PushClipRect({x,y+91},{x+w,y+120},true);
    text(x,y+104,model_==0 ? "内置规则网格" : filename_utf8(source_),subtle,15);
    draw->PopClipRect();
    line(x,y+128,x+w,y+128,border);
    const float pitch=std::min(41.f,(r.h-542)/5);
    const auto row=[&](int i,const char* title,const std::string& number) {
        const float cy=y+146+i*pitch;
        text(x,cy,title,subtle,15);
        text(x+w,cy,number,ink,16,font.digits,1);
    };
    row(0,"顶点 / 四面体",fmt("%d  /  %d",int(mesh.vertices().rows()),int(mesh.elements().size())));
    row(1,"表面三角形",std::to_string(mesh.boundary().size()));
    const auto& e=rig.extents();
    row(2,"宽 / 高 / 深",fmt("%.2f  /  1  /  %.2f",e.x(),e.z()));
    row(3,"初始体积",fmt("%.4f",mesh.volume()));
    row(4,"上 / 下夹持点",fmt("%d  /  %d",crown,base));
    line(x,y+154+4.6f*pitch,x+w,y+154+4.6f*pitch,border);
    const float top=y+158+4.8f*pitch;
    if (option({x,top,w,33},"显示当前固定点",anchors_)) anchors_=!anchors_;
    if (option({x,top+36,w,33},"平滑表面光照",smooth_)) smooth_=!smooth_;
    if (option({x,top+72,w,33},"翻转保护 · 切换后重置",pair.loading().guard_orientation)) {
        auto applied=pair.loading();
        applied.guard_orientation=!applied.guard_orientation;
        pair.set_loading(applied);
        loads_.guard_orientation=applied.guard_orientation;
        accumulator_=smoothed_ms_=0;
        error.clear();
    }
    if (voxel) {
        text(x,foot-265,"最长轴体素数",subtle,15);
        for (int i=0;i<3;++i) {
            const int count=5+2*i;
            if (button({x+w-125+i*43,foot-281,39,31},std::to_string(count).c_str(),
                       resolution_==count)) resolution_=count;
        }
        if (button({x,foot-227,w,37},"重新生成体网格",resolution_!=applied_resolution_)) {
            switch_to(model_,source_);
        }
    } else {
        text(x,foot-259,"拖入文件或点击顶部的导入按钮",ink,14);
        text(x,foot-228,".mesh   .msh   .node / .ele",subtle,16,font.digits);
        text(x,foot-196,"闭合 OBJ 表面将使用体素近似",subtle,14);
    }
}

void Desktop::header(float width) {
    line(0,63,width,63,border);
    ImVec2 logo[]={{36,13},{53,22},{53,42},{36,51},{19,42},{19,22}};
    draw->AddPolyline(logo,6,accent,ImDrawFlags_Closed,2);
    line(19,22,36,32,accent,2);
    line(36,32,53,22,accent,2);
    line(36,32,36,51,accent,2);
    line(19,42,36,32,accent,1.4f);
    line(36,13,36,32,accent,1.4f);
    text(68,31,"弹性体实验室",ink,23,font.bold);
    line(226,21,226,44,track);
    text(width-558,32,fmt("%d 顶点  /  %d 四面体",int(pair.mesh().vertices().rows()),
                           int(pair.mesh().elements().size())),subtle,14);
    text(width-350,32,fmt("双样品  %.2f ms", smoothed_ms_),ink,15);
    text(width-204,32,fmt("%.0f FPS",fps_),subtle,16,font.digits);
    dot(width-87,32,4,playing ? accent : sample[1]);
    text(width-74,32,playing ? "运行中" : "已暂停",playing ? accent : sample[1],15);
}

Rect Layout::tab(int i) const {
    const float pitch=std::clamp((tools.w-505)/7,42.f,62.f);
    return {tools.x+10+pitch*i,tools.y+9,pitch-4,34};
}

Rect Layout::coloring() const {
    return {tab(7).x+6,tools.y+9,105,34};
}

void Desktop::tools(const Layout& layout) {
    const Rect r=layout.tools;
    card(r);
    const float y=r.y+9, end=r.x+r.w-10;
    for (int i=0;i<7;++i) {
        const auto mode=pd::Scene(i);
        if (button(layout.tab(i),scenes[i],pair.scene()==mode)) {
            reset(mode);
            loads_=pair.loading();
            if (pair.collision_scene()) { metric=4; active_panel_=Panel::loading; }
            else if (mode==pd::Scene::stretch || mode==pd::Scene::shear || mode==pd::Scene::twist) metric=3;
            else metric=0;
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
            fill({l+i*span/96,y+5,span/96+1,7},ImGui::ColorConvertFloat4ToU32({c.x(),c.y(),c.z(),1}));
        }
        text(l,y+23,"0.65",subtle,13);
        text(l+span/2,y+23,span<100 ? "1" : "J = 1",ink,13,nullptr,0.5f);
        text(l+span,y+23,"1.35",subtle,13,nullptr,1);
    }
}

void Desktop::loading(Rect r) {
    const float x=r.x+18, w=r.w-36, y=r.y, foot=r.y+r.h;
    const auto scene=pair.scene();
    const char* titles[]={"夹具压缩","单轴拉伸","水平剪切","绕 Y 轴扭转","自由落地","球形压头","自由拖动"};
    const char* descriptions[]={
        "固定底面，沿 Y 轴压缩顶面","固定底面，沿 Y 轴提升顶面",
        "固定底面，沿 X 轴平移顶面","固定底面，绕中心旋转顶面",
        "无固定点，重力加速度为 9.81","半径 0.38，沿中心线下压","底面固定，鼠标控制施力位置"};
    text(x,y+79,titles[int(scene)],ink,19,font.bold);
    text(x+w,y+79,"双样品同步",accent,14,nullptr,1);
    text(x,y+113,descriptions[int(scene)],subtle,14);
    line(x,y+137,x+w,y+137,border);
    const float pitch=std::min(71.f,(r.h-447)/4);
    const auto control=[&](int i,const char* name,double& v,double lo,double hi) {
        slider(6+i,{x,y+148+pitch*i,w,pitch-3},name,v,lo,hi);
    };
    switch (scene) {
        case pd::Scene::drop:
            control(0,"初始离地高度",loads_.drop_height,0,0.6);
            control(1,"水平初速度",loads_.horizontal_speed,-0.5,0.5);
            control(2,"恢复系数",loads_.restitution,0,1);
            control(3,"摩擦系数",loads_.friction,0,1);
            break;
        case pd::Scene::indentation:
            control(0,"最大压入深度",loads_.indentation,0,0.25);
            control(1,"摩擦系数",loads_.friction,0,1);
            break;
        case pd::Scene::compression: control(0,"压缩比例",loads_.compression,0,0.35); break;
        case pd::Scene::stretch: control(0,"拉伸比例",loads_.stretch,0,0.35); break;
        case pd::Scene::shear: control(0,"顶面水平位移",loads_.shear,0,0.5); break;
        case pd::Scene::twist: control(0,"旋转角度 (°)",loads_.twist_degrees,0,60); break;
        case pd::Scene::free_drag:
            text(x,y+172,"按住左键拖动表面，松开后回弹。",ink,14);
            text(x,y+207,"关闭联动可单独操作一个样品。",subtle,14);
            return;
    }
    if (pair.collision_scene()) {
        if (scene==pd::Scene::indentation && r.h>695) {
            const float top=y+2*pitch+177;
            text(x,top,"下压与保持",ink,15);
            text(x+w,top,"0.0 – 0.8 s",subtle,16,font.digits,1);
            text(x,top+35,"撤回与恢复",ink,15);
            text(x+w,top+35,"0.8 – 1.8 s",subtle,16,font.digits,1);
        }
        if (option({x,foot-282,w,31},"标记接触点",markers_)) markers_=!markers_;
        text(x,foot-231,"圆点越大，局部法向力越大",subtle,14);
    } else {
        const float start=y+pitch+181;
        const char* phases[]={"平滑加载","保持位移","释放回弹"};
        const char* periods[]={"0.0 – 0.4 s","0.4 – 0.8 s","0.8 – 1.8 s"};
        for (int i=0;i<3;++i) {
            const float cy=start+i*40;
            dot(x+5,cy,3,accent);
            text(x+19,cy,phases[i],subtle,15);
            text(x+w,cy,periods[i],ink,16,font.digits,1);
        }
    }
    const bool pending=loads_!=pair.loading();
    if (button({x,foot-210,78,37},"全部默认")) loads_={};
    if (button({x+86,foot-210,w-86,37},pending ? "应用并重置" : "已应用",pending) && pending) {
        pair.set_loading(loads_);
        accumulator_=smoothed_ms_=0;
        error.clear();
    }
}

void Desktop::material(Rect r) {
    const float x=r.x+18, w=r.w-36, y=r.y, foot=r.y+r.h;
    for (int i=0;i<2;++i) {
        if (button({x+i*(w+8)/2,y+51,(w-8)/2,35}, i==0 ? "样品 A" : "样品 B",i==active,i)) active=i;
    }
    auto& edit = edits_[active];
    const int selection = preset(edit);
    for (int i=0;i<4;++i) {
        if (button({x+(i%2)*(w+8)/2,y+100+(i/2)*37,(w-8)/2,31},names[i],i==selection,active)) {
            edit = pd::compression_samples()[i].material;
        }
    }
    const float apply_y = foot-210;
    const float pitch = (apply_y-y-182)/6;
    const auto row = [&](int i){ return Rect{x,y+179+pitch*i,w,pitch-4}; };
    slider(0,row(0),"形状恢复刚度",edit.stiffness,10,180);
    slider(1,row(1),"体积保持刚度",edit.volume.stiffness,0,600);
    double tolerance = edit.volume.upper-1;
    slider(2,row(2),"体积比容差",tolerance,0,0.25);
    if (slider_ == 2) {
        edit.volume.lower = 1-tolerance;
        edit.volume.upper = 1+tolerance;
    }
    slider(3,row(3),"应变限制刚度",edit.strain.stiffness,0,400);
    slider(4,row(4),"主伸长下限",edit.strain.lower,0.55,1);
    slider(5,row(5),"主伸长上限",edit.strain.upper,1,1.5);
    const bool pending = edit != pair.solver(active).parameters();
    const Rect apply{x,apply_y,w,37};
    if (pending) {
        const bool hover = apply.contains(input_->mouse);
        fill(apply,hover ? ink : accent,6);
        label(apply,"应用参数并重置",on_accent,16,font.bold);
        hand_ |= hover;
        if (hover && input_->click) {
            pair.configure(active,edit);
            accumulator_=0;
            smoothed_ms_=0;
            error.clear();
        }
    } else {
        fill(apply,IM_COL32(29,44,59,255),6);
        label(apply,"当前参数已应用",subtle,15);
    }
}

void Desktop::inspector(Rect r) {
    card(r);
    const float x=r.x+18, w=r.w-36, y=r.y, foot=r.y+r.h;
    const char* titles[]={"材料","加载","模型"};
    for (int i=0;i<3;++i) {
        const float pitch=(w+6)/3;
        if (button({x+pitch*i,y+10,pitch-6,31},titles[i],active_panel_==Panel(i))) active_panel_=Panel(i);
    }
    if (active_panel_==Panel::loading) loading(r);
    else if (active_panel_==Panel::model) model_details(r);
    else material(r);
    line(x,foot-157,x+w,foot-157,border);
    text(x,foot-131,"每步迭代",subtle,15);
    constexpr int counts[]={3,5,10,20};
    for (int k=0;k<4;++k) {
        const float dx=(w-74)/4;
        if (button({x+76+dx*k,foot-146,dx-4,30},std::to_string(counts[k]).c_str(),
                   iterations==counts[k])) iterations = counts[k];
    }
    if (option({x,foot-111,w,32},"联动拖动两个样品",linked)) linked = !linked;
    line(x,foot-70,x+w,foot-70,border);
    text(x,foot-48,"左键拖动物体   ·   右键旋转",subtle,14);
    text(x,foot-24,"滚轮缩放   ·   空格播放 / 暂停",subtle,14);
}

void Desktop::transport(Rect r) {
    card(r);
    const float x=r.x+10, y=r.y+10, end=r.x+r.w-10, cy=y+18;
    const Rect play{x,y,44,36};
    const bool hover = play.contains(input_->mouse);
    hand_ |= hover;
    fill(play,hover ? ink : accent,6);
    if (playing) {
        fill({x+15,y+10,5,16},on_accent,1);
        fill({x+24,y+10,5,16},on_accent,1);
    } else draw->AddTriangleFilled({x+16,y+9},{x+16,y+27},{x+31,cy},on_accent);
    if (hover && input_->click) toggle();
    if (button({x+52,y,60,36},"单步")) {
        playing=false;
        advance();
    }
    if (button({x+120,y,60,36},"重置")) reset(pair.scene());
    if (pair.scene()!=pd::Scene::free_drag && option({end-230,y,76,36},"循环",loop)) loop=!loop;
    const char* titles[]={"0.25×","0.5×","1×"};
    for (int i=0;i<3;++i) {
        if (button({end-147+i*50,y,47,36},titles[i],speed_==i)) speed_=i;
    }
}

void Desktop::progress(Rect r) {
    const float x=r.x+10, end=r.x+r.w-10, cy=r.y+28;
    const auto n = pair.latest().step;
    const auto scene=pair.scene();
    const bool driven=scene!=pd::Scene::free_drag;
    const char* phase=n<=24 ? scenes[int(scene)] : n<=48 ? "保持" : "回弹";
    if (!driven) phase="自由";
    if (scene==pd::Scene::indentation) phase=n<=24 ? "下压" : n<=48 ? "保持" : n<=72 ? "撤回" : "恢复";
    if (scene==pd::Scene::drop) {
        const bool contact=pair.latest().samples[0].contacts || pair.latest().samples[1].contacts;
        phase=contact ? "接触" : "腾空";
    }
    text(x+202,cy,phase,ink,15,font.bold);
    const float start=x+248, span=end-338-start;
    if (driven) {
        fill({start,cy-2,span,4},track,2);
        const float dx=span*float(n)/pd::CompressionRig::total_steps;
        if (dx>0) fill({start,cy-2,dx,4},accent,2);
        dot(start+dx,cy,5,accent);
    } else {
        text(start,cy,linked ? "联动拖动" : "独立拖动",subtle,14);
    }
    text(end-247,cy,driven ? fmt("%d / 108",int(n)) : fmt("%.2f s",double(n)/60),
         subtle,15,font.digits,1);
}

void Desktop::graph(Rect r) {
    card(r);
    const auto& points=pair.history();
    const double now=double(points.back().step);
    const bool driven=pair.scene()!=pd::Scene::free_drag;
    const double span=driven ? pd::CompressionRig::total_steps : pd::Comparison::window;
    const double first=std::max(0.0,now-span);
    text(r.x+18,r.y+27,"实时曲线",ink,18,font.bold);
    for (int i=0;i<(pair.collision_scene() ? 5 : 4);++i) {
        const char* title=metrics[i];
        if (i==1 && pair.scene()==pd::Scene::drop) title="顶面 Y";
        if (i==3 && pair.scene()==pd::Scene::shear) title="剪切力";
        if (i==3 && pair.scene()==pd::Scene::twist) title="扭矩";
        if (button({r.x+115+i*79,r.y+12,75,30},title,metric==i)) metric=i;
    }
    const Rect plot{r.x+63,r.y+60,r.w-92,r.h-89};
    const bool inspect=plot.contains(input_->mouse);
    const int cursor=inspect ? std::clamp(int(std::round((input_->mouse.x()-plot.x)*span/plot.w)),
                                          0,int(points.size())-1) : int(points.size())-1;
    for (int i=0;i<2;++i) {
        const auto val=value(points[cursor].samples[i],metric,pair.scene());
        const float px=r.x+r.w-230+i*115;
        dot(px,r.y+27,4,sample[i]);
        text(px+12,r.y+27,fmt(metric>=3 ? "%c   %.2f" : "%c   %.3f",'A'+i,val),sample[i],17,font.digits);
    }
    double low=metric<2 ? 0.6 : metric==2 ? 0.8 : -2;
    double high=metric==0 ? 1.2 : metric==1 ? 1.4 : metric==2 ? 1.2 : 2;
    if (metric==4) { low=0; high=4; }
    for (auto& p:points) for (auto& s:p.samples) {
        const double v=value(s,metric,pair.scene());
        const double unit=metric==3 ? 2.0 : metric==4 ? 4.0 : 0.1;
        if (v<low) low=std::floor(v/unit)*unit;
        if (v>high) high=std::ceil(v/unit)*unit;
    }
    const auto px=[&](double n) {return plot.x+plot.w*float((n-first)/span);};
    const auto py=[&](double v) {return plot.y+plot.h*float((high-v)/(high-low));};
    if (driven && pair.scene()!=pd::Scene::drop) fill({px(24),plot.y,px(48)-px(24),plot.h},IM_COL32(152,180,209,15));
    for (int i=0;i<=4;++i) {
        const double v=low+(high-low)*i/4;
        line(plot.x,py(v),plot.x+plot.w,py(v),border);
        text(plot.x-10,py(v),fmt(metric==4 ? "%.0f" : metric==3 ? "%.1f" : "%.2f",v),soft,13,font.digits,1);
    }
    for (int i=0;i<=6;++i) {
        const double n=first+span*i/6;
        text(px(n),plot.y+plot.h+14,fmt("%.1fs",n/60),soft,13,font.digits,0.5f);
    }
    for (int i=0;i<2;++i) {
        ImVec2 last{};
        for (const auto& p : points) {
            ImVec2 cur{px(double(p.step)),py(value(p.samples[i],metric,pair.scene()))};
            if (&p!=&points.front()) draw->AddLine(last,cur,sample[i],2.3f);
            last=cur;
        }
        dot(last.x,last.y,4,sample[i]);
    }
    if (inspect) {
        const auto& point=points[cursor];
        const float marker=px(double(point.step));
        line(marker,plot.y,marker,plot.y+plot.h,soft);
        for (int i=0;i<2;++i) dot(marker,py(value(point.samples[i],metric,pair.scene())),5,sample[i]);
        const float tx=std::clamp(marker-28,plot.x,plot.x+plot.w-56);
        fill({tx,plot.y-11,56,21},track,4);
        label({tx,plot.y-11,56,21},fmt("%.2fs",point.step/60.0),ink,13);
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
    auto hit=v.pick(pair.mesh(),pair.solver(i).state().positions,input_->mouse);
    if (hit && pair.scene()==pd::Scene::indentation) {
        const auto tip=pair.obstacle(int(pair.latest().step));
        if (v.occluded(input_->mouse,hit->depth,tip.origin,tip.radius)) return {};
    }
    return hit;
}

void Desktop::draw_sample(Renderer& renderer,const View& view,int i) {
    const Rect r=view.rect;
    const float x=r.x+16, y=r.y+15, right=r.x+r.w-16;
    const auto& read=pair.latest().samples[i];
    const auto hit=!turning_ && !pair.grab() ?
        pick(view,i) : std::optional<Hit>{};
    renderer.scene(pair,i,view,edges,heatmap,hit ? hit->face : -1,smooth_);
    draw->PushClipRect({r.x,r.y},{r.x+r.w,r.y+r.h},true);
    if (anchors_) {
        const auto& solver=pair.solver(i);
        for (int id:solver.fixed_vertices()) {
            const auto point=xy(view.project(solver.state().positions.row(id).transpose()));
            const U c=pair.rig().top(id) ? IM_COL32(255,222,101,255) : IM_COL32(132,175,255,255);
            dot(point.x,point.y,4,IM_COL32(18,24,42,225));
            dot(point.x,point.y,2.7f,c);
        }
    }
    fill({x,y,27,27},sample[i],6);
    label({x,y,27,27},i==0 ? "A" : "B",on_accent,17,font.digits);
    text(x+38,y+13,names[preset(pair.solver(i).parameters())],ink,18,font.bold);
    if (read.inverted || read.fallbacks) {
        text(right,y+13,fmt("翻转 %d  回退 %d",read.inverted,int(read.fallbacks)),warning,15,nullptr,1);
    } else if (hit) {
        const int e=pair.mesh().boundary()[hit->face].element;
        text(right,y+13,fmt("单元 %d   J %.3f",e,pair.volumes(i)[e]),ink,14,nullptr,1);
        hand_=true;
        const ImVec2 m=xy(input_->mouse);
        draw->AddCircle(m,6,ink,16,1.5f);
    } else if (read.corrections) {
        text(right,y+13,fmt("修正 %d   J %.2f",read.corrections,read.min_j),sample[1],14,nullptr,1);
    } else {
        text(right,y+13,fmt("最小 J   %.3f",read.min_j),subtle,15,nullptr,1);
    }
    if (pair.collision_scene()) {
        if (markers_) {
            const auto& q=pair.solver(i).state().positions;
            for (const auto& p : pair.contact(i).points) {
                const ImVec2 pos=xy(view.project(q.row(p.vertex).transpose()));
                const float radius=2.f+2.2f*std::sqrt(float(std::min(p.reaction,4.0)));
                dot(pos.x,pos.y,radius+3,IM_COL32(255,97,81,70));
                dot(pos.x,pos.y,radius+1,IM_COL32(74,27,42,225));
                dot(pos.x,pos.y,radius,IM_COL32(255,99,92,255));
                dot(pos.x,pos.y,1.2f,IM_COL32(255,246,205,255));
            }
        }
        if (r.w>=480 || (!hit && !read.inverted && !read.fallbacks)) {
            const auto description=fmt(r.w<480 ? "%d 点  F %.2f" : "%d 点    法向力  %.2f",
                                       read.contacts,read.contact_force);
            const float cx=r.x+0.525f*r.w;
            const float width=r.w<480 ? 108.f : 164.f;
            fill({cx-width/2,y+1,width,26},IM_COL32(35,48,66,230),6);
            dot(cx-width/2+11,y+14,3,read.contacts ? warning : soft);
            text(cx+6,y+13,description,ink,14,nullptr,0.5f);
        }
    }
    if (const auto& g=pair.grab(); g && (g->linked || g->sample==i)) {
        auto at=xy(view.project(pair.point(i,g->face,g->weights)));
        auto to=xy(view.project(g->origin[i]+g->offset));
        draw->AddLine(at,to,ink,2);
        draw->AddCircle(to,7,ink,24,2);
        dot(at.x,at.y,4,sample[i]);
    }
    const V2 o(r.x+45,r.y+r.h-83);
    const U colors[]={IM_COL32(245,112,113,255),IM_COL32(120,220,166,255),IM_COL32(109,163,255,255)};
    for (int j=0;j<3;++j) {
        const V2 axis(view.right[j],-view.up[j]);
        const auto p=xy(o+axis*23);
        draw->AddLine(xy(o),p,colors[j],1.6f);
        const auto name=xy(o+axis*35);
        text(name.x,name.y,std::string(1,char('X'+j)),colors[j],12,font.digits,0.5f);
    }
    dot(o.x(),o.y(),2,ink);
    const float cy=r.y+r.h-23;
    fill({r.x,cy-22,r.w,45},IM_COL32(16,25,39,236));
    line(r.x,cy-22,r.x+r.w,cy-22,border);
    const double values[]={read.volume, read.height, read.width};
    const char* labels[]={"体积比",pair.scene()==pd::Scene::drop ? "顶面 Y" : "高度比","宽度比"};
    for (int k=0;k<3;++k) {
        const float l=r.x+r.w/3*k;
        if (k>0) line(l,cy-9,l,cy+9,border);
        text(l+r.w/6-4,cy,labels[k],subtle,14,nullptr,1);
        text(l+r.w/6+4,cy,fmt("%.3f",values[k]),k==0 ? sample[i] : ink,17,font.digits);
    }
    outline(r,border,5);
    draw->PopClipRect();
}

void Desktop::interact(const Layout& layout) {
    const auto& in=*input_;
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
        pair.move(view(layout.scenes[g->sample]).displacement(in.mouse-anchor_));
    }
    last_=in.mouse;
}

void Desktop::frame(Renderer& renderer,const Fonts& fonts,const Input& input,double dt) {
    font=fonts;
    input_=&input;
    hand_=false;
    const auto display=ImGui::GetIO().DisplaySize;
    draw=ImGui::GetForegroundDrawList();
    const Layout layout(display.x,display.y);
    fps_=ImGui::GetIO().Framerate;
    try {
        model_bar(layout);
        interact(layout);
        tools(layout);
        inspector(layout.panel);
        transport(layout.transport);
        const double h=pair.solver(0).parameters().time_step;
        if (playing) {
            accumulator_+=std::min(dt,0.2)*speeds[speed_];
            int steps=0;
            while (accumulator_>=h && steps<4 && playing) {
                accumulator_-=h;
                advance();
                ++steps;
            }
            if (accumulator_>=h) accumulator_=std::fmod(accumulator_,h);
        } else accumulator_=0;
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
        fill({a.x+6,a.y+52,layout.tools.w-12,38},IM_COL32(87,28,42,250),5);
        draw->PushClipRect({a.x+14,a.y+52},{a.x+layout.tools.w-88,a.y+90},true);
        text(a.x+18,a.y+71,msg,ink,15);
        draw->PopClipRect();
        if (file && button({a.x+layout.tools.w-76,a.y+56,64,30},"关闭")) import_error.clear();
    }
    if (turning_ || pair.grab()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    else if (hand_) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
}

}  // namespace viewer
