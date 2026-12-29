#pragma once

#include "pd/mesh.hpp"

#include <Eigen/Geometry>
#include <optional>
#include <algorithm>
#include <cmath>

namespace viewer {

using V2 = Eigen::Vector2d;
using V3 = Eigen::Vector3d;

struct Rect {
    float x, y, w, h;
    bool contains(const V2& p) const {
        return x <= p.x() && p.x() < x + w && y <= p.y() && p.y() < y + h;
    }
    V2 center() const { return {x + w/2, y + h/2}; }
};

struct Camera {
    double yaw = 0.61, pitch = 0.37, zoom = 1.0;
    void rotate(const V2& delta) {
        yaw -= delta.x() * 0.009;
        pitch = std::clamp(pitch + delta.y()*0.008, 0.06, 1.48);
    }
    void scroll(double amount) {
        zoom = std::clamp(zoom * std::pow(1.1, amount), 0.52, 2.8);
    }
};

struct Hit {
    int face;
    V3 weights;
    double depth;
};

// Orthographic frame shared by the shader, screen-plane dragging and picking.
// Screen coordinates use logical pixels with the origin at the top left.
struct View {
    Rect rect;
    double scale;
    V3 center{0,0.46,0};
    V3 right, up, eye;
    Eigen::Matrix4f matrix;

    View(const Camera& camera, Rect area, double height=0.46, double extent=1.87, double offset=0,
         double diameter=2.1)
        : rect(area), center(offset,height,0) {
        const double c = std::cos(camera.yaw), s = std::sin(camera.yaw);
        const double t = std::cos(camera.pitch);
        eye = V3(s*t, std::sin(camera.pitch), c*t);
        right = V3(c, 0, -s);
        up = eye.cross(right);
        scale = camera.zoom * std::min(area.w/diameter, (area.h-66)/extent);
        matrix.setIdentity();
        matrix.block<1,3>(0,0) = (2*scale/area.w * right).cast<float>().transpose();
        matrix.block<1,3>(1,0) = (2*scale/area.h * up).cast<float>().transpose();
        matrix.block<1,3>(2,0) = (-0.1 * std::min(1.0,2.1/diameter) * eye).cast<float>().transpose();
        matrix.block<3,1>(0,3) = -matrix.topLeftCorner<3,3>() * center.cast<float>();
    }

    V2 project(const V3& point) const {
        const V3 d = point - center;
        return rect.center() + scale * V2(right.dot(d), -up.dot(d));
    }

    V3 displacement(const V2& delta) const {
        return (right*delta.x() - up*delta.y()) / scale;
    }

    bool occluded(const V2& mouse, double depth, const V3& sphere, double radius) const {
        const V3 offset = sphere-center-displacement(mouse-rect.center());
        const double along = eye.dot(offset);
        const double d2 = radius*radius - (offset-along*eye).squaredNorm();
        return d2 >= 0 && along + std::sqrt(d2) > depth;
    }

    std::optional<Hit> pick(const pd::TetMesh& mesh, const pd::Positions& q, const V2& mouse) const {
        if (!rect.contains(mouse)) return {};
        const V3 origin = center + displacement(mouse - rect.center());
        std::optional<Hit> closest;
        int id = -1;
        for (const auto& face : mesh.boundary()) {
            ++id;
            const auto& f = face.vertices;
            const V3 a = q.row(f[0]), b = q.row(f[1]), c = q.row(f[2]);
            const V3 normal = (b-a).cross(c-a);
            const double area = normal.dot(eye);
            if (std::abs(area) < 1e-12) continue;
            const double depth = normal.dot(a-origin)/area;
            if (closest && closest->depth >= depth) continue;
            const V3 d = origin + depth * eye - a;
            const double u = d.cross(c-a).dot(eye)/area;
            const double v = (b-a).cross(d).dot(eye)/area;
            V3 w(1-u-v, u, v);
            if (w.minCoeff() < -1e-9) continue;
            w = w.cwiseMax(0.0);
            closest = Hit{id, w / w.sum(), depth};
        }
        return closest;
    }
};

}  // namespace viewer
