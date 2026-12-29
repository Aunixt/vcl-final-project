#include "desktop.hpp"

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
constexpr const char* metrics[] = {"体积比","高度比","中部宽度","恢复力"};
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
double value(const pd::Reading& reading,int metric) {
    switch (metric) {
        case 1: return reading.height;
        case 2: return reading.width;
        case 3: return reading.force;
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
    builder.AddText("·×上下两个中主义代伸位体保停元全具刚制前力加动单压参双变叠右品四回复夹定实室容宽小左差已并应度弹当形循性恢拖持播放数料旋时暂曲最材样格框步每比求滚点物状独环用由着积空立线缩置翻联自色行表视角解设请转轮运迭退部重键长限面顶项验高，");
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
    const float pos = r.w*float((v-lo)/(hi-lo));
    fill({r.x,y-2,r.w,4},track,2);
    if (pos>0) fill({r.x,y-2,pos,4},sample[active],2);
    dot(r.x+pos,y,held || hover ? 7 : 5,sample[active]);
    dot(r.x+pos,y,2,ink);
}

void Desktop::header(float width) {
    fill({0,0,width,64},IM_COL32(15,22,34,255));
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
    text(243,32,"PROJECTIVE  DYNAMICS",subtle,16,font.digits);
    text(width-563,32,"125 顶点   /   384 四面体",subtle,15);
    text(width-350,32,fmt("双样品  %.2f ms", smoothed_ms_),ink,15);
    text(width-204,32,fmt("%.0f FPS",fps_),subtle,16,font.digits);
    dot(width-87,32,4,playing ? accent : sample[1]);
    text(width-74,32,playing ? "运行中" : "已暂停",playing ? accent : sample[1],15);
}

void Desktop::tools(Rect r) {
    card(r);
    const float x=r.x+10, y=r.y+9, end=r.x+r.w-10;
    for (int i=0;i<2;++i) {
        const auto mode = i == 0 ? pd::Scene::compression : pd::Scene::free_drag;
        if (button({x+88*i,y,84,34},i == 0 ? "夹具压缩" : "自由拖动",pair.scene()==mode)) {
            reset(mode);
        }
    }
    if (option({x+190,y,114,34},"体积着色",heatmap)) heatmap = !heatmap;
    const char* titles[]={"实体","表面线","全线框"};
    for (int i=0;i<3;++i) {
        if (button({end-299+67*i,y,63,34},titles[i],int(edges)==i)) edges = Edges(i);
    }
    if (button({end-89,y,89,34},"复位视角")) camera = {};
    if (heatmap) {
        const float l=x+319, span=end-318-l;
        for (int i=0;i<96;++i) {
            const auto c = volume_color(0.65+0.7*i/95.0);
            fill({l+i*span/96,y+5,span/96+1,7},ImGui::ColorConvertFloat4ToU32({c.x(),c.y(),c.z(),1}));
        }
        text(l,y+23,"0.65",subtle,13);
        text(l+span/2,y+23,"J = 1",ink,13,nullptr,0.5f);
        text(l+span,y+23,"1.35",subtle,13,nullptr,1);
    }
}

void Desktop::inspector(Rect r) {
    card(r);
    const float x=r.x+18, w=r.w-36, y=r.y, foot=r.y+r.h;
    text(x,y+27,"材料参数",ink,19,font.bold);
    text(x+w,y+27,"样品独立设置",soft,14,nullptr,1);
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
    if (pair.scene()==pd::Scene::compression && option({end-230,y,76,36},"循环",loop)) loop=!loop;
    const char* titles[]={"0.25×","0.5×","1×"};
    for (int i=0;i<3;++i) {
        if (button({end-147+i*50,y,47,36},titles[i],speed_==i)) speed_=i;
    }
}

void Desktop::progress(Rect r) {
    const float x=r.x+10, end=r.x+r.w-10, cy=r.y+28;
    const auto n = pair.latest().step;
    const bool compression = pair.scene()==pd::Scene::compression;
    text(x+202,cy,compression ? (n<=24 ? "压缩" : n<=48 ? "保持" : "回弹") : "自由",ink,15,font.bold);
    const float start=x+248, span=end-338-start;
    if (compression) {
        fill({start,cy-2,span,4},track,2);
        const float dx=span*float(n)/pd::CompressionRig::total_steps;
        if (dx>0) fill({start,cy-2,dx,4},accent,2);
        dot(start+dx,cy,5,accent);
    } else {
        text(start,cy,linked ? "联动拖动" : "独立拖动",subtle,14);
    }
    text(end-247,cy,compression ? fmt("%d / 108",int(n)) : fmt("%.2f s",double(n)/60),
         subtle,15,font.digits,1);
}

void Desktop::graph(Rect r) {
    card(r);
    const auto& points=pair.history();
    const double now=double(points.back().step);
    const bool driven=pair.scene()==pd::Scene::compression;
    const double span=driven ? pd::CompressionRig::total_steps : pd::Comparison::window;
    const double first=std::max(0.0,now-span);
    text(r.x+18,r.y+27,"实时曲线",ink,18,font.bold);
    for (int i=0;i<4;++i) {
        if (button({r.x+115+i*79,r.y+12,75,30},metrics[i],metric==i)) metric=i;
    }
    const Rect plot{r.x+63,r.y+60,r.w-92,r.h-89};
    const bool inspect=plot.contains(input_->mouse);
    const int cursor=inspect ? std::clamp(int(std::round((input_->mouse.x()-plot.x)*span/plot.w)),
                                          0,int(points.size())-1) : int(points.size())-1;
    for (int i=0;i<2;++i) {
        const auto val=value(points[cursor].samples[i],metric);
        const float px=r.x+r.w-230+i*115;
        dot(px,r.y+27,4,sample[i]);
        text(px+12,r.y+27,fmt(metric==3 ? "%c   %.2f" : "%c   %.3f",'A'+i,val),sample[i],17,font.digits);
    }
    double low=metric==0 ? 0.6 : metric==1 ? 0.6 : metric==2 ? 0.8 : -40;
    double high=metric==0 ? 1.2 : metric==1 ? 1.4 : metric==2 ? 1.2 : 60;
    for (auto& p:points) for (auto& s:p.samples) {
        const double v=value(s,metric);
        const double unit=metric==3 ? 10.0 : 0.1;
        if (v<low) low=std::floor(v/unit)*unit;
        if (v>high) high=std::ceil(v/unit)*unit;
    }
    const auto px=[&](double n) {return plot.x+plot.w*float((n-first)/span);};
    const auto py=[&](double v) {return plot.y+plot.h*float((high-v)/(high-low));};
    if (driven) fill({px(24),plot.y,px(48)-px(24),plot.h},IM_COL32(152,180,209,15));
    for (int i=0;i<=4;++i) {
        const double v=low+(high-low)*i/4;
        line(plot.x,py(v),plot.x+plot.w,py(v),border);
        text(plot.x-10,py(v),fmt(metric==3 ? "%.0f" : "%.2f",v),soft,13,font.digits,1);
    }
    for (int i=0;i<=6;++i) {
        const double n=first+span*i/6;
        text(px(n),plot.y+plot.h+14,fmt("%.1fs",n/60),soft,13,font.digits,0.5f);
    }
    for (int i=0;i<2;++i) {
        ImVec2 last{};
        for (const auto& p : points) {
            ImVec2 cur{px(double(p.step)),py(value(p.samples[i],metric))};
            if (&p!=&points.front()) draw->AddLine(last,cur,sample[i],2.3f);
            last=cur;
        }
        dot(last.x,last.y,4,sample[i]);
    }
    if (inspect) {
        const auto& point=points[cursor];
        const float marker=px(double(point.step));
        line(marker,plot.y,marker,plot.y+plot.h,soft);
        for (int i=0;i<2;++i) dot(marker,py(value(point.samples[i],metric)),5,sample[i]);
        const float tx=std::clamp(marker-28,plot.x,plot.x+plot.w-56);
        fill({tx,plot.y-11,56,21},track,4);
        label({tx,plot.y-11,56,21},fmt("%.2fs",point.step/60.0),ink,13);
    }
}

void Desktop::draw_sample(Renderer& renderer,const View& view,int i) {
    const Rect r=view.rect;
    const float x=r.x+16, y=r.y+15, right=r.x+r.w-16;
    const auto& read=pair.latest().samples[i];
    const auto hit=!turning_ && !pair.grab() ?
        view.pick(pair.mesh(),pair.solver(i).state().positions,input_->mouse) : std::optional<Hit>{};
    renderer.scene(pair,i,view,edges,heatmap,hit ? hit->face : -1);
    draw->PushClipRect({r.x,r.y},{r.x+r.w,r.y+r.h},true);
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
    } else {
        text(right,y+13,fmt("最小 J   %.3f",read.min_j),subtle,15,nullptr,1);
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
    const char* labels[]={"体积比","高度比","宽度比"};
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
    if (in.home) camera={};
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
        if (in.orbit && !pair.grab()) turning_=true;
        if (!pair.grab()) camera.scroll(in.wheel);
        if (in.click && !turning_ && in.mouse.y()>r.y+43) {
            const auto hit=View(camera,r).pick(pair.mesh(),pair.solver(i).state().positions,in.mouse);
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
        pair.move(View(camera,layout.scenes[g->sample]).displacement(in.mouse-anchor_));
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
        interact(layout);
        tools(layout.tools);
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
    for (int i=0;i<2;++i) draw_sample(renderer,View(camera,layout.scenes[i]),i);
    graph(layout.graph);
    if (!error.empty()) {
        const auto& a=layout.scenes[0];
        fill({a.x+6,a.y+52,layout.tools.w-12,38},IM_COL32(87,28,42,250),5);
        text(a.x+18,a.y+71,"求解已暂停，请重置   "+error,ink,15);
    }
    if (turning_ || pair.grab()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    else if (hand_) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
}

}  // namespace viewer
