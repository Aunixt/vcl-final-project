#include "desktop.hpp"
#include "files.hpp"
#include "pd/models.hpp"

#include <algorithm>

namespace viewer {
using namespace ui;

void Desktop::model_details(const Layout& layout) {
    const Rect r=layout.panel;
    const float x=r.x+18,w=r.w-36,y=r.y,foot=r.y+r.h;
    const auto& rig=pair.rig();
    const auto& mesh=pair.mesh();
    const bool voxel=pd::is_obj(source_);
    const int base=int(rig.fixed(pd::CompressionRig::total_steps).size());
    const int crown=int(rig.fixed(0).size())-base;
    canvas_.text(x,y+75,models[model_],ink,19,canvas_.font.bold);
    canvas_.text(x+w,y+75,voxel ? "体素近似" : "四面体网格",accent,14,nullptr,1);
    canvas_.draw->PushClipRect({x,y+91},{x+w,y+120},true);
    canvas_.text(x,y+104,model_==0 ? "内置规则网格" : filename_utf8(source_),subtle,15);
    canvas_.draw->PopClipRect();
    canvas_.line(x,y+128,x+w,y+128,border);
    const float pitch=layout.model_pitch();
    const auto row=[&](int i,const char* title,const std::string& number) {
        const float cy=y+146+i*pitch;
        canvas_.text(x,cy,title,subtle,15);
        canvas_.text(x+w,cy,number,ink,16,canvas_.font.digits,1);
    };
    row(0,"顶点 / 四面体",fmt("%d  /  %d",int(mesh.vertices().rows()),int(mesh.elements().size())));
    row(1,"表面三角形",std::to_string(mesh.boundary().size()));
    const auto& e=rig.extents();
    row(2,"宽 / 高 / 深",fmt("%.2f  /  1  /  %.2f",e.x(),e.z()));
    row(3,"初始体积",fmt("%.4f",mesh.volume()));
    row(4,"上 / 下夹持点",fmt("%d  /  %d",crown,base));
    canvas_.line(x,y+154+4.6f*pitch,x+w,y+154+4.6f*pitch,border);
    if (option(layout.model_option(0),"显示当前固定点",anchors_)) anchors_=!anchors_;
    if (option(layout.model_option(1),"平滑表面光照",smooth_)) smooth_=!smooth_;
    if (option(layout.model_option(2),"翻转保护 · 切换后重置",pair.loading().guard_orientation)) {
        // 单独切换保护时保留加载面板中尚未应用的其他草稿。
        auto applied=pair.loading();
        applied.guard_orientation=!applied.guard_orientation;
        pair.set_loading(applied);
        loads_.guard_orientation=applied.guard_orientation;
        accumulator_=smoothed_ms_=0;
        error.clear();
    }
    if (voxel) {
        canvas_.text(x,foot-265,"最长轴体素数",subtle,15);
        for (int i=0;i<3;++i) {
            const int count=5+2*i;
            if (button({x+w-125+i*43,foot-281,39,31},std::to_string(count).c_str(),
                       resolution_==count)) resolution_=count;
        }
        if (button({x,foot-227,w,37},"重新生成体网格",resolution_!=applied_resolution_)) {
            switch_to(model_,source_);
        }
    } else {
        canvas_.text(x,foot-259,"拖入文件或点击顶部的导入按钮",ink,14);
        canvas_.text(x,foot-228,".mesh   .msh   .node / .ele",subtle,16,canvas_.font.digits);
        canvas_.text(x,foot-196,"闭合 OBJ 表面将使用体素近似",subtle,14);
    }
}

void Desktop::loading(const Layout& layout) {
    const Rect r=layout.panel;
    const float x=r.x+18, w=r.w-36, y=r.y, foot=r.y+r.h;
    const auto scene=pair.scene();
    const char* titles[]={"夹具压缩","单轴拉伸","水平剪切","绕 Y 轴扭转","自由落地","球形压头","自由拖动"};
    const char* descriptions[]={
        "固定底面，沿 Y 轴压缩顶面","固定底面，沿 Y 轴提升顶面",
        "固定底面，沿 X 轴平移顶面","固定底面，绕中心旋转顶面",
        "无固定点，重力加速度为 9.81","半径 0.38，沿中心线下压","底面固定，鼠标控制施力位置"};
    canvas_.text(x,y+79,titles[int(scene)],ink,19,canvas_.font.bold);
    canvas_.text(x+w,y+79,"双样品同步",accent,14,nullptr,1);
    canvas_.text(x,y+113,descriptions[int(scene)],subtle,14);
    canvas_.line(x,y+137,x+w,y+137,border);
    const float pitch=layout.load_pitch();
    const auto control=[&](int i,const char* name,double& v,double lo,double hi) {
        slider(6+i,layout.load_slider(i),name,v,lo,hi);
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
            canvas_.text(x,y+172,"按住左键拖动表面，松开后回弹。",ink,14);
            canvas_.text(x,y+207,"关闭联动可单独操作一个样品。",subtle,14);
            return;
    }
    // 物理步号与时间范围共用夹具定义，播放倍率只改变墙钟耗时。
    using Rig = pd::CompressionRig;
    const auto period = [&](int begin, int end) {
        return fmt("%.1f – %.1f s", seconds(begin), seconds(end));
    };
    if (pair.collision_scene()) {
        if (scene==pd::Scene::indentation && r.h>695) {
            const float top=y+2*pitch+177;
            canvas_.text(x,top,"下压与保持",ink,15);
            canvas_.text(x+w,top,period(0,Rig::held_until),subtle,16,canvas_.font.digits,1);
            canvas_.text(x,top+35,"撤回与恢复",ink,15);
            canvas_.text(x+w,top+35,period(Rig::held_until,Rig::total_steps),subtle,16,canvas_.font.digits,1);
        }
        if (option({x,foot-282,w,31},"标记接触点",markers_)) markers_=!markers_;
        canvas_.text(x,foot-231,"圆点越大，局部法向力越大",subtle,14);
    } else {
        const float start=y+pitch+181;
        const char* phases[]={"平滑加载","保持位移","释放回弹"};
        constexpr int bounds[]={0,Rig::load_steps,Rig::held_until,Rig::total_steps};
        for (int i=0;i<3;++i) {
            const float cy=start+i*40;
            canvas_.dot(x+5,cy,3,accent);
            canvas_.text(x+19,cy,phases[i],subtle,15);
            canvas_.text(x+w,cy,period(bounds[i],bounds[i+1]),ink,16,canvas_.font.digits,1);
        }
    }
    if (button({x,foot-210,78,37},"加载默认")) {
        // 翻转保护属于“模型”选项。重设加载参数不应悄悄改变该实验条件。
        loads_={};
        loads_.guard_orientation=pair.loading().guard_orientation;
    }
    const bool pending=loads_!=pair.loading();
    if (button({x+86,foot-210,w-86,37},pending ? "应用并重置" : "已应用",pending) && pending) {
        pair.set_loading(loads_);
        accumulator_=smoothed_ms_=0;
        error.clear();
    }
}

void Desktop::material(const Layout& layout) {
    const Rect r=layout.panel;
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
    slider(0,layout.material_slider(0),"形状恢复刚度",edit.stiffness,10,180);
    slider(1,layout.material_slider(1),"体积保持刚度",edit.volume.stiffness,0,600);
    double tolerance = edit.volume.upper-1;
    slider(2,layout.material_slider(2),"体积比容差",tolerance,0,0.25);
    if (slider_ == 2) {
        edit.volume.lower = 1-tolerance;
        edit.volume.upper = 1+tolerance;
    }
    slider(3,layout.material_slider(3),"应变限制刚度",edit.strain.stiffness,0,400);
    slider(4,layout.material_slider(4),"主伸长下限",edit.strain.lower,0.55,1);
    slider(5,layout.material_slider(5),"主伸长上限",edit.strain.upper,1,1.5);
    const bool pending = edit != pair.solver(active).parameters();
    const Rect apply{x,apply_y,w,37};
    if (pending) {
        const bool hover = apply.contains(input_.mouse);
        canvas_.fill(apply,hover ? ink : accent,6);
        canvas_.label(apply,"应用参数并重置",on_accent,16,canvas_.font.bold);
        hand_ |= hover;
        if (hover && input_.click) {
            pair.configure(active,edit);
            accumulator_=0;
            smoothed_ms_=0;
            error.clear();
        }
    } else {
        canvas_.fill(apply,IM_COL32(29,44,59,255),6);
        canvas_.label(apply,"当前参数已应用",subtle,15);
    }
}

void Desktop::inspector(const Layout& layout) {
    const Rect r=layout.panel;
    canvas_.card(r);
    const float x=r.x+18, w=r.w-36, y=r.y, foot=r.y+r.h;
    const char* titles[]={"材料","加载","模型"};
    for (int i=0;i<3;++i) {
        const float pitch=(w+6)/3;
        if (button({x+pitch*i,y+10,pitch-6,31},titles[i],active_panel_==Panel(i))) active_panel_=Panel(i);
    }
    if (active_panel_==Panel::loading) loading(layout);
    else if (active_panel_==Panel::model) model_details(layout);
    else material(layout);
    canvas_.line(x,foot-157,x+w,foot-157,border);
    canvas_.text(x,foot-131,"每步迭代",subtle,15);
    constexpr int counts[]={3,5,10,20};
    for (int k=0;k<4;++k) {
        const float dx=(w-74)/4;
        if (button({x+76+dx*k,foot-146,dx-4,30},std::to_string(counts[k]).c_str(),
                   iterations==counts[k])) iterations = counts[k];
    }
    if (option({x,foot-111,w,32},"联动拖动两个样品",linked)) linked = !linked;
    canvas_.line(x,foot-70,x+w,foot-70,border);
    canvas_.text(x,foot-48,"左键拖动物体   ·   右键旋转",subtle,14);
    canvas_.text(x,foot-24,"滚轮缩放   ·   空格播放 / 暂停",subtle,14);
}

}  // namespace viewer
