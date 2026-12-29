#pragma once

#include "camera.hpp"
#include "pd/comparison.hpp"

#include <glad/glad.h>
#include <filesystem>
#include <string>

namespace viewer {

using Color = Eigen::Vector3f;
Color volume_color(double j);

enum class Edges { none, surface, all };

class Renderer {
public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    void begin(int width, int height, double ratio_x, double ratio_y);
    void scene(const pd::Comparison& pair, int index, const View& view,
               Edges edges, bool heatmap, int hovered_face, bool smooth);
    void finish(bool visible);
    std::vector<unsigned char> pixels() const;
    void save(const std::filesystem::path& path) const;
    [[nodiscard]] std::size_t edge_count() const { return edges_.size(); }

private:
    GLuint solid_{}, floor_{}, vao_{}, vbo_{};
    GLuint shadow_{}, shadow_fbo_{}, shadow_map_{};
    GLuint fbo_{}, color_{}, depth_{}, resolved_{}, image_{};
    int width_{}, height_{};
    double ratio_x_{}, ratio_y_{};
    std::shared_ptr<const pd::TetMesh> mesh_;
    std::vector<std::array<int,2>> edges_;
    std::vector<int> groups_;
    std::vector<Color> normals_;
    void topology(const std::shared_ptr<const pd::TetMesh>& mesh);
};

}  // namespace viewer
