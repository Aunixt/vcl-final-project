#include "render.hpp"

#include <fstream>
#include <set>
#include <stdexcept>
#include <cstddef>
#include <cstdint>

namespace viewer {
namespace {

constexpr const char* vertex = R"(#version 330 core
layout(location=0) in vec3 pos;
layout(location=1) in vec3 normal;
layout(location=2) in vec3 color;
layout(location=3) in vec3 bary;
uniform mat4 mvp;
out vec3 N, C, W, P;
void main() {
    gl_Position = mvp * vec4(pos, 1);
    N = normal; C = color; W = bary; P = pos;
})";

constexpr const char* fragment = R"(#version 330 core
in vec3 N, C, W, P;
out vec4 pixel;
uniform vec3 eye;
uniform int mode; // 0 shaded, 1 triangular overlay, 2 ghost surface, 3 internal edges
uniform bool heat;
void main() {
    if (mode == 3) { pixel = vec4(C, 0.48); return; }
    vec3 n = normalize(N);
    float key = max(0.0,dot(n,normalize(vec3(-0.5,0.93,0.7))));
    float rim = pow(1.0-abs(dot(n,eye)),3.0);
    float light = 0.56 + 0.49*key + 0.09*n.y;
    light *= 0.79 + 0.21*smoothstep(-0.07,0.25,P.y);
    float shine = pow(max(0.0, dot(n,normalize(eye+vec3(-0.25,0.85,0.35)))),18.0);
    vec3 shade = C*light + 0.045*rim + vec3(0.16,0.2,0.23)*shine;
    if (heat) shade = mix(C,shade,0.43);
    vec3 a = smoothstep(vec3(0), fwidth(W)*1.12, W);
    float edge = 1.0 - min(a.x,min(a.y,a.z));
    if (mode == 1) shade = mix(shade, vec3(0.035,0.12,0.16), edge*0.67);
    pixel = vec4(shade, mode == 2 ? 0.19 : 1.0);
})";

constexpr const char* floor_vertex = R"(#version 330 core
out vec2 uv;
void main() {
    uv = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2)*2.0-1.0;
    gl_Position = vec4(uv, 0, 1);
})";

constexpr const char* floor_fragment = R"(#version 330 core
in vec2 uv;
out vec4 pixel;
uniform vec3 eye, u, v, center;
void main() {
    vec3 ray = center + uv.x*u + uv.y*v;
    vec2 p = (ray - eye*((ray.y+0.09)/eye.y)).xz;
    vec2 cell = p*4.0;
    vec2 grid = abs(fract(cell-0.5)-0.5)/max(fwidth(cell),vec2(1e-5));
    float line = 1.0-min(min(grid.x,grid.y),1.0);
    float fade = 1.0-smoothstep(0.5,2.9,length(p));
    vec3 base = mix(vec3(0.065,0.090,0.137),vec3(0.125,0.178,0.24),
                    max(0.0,1.0-0.62*dot(uv,uv)));
    base += vec3(0.095,0.138,0.168)*line*fade;
    vec2 edge = max(abs(p)-0.54,vec2(0));
    base *= 1.0 - 0.6*exp(-dot(edge,edge)*52.0);
    pixel = vec4(base,1);
})";

GLuint compile(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader,1,&source,nullptr);
    glCompileShader(shader);
    GLint ok{};
    glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if (!ok) {
        char log[2048]{};
        glGetShaderInfoLog(shader,sizeof(log),nullptr,log);
        glDeleteShader(shader);
        throw std::runtime_error(log);
    }
    return shader;
}

GLuint program(const char* vert, const char* frag) {
    const GLuint vs = compile(GL_VERTEX_SHADER,vert);
    const GLuint fs = compile(GL_FRAGMENT_SHADER,frag);
    GLuint result = glCreateProgram();
    glAttachShader(result,vs);
    glAttachShader(result,fs);
    glLinkProgram(result);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok{};
    glGetProgramiv(result,GL_LINK_STATUS,&ok);
    if (!ok) {
        char log[2048]{};
        glGetProgramInfoLog(result,sizeof(log),nullptr,log);
        glDeleteProgram(result);
        throw std::runtime_error(log);
    }
    return result;
}

void check_buffer() {
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        throw std::runtime_error("Incomplete viewport framebuffer");
    }
}

struct Vertex {
    Color pos, normal, color, bary;
};

using Batch = std::vector<Vertex>;

void triangle(Batch& batch, const Color& a, const Color& b, const Color& c, Color tint) {
    const Color n = (b-a).cross(c-a).normalized();
    batch.push_back({a,n,tint,Color::UnitX()});
    batch.push_back({b,n,tint,Color::UnitY()});
    batch.push_back({c,n,tint,Color::UnitZ()});
}

void plate(Batch& batch, float low, float high, float half, const Color& color) {
    const float d = half;
    const Color a(-d,high,-d), b(-d,high,d), c(d,high,d), e(d,high,-d);
    const Color down(0,low-high,0);
    triangle(batch,a,b,c,color);
    triangle(batch,a,c,e,color);
    const Color rim[] = {a,b,c,e,a};
    for (int k = 0; k < 4; ++k) {
        const auto& p = rim[k];
        const auto& q = rim[k+1];
        triangle(batch,q,p,p+down,color);
        triangle(batch,q,p+down,q+down,color);
    }
}

}  // namespace

Color volume_color(double j) {
    if (j <= 0) return Color(1.0f,0.02f,0.66f);
    const Color neutral(0.90f,0.94f,0.93f);
    const Color extreme = j < 1 ? Color(0.98f,0.28f,0.12f) : Color(0.05f,0.47f,0.95f);
    const float t = static_cast<float>(std::min(1.0, std::abs(j-1.0) / 0.35));
    return neutral + t * (extreme - neutral);
}

Renderer::Renderer(const pd::TetMesh& mesh)
    : solid_(program(vertex,fragment)), floor_(program(floor_vertex,floor_fragment)) {
    std::set<std::array<int,2>> unique;
    for (const auto& e : mesh.elements()) {
        for (int i : e.vertices) for (int j : e.vertices) if (i < j) unique.insert({i,j});
    }
    edges_.assign(unique.begin(),unique.end());
    glGenVertexArrays(1,&vao_);
    glGenBuffers(1,&vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER,vbo_);
    for (int i = 0; i < 4; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),
                              reinterpret_cast<void*>(sizeof(Color)*i));
    }
    glGenFramebuffers(1,&fbo_);
    glGenFramebuffers(1,&resolved_);
    glGenRenderbuffers(1,&color_);
    glGenRenderbuffers(1,&depth_);
    glGenRenderbuffers(1,&image_);
}

Renderer::~Renderer() {
    glDeleteRenderbuffers(1,&image_);
    glDeleteRenderbuffers(1,&depth_);
    glDeleteRenderbuffers(1,&color_);
    glDeleteFramebuffers(1,&resolved_);
    glDeleteFramebuffers(1,&fbo_);
    glDeleteBuffers(1,&vbo_);
    glDeleteVertexArrays(1,&vao_);
    glDeleteProgram(solid_);
    glDeleteProgram(floor_);
}

void Renderer::begin(int width, int height, double rx, double ry) {
    ratio_x_ = rx;
    ratio_y_ = ry;
    if (width_ != width || height_ != height) {
        width_ = width;
        height_ = height;
        GLint samples{};
        glGetIntegerv(GL_MAX_SAMPLES, &samples);
        samples = std::min(4, samples);
        glBindFramebuffer(GL_FRAMEBUFFER,fbo_);
        glBindRenderbuffer(GL_RENDERBUFFER,color_);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER,samples,GL_RGBA8,width,height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,color_);
        glBindRenderbuffer(GL_RENDERBUFFER,depth_);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER,samples,GL_DEPTH_COMPONENT24,width,height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth_);
        check_buffer();
        glBindFramebuffer(GL_FRAMEBUFFER,resolved_);
        glBindRenderbuffer(GL_RENDERBUFFER,image_);
        glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,width,height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,image_);
        check_buffer();
    }
    glBindFramebuffer(GL_FRAMEBUFFER,fbo_);
    glViewport(0,0,width,height);
    glEnable(GL_MULTISAMPLE);
    glClearColor(0.038f,0.055f,0.086f,1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Renderer::scene(const pd::Comparison& pair, int index, const View& view,
                     Edges edges, bool heatmap, int hovered_face) {
    const auto& r = view.rect;
    const int x = std::lround(r.x*ratio_x_), y = std::lround(r.y*ratio_y_);
    const int w = std::lround((r.x+r.w)*ratio_x_) - x, h = std::lround((r.y+r.h)*ratio_y_) - y;
    glViewport(x,height_-y-h,w,h);
    glBindVertexArray(vao_);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glUseProgram(floor_);
    auto uniform = [](GLuint id, const char* name, const V3& v) {
        glUniform3f(glGetUniformLocation(id, name),float(v.x()),float(v.y()),float(v.z()));
    };
    uniform(floor_,"eye",view.eye);
    uniform(floor_,"center",view.center);
    uniform(floor_,"u",view.right*r.w/(2*view.scale));
    uniform(floor_,"v",view.up*r.h/(2*view.scale));
    glDrawArrays(GL_TRIANGLES,0,3);

    glUseProgram(solid_);
    uniform(solid_,"eye",view.eye);
    glUniformMatrix4fv(glGetUniformLocation(solid_,"mvp"),1,GL_FALSE,view.matrix.data());
    glBindBuffer(GL_ARRAY_BUFFER,vbo_);
    glEnable(GL_DEPTH_TEST);
    Batch batch;
    batch.reserve(edges_.size()*2);
    const auto submit = [&](int mode, bool heat) {
        glUniform1i(glGetUniformLocation(solid_,"mode"),mode);
        glUniform1i(glGetUniformLocation(solid_,"heat"),heat);
        glBufferData(GL_ARRAY_BUFFER,batch.size()*sizeof(Vertex),batch.data(),GL_STREAM_DRAW);
        glDrawArrays(mode == 3 ? GL_LINES : GL_TRIANGLES,0,static_cast<GLsizei>(batch.size()));
        batch.clear();
    };
    const Color tint = index == 0 ? Color(0.12f,0.82f,0.80f) : Color(1.0f,0.61f,0.235f);
    plate(batch,-0.09f,-0.053f,0.6f,Color(0.18f,0.24f,0.32f));
    plate(batch,-0.053f,-0.045f,0.598f,tint);
    plate(batch,-0.045f,-0.001f,0.6f,Color(0.32f,0.41f,0.52f));
    submit(0,false);

    const auto& q = pair.solver(index).state().positions;
    auto position = [&](int i) -> Color { return q.row(i).transpose().cast<float>(); };
    int id = 0;
    for (const auto& face : pair.mesh().boundary()) {
        const auto& f = face.vertices;
        const double j = pair.volumes(index)(face.element);
        Color color = heatmap || j <= 0 ? volume_color(j) : tint;
        if (id++ == hovered_face) color = 0.62f*color + 0.38f*Color::Ones();
        triangle(batch,position(f[0]),position(f[1]),position(f[2]),color);
    }
    if (edges == Edges::all) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        submit(2,heatmap);
        for (const auto& edge : edges_) {
            for (int i : edge) {
                batch.push_back({position(i),Color::UnitY(),tint,Color::Zero()});
            }
        }
        submit(3,false);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    } else {
        submit(edges == Edges::surface ? 1 : 0,heatmap);
    }
    glDisable(GL_DEPTH_TEST);
    glUseProgram(0);
    glBindVertexArray(0);
    glViewport(0,0,width_,height_);
}

void Renderer::finish(bool visible) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo_);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,visible ? 0 : resolved_);
    glBlitFramebuffer(0,0,width_,height_,0,0,width_,height_,GL_COLOR_BUFFER_BIT,GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    const auto error = glGetError();
    if (error != GL_NO_ERROR) throw std::runtime_error("OpenGL error " + std::to_string(error));
}

std::vector<unsigned char> Renderer::pixels() const {
    std::vector<unsigned char> result(4*std::size_t(width_)*height_);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,resolved_);
    glReadPixels(0,0,width_,height_,GL_BGRA,GL_UNSIGNED_BYTE,result.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
    return result;
}

// OpenGL and a positive-height BMP both store the bottom row first.
void Renderer::save(const std::string& path) const {
    const auto data = pixels();
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.open(path,std::ios::binary);
    const auto write = [&](std::uint32_t value, int n = 4) {
        for (int i=0; i<n; ++i) out.put(static_cast<char>(value >> (8*i)));
    };
    out.write("BM",2);
    write(54+data.size()); write(0); write(54);
    write(40); write(width_); write(height_); write(1,2); write(32,2);
    write(0); write(data.size()); write(0); write(0); write(0); write(0);
    out.write(reinterpret_cast<const char*>(data.data()),data.size());
    out.close();
}

}  // namespace viewer
