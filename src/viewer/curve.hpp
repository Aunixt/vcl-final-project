#pragma once

#include "pd/comparison.hpp"

namespace viewer {

// Keep the legend, hover readout and both traces on the same physical quantity.
enum class Metric { volume, height, width, elastic, contact };

struct Curve {
    const char* title;
    double pd::Reading::*field;

    double operator()(const pd::Reading& r) const { return r.*field; }
};

inline Curve curve_for(const pd::Comparison& pair, Metric metric) {
    const auto scene = pair.trial_scene();
    using pd::Reading;
    switch (metric) {
        case Metric::height:
            return {scene == pd::Scene::drop ? "顶面 Y" : "高度比", &Reading::height};
        case Metric::width: return {"中部宽度", &Reading::width};
        case Metric::elastic:
            if (scene == pd::Scene::twist) return {"扭矩", &Reading::torque};
            if (scene == pd::Scene::shear) return {"剪切力", &Reading::shear};
            return {"恢复力", &Reading::force};
        case Metric::contact: return {"接触力", &Reading::contact_force};
        default: return {"体积比", &Reading::volume};
    }
}

}  // namespace viewer
