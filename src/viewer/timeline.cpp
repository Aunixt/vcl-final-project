#include "desktop.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
using namespace ui;
using Rig = pd::CompressionRig;

namespace {

// 两条曲线共用初始纵轴范围，超出时按对应物理量的刻度向外取整。
struct Scale {
    double low, high, increment;
    const char* format;
};

Scale initial_scale(Metric metric) {
    switch (metric) {
        case Metric::height:  return {0.6, 1.4, 0.1, "%.2f"};
        case Metric::width:   return {0.8, 1.2, 0.1, "%.2f"};
        case Metric::elastic: return {-2, 2, 2, "%.1f"};
        case Metric::contact: return {0, 4, 4, "%.0f"};
        default:              return {0.6, 1.2, 0.1, "%.2f"};
    }
}

}  // namespace

void Desktop::transport(Rect r) {
    canvas_.card(r);
    const float x=r.x+10, y=r.y+10, end=r.x+r.w-10, cy=y+18;
    const Rect play{x,y,44,36};
    const bool hover = play.contains(input_.mouse);
    hand_ |= hover;
    canvas_.fill(play,hover ? ink : accent,6);
    if (playing) {
        canvas_.fill({x+15,y+10,5,16},on_accent,1);
        canvas_.fill({x+24,y+10,5,16},on_accent,1);
    } else canvas_.draw->AddTriangleFilled({x+16,y+9},{x+16,y+27},{x+31,cy},on_accent);
    if (hover && input_.click) toggle();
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
    const char* phase=n<=Rig::load_steps ? scenes[int(scene)] : n<=Rig::held_until ? "保持" : "回弹";
    if (!driven) phase="自由";
    if (scene==pd::Scene::indentation) {
        phase=n<=Rig::load_steps ? "下压" : n<=Rig::held_until ? "保持" :
              n<=Rig::withdrawn_at ? "撤回" : "恢复";
    }
    if (scene==pd::Scene::drop) {
        const bool contact=pair.latest().samples[0].contacts || pair.latest().samples[1].contacts;
        phase=contact ? "接触" : "腾空";
    }
    canvas_.text(x+202,cy,phase,ink,15,canvas_.font.bold);
    const float start=x+248, span=end-338-start;
    if (driven) {
        canvas_.fill({start,cy-2,span,4},track,2);
        const float dx=span*float(n)/Rig::total_steps;
        if (dx>0) canvas_.fill({start,cy-2,dx,4},accent,2);
        canvas_.dot(start+dx,cy,5,accent);
    } else {
        canvas_.text(start,cy,linked ? "联动拖动" : "独立拖动",subtle,14);
    }
    canvas_.text(end-247,cy,driven ? fmt("%d / %d",int(n),Rig::total_steps) : fmt("%.2f s",seconds(n)),
         subtle,15,canvas_.font.digits,1);
}

void Desktop::graph(Rect r) {
    canvas_.card(r);
    const auto& points=pair.history();
    const bool driven=pair.scene()!=pd::Scene::free_drag;
    const double span=driven ? Rig::total_steps : pd::Comparison::window;
    // 受控实验显示完整时间轴，自由拖动时按最多 window 个间隔滑动。
    // 历史首点就是当前窗口起点，游标偏移可直接用作 deque 下标。
    const double first=double(points.front().step);
    canvas_.text(r.x+18,r.y+27,"实时曲线",ink,18,canvas_.font.bold);
    for (int i=0;i<(pair.collision_scene() ? 5 : 4);++i) {
        const auto tab=Metric(i);
        if (button({r.x+115+i*79,r.y+12,75,30},curve_for(pair,tab).title,metric==tab)) metric=tab;
    }
    const auto curve=curve_for(pair,metric);
    const bool load=metric==Metric::elastic || metric==Metric::contact;
    const Rect plot{r.x+63,r.y+60,r.w-92,r.h-89};
    const bool inspect=plot.contains(input_.mouse);
    const int cursor=inspect ? std::clamp(int(std::round((input_.mouse.x()-plot.x)*span/plot.w)),
                                          0,int(points.size())-1) : int(points.size())-1;
    for (int i=0;i<2;++i) {
        const auto val=curve(points[cursor].samples[i]);
        const float px=r.x+r.w-230+i*115;
        canvas_.dot(px,r.y+27,4,sample[i]);
        canvas_.text(px+12,r.y+27,fmt(load ? "%c   %.2f" : "%c   %.3f",'A'+i,val),sample[i],17,canvas_.font.digits);
    }
    auto [low,high,unit,format]=initial_scale(metric);
    for (const auto& p:points) for (const auto& s:p.samples) {
        const double v=curve(s);
        if (v<low) low=std::floor(v/unit)*unit;
        if (v>high) high=std::ceil(v/unit)*unit;
    }
    const auto px=[&](double n) {return plot.x+plot.w*float((n-first)/span);};
    const auto py=[&](double v) {return plot.y+plot.h*float((high-v)/(high-low));};
    if (driven && pair.scene()!=pd::Scene::drop) {
        const float start=px(Rig::load_steps);
        canvas_.fill({start,plot.y,px(Rig::held_until)-start,plot.h},IM_COL32(152,180,209,15));
    }
    for (int i=0;i<=4;++i) {
        const double v=low+(high-low)*i/4;
        canvas_.line(plot.x,py(v),plot.x+plot.w,py(v),border);
        canvas_.text(plot.x-10,py(v),fmt(format,v),soft,13,canvas_.font.digits,1);
    }
    for (int i=0;i<=6;++i) {
        const double n=first+span*i/6;
        canvas_.text(px(n),plot.y+plot.h+14,fmt("%.1fs",seconds(n)),soft,13,canvas_.font.digits,0.5f);
    }
    for (int i=0;i<2;++i) {
        ImVec2 last{};
        for (const auto& p : points) {
            ImVec2 cur{px(double(p.step)),py(curve(p.samples[i]))};
            if (&p!=&points.front()) canvas_.draw->AddLine(last,cur,sample[i],2.3f);
            last=cur;
        }
        canvas_.dot(last.x,last.y,4,sample[i]);
    }
    if (inspect) {
        const auto& point=points[cursor];
        const float marker=px(double(point.step));
        canvas_.line(marker,plot.y,marker,plot.y+plot.h,soft);
        for (int i=0;i<2;++i) canvas_.dot(marker,py(curve(point.samples[i])),5,sample[i]);
        const float tx=std::clamp(marker-28,plot.x,plot.x+plot.w-56);
        canvas_.fill({tx,plot.y-11,56,21},track,4);
        canvas_.label({tx,plot.y-11,56,21},fmt("%.2fs",seconds(point.step)),ink,13);
    }
}

}  // namespace viewer
