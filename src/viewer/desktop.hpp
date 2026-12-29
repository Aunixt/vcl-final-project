#pragma once

#include "curve.hpp"
#include "render.hpp"
#include "widgets.hpp"

#include <array>
#include <filesystem>

namespace viewer {

struct Input {
    V2 mouse{-1,-1};
    bool click{}, held{}, orbit{}, rotating{};
    float wheel{};
    bool play{}, next{}, reset{}, wire{}, heat{}, home{};
};

struct Layout {
    Rect tools, panel, transport, graph;
    std::array<Rect,2> scenes;
    Layout(float width, float height);
    [[nodiscard]] Rect model_button(int i) const;
    [[nodiscard]] Rect tab(int i) const;
    [[nodiscard]] Rect coloring() const;
    [[nodiscard]] float model_pitch() const;
    [[nodiscard]] float load_pitch() const;
    [[nodiscard]] Rect model_option(int row) const;
    [[nodiscard]] Rect load_slider(int row) const;
    [[nodiscard]] Rect material_slider(int row) const;
};

class Desktop {
public:
    explicit Desktop(std::filesystem::path assets);
    pd::Comparison pair;
    Camera camera;
    int active = 1, iterations = 5;
    Metric metric = Metric::volume;
    bool playing = true, loop = true, linked = true, heatmap = false;
    Edges edges = Edges::surface;
    std::string error, import_error;
    void import_file(const std::filesystem::path& path);
    [[nodiscard]] int model() const {return model_;}
    [[nodiscard]] const std::filesystem::path& assets() const {return assets_;}

    void frame(Renderer& renderer, const Fonts& fonts, const Input& input, double dt);
    void reset(pd::Scene scene);
    void advance();
    void toggle();

private:
    // 面板先修改草稿，按“应用”才重置双样品并重建需要更新的分解。
    std::array<pd::Parameters,2> edits_{pair.solver(0).parameters(), pair.solver(1).parameters()};
    int slider_ = -1, speed_ = 1;
    double accumulator_{}, smoothed_ms_{}, fps_{};
    V2 last_{0,0}, anchor_{0,0};
    bool turning_{};
    Input input_{};
    ui::Canvas canvas_;
    bool hand_ = false;

    void interact(const Layout& layout);
    void tick(double dt);
    [[nodiscard]] double seconds(double steps) const {
        return steps * pair.solver(0).parameters().time_step;
    }
    void header(float width);
    enum class Panel { material, loading, model };
    Panel active_panel_=Panel::material;
    bool markers_=true, anchors_=false, smooth_=true;
    int model_=0, resolution_=7, applied_resolution_=7;
    std::filesystem::path assets_, source_;
    void model_bar(const Layout& layout);
    void model_details(const Layout& layout);
    void switch_to(int index, const std::filesystem::path& source);
    void home();
    pd::Loading loads_{};
    [[nodiscard]] View view(Rect r) const;
    [[nodiscard]] std::optional<Hit> pick(const View& camera_view, int i) const;
    void tools(const Layout& layout);
    void loading(const Layout& layout);
    void material(const Layout& layout);
    void inspector(const Layout& layout);
    void transport(Rect rect);
    void progress(Rect rect);
    void graph(Rect rect);
    void draw_sample(Renderer& renderer, const View& view, int i);
    bool button(Rect r, const char* label, bool selected = false, int key = -1);
    bool option(Rect r, const char* label, bool value);
    void slider(int id, Rect r, const char* label, double& value, double lo, double hi);
};

}  // namespace viewer
