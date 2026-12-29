#include "render.hpp"

#include <fstream>
#include <set>
#include <numbers>
#include <map>
#include <numeric>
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

constexpr int shadow_size = 1024;
constexpr const char* depth_vertex = R"(#version 330 core
layout(location=0) in vec3 pos;
uniform mat4 light;
void main() { gl_Position = light * vec4(pos,1); }
)";
constexpr const char* depth_fragment = R"(#version 330 core
void main() {}
)";

// Both the solid surface and the analytical ground read the same light-space
// depth field. The hardware compares four texels for each of these nine taps.
const std::string lighting = R"(#version 330 core
uniform sampler2DShadow depths;
uniform vec2 footprint;
uniform mat4 light;
float visibility(vec3 p, float bias) {
    vec3 t = (light*vec4(p,1)).xyz*0.5+0.5;
    t.z -= bias;
    float sum = 0.0;
    vec2 texel = 1.4/vec2(textureSize(depths,0));
    for (int j=-1;j<=1;++j) for (int i=-1;i<=1;++i) {
        sum += texture(depths,vec3(t.xy+vec2(i,j)*texel,t.z));
    }
    return sum/9.0;
}
)";

const std::string fragment = lighting + R"(
in vec3 N, C, W, P;
out vec4 pixel;
uniform vec3 eye;
uniform int mode; // 0 shaded, 1 surface lines, 2 ghost, 3 internal, 4 indenter, 5 base
uniform bool heat;
void main() {
    if (mode == 3) { pixel = vec4(C, 0.48); return; }
    vec3 n = normalize(N);
    vec3 L = normalize(vec3(-0.56,1.0,0.38));
    float key = max(0.0,dot(n,L));
    float sun = visibility(P,0.001+0.003*(1.0-key));
    float rim = pow(clamp(1.0-abs(dot(n,eye)),0.0,1.0),3.0);
    float spec = max(0.0, dot(n,normalize(eye+L)));
    float hemi = 0.54+0.16*n.y+0.11*max(0.0,dot(n,vec3(0.86,0.0,0.50)));
    vec3 shade = C*(hemi + 0.52*key*sun);
    shade += vec3(0.15,0.21,0.23)*rim + vec3(0.18,0.21,0.23)*pow(spec,24.0)*sun;
    if (mode == 4) {
        // Reflections from a dark stage, a bright sky and a strip light.
        vec3 r = reflect(-eye,n);
        float sky = smoothstep(-0.35,0.6,r.y);
        float strip = exp(-90.0*(r.y-0.42)*(r.y-0.42));
        shade = mix(vec3(0.16,0.20,0.36),vec3(0.66,0.76,0.90),sky)
              + 0.18*key + 0.20*strip + 0.48*pow(spec,65.0) + 0.31*rim;
        float band = 1.0-smoothstep(0.035,0.055,abs(n.y-0.06));
        shade = mix(shade, vec3(0.39,0.52,1.0)*(0.66+0.52*key),band);
    } else if (mode == 5) {
        vec2 d = max(abs(P.xz)-footprint*0.96,vec2(0));
        shade *= 1.0 - 0.64*exp(-dot(d,d)*170.0);
    } else {
        shade *= 0.77 + 0.23*smoothstep(-0.05,0.24,P.y);
        if (heat) shade = mix(C,shade,0.40);
    }
    vec3 a = smoothstep(vec3(0), max(vec3(1e-6),fwidth(W)*1.02), W);
    float edge = 1.0 - min(a.x,min(a.y,a.z));
    if (mode == 1) shade = mix(shade, vec3(0.035,0.10,0.14), edge*0.63);
    pixel = vec4(shade, mode == 2 ? 0.19 : 1.0);
})";

constexpr const char* floor_vertex = R"(#version 330 core
out vec2 uv;
void main() {
    uv = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2)*2.0-1.0;
    gl_Position = vec4(uv, 0, 1);
})";

const std::string floor_fragment = lighting + R"(
in vec2 uv;
out vec4 pixel;
uniform vec3 eye, u, v, center, foot;
uniform float ground;
void main() {
    vec3 ray = center + uv.x*u + uv.y*v;
    vec2 p = (ray - eye*((ray.y-ground)/eye.y)).xz;
    vec2 cell = p*4.0;
    vec2 grid = abs(fract(cell-0.5)-0.5)/max(fwidth(cell),vec2(1e-5));
    float line = 1.0-min(min(grid.x,grid.y),1.0);
    float fade = 1.0-smoothstep(0.5,2.9,length(p-foot.xz));
    vec3 base = mix(vec3(0.060,0.085,0.135),vec3(0.155,0.207,0.28),
                    max(0.0,1.0-0.70*dot(uv,uv)));
    base += vec3(0.102,0.15,0.185)*line*fade;
    float air = max(0.0,foot.y);
    vec2 edge = max(abs(p-foot.xz)-footprint*0.94,vec2(0));
    float ambient = exp(-dot(edge,edge)*32.0-3.0*air);
    float sun = visibility(vec3(p.x,ground,p.y),0.00015);
    base *= (1.0-0.52*ambient)*(0.56+0.44*sun);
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

void plate(Batch& batch, float low, float high, float hx, float hz, const Color& color, float bevel=0) {
    const float x=hx-bevel, z=hz-bevel;
    const Color a(-x,high,-z), b(-x,high,z), c(x,high,z), e(x,high,-z);
    const Color down(0,low-high,0);
    triangle(batch,a,b,c,color);
    triangle(batch,a,c,e,color);
    const Color rim[] = {a,b,c,e,a};
    for (int k = 0; k < 4; ++k) {
        const auto& p = rim[k];
        const auto& q = rim[k+1];
        const Color slope(bevel/x,0,bevel/z);
        const Color u = p + p.cwiseProduct(slope) - Color(0,bevel,0);
        const Color v = q + q.cwiseProduct(slope) - Color(0,bevel,0);
        if (bevel>0) {
            triangle(batch,q,p,u,color);
            triangle(batch,q,u,v,color);
        }
        const Color offset=down+Color(0,bevel,0);
        triangle(batch,v,u,u+offset,color);
        triangle(batch,v,u+offset,v+offset,color);
    }
}

void sphere(Batch& batch, const pd::Collider& body) {
    static const auto unit = [] {
        std::vector<Color> normals;
        constexpr int m=24, n=48;
        const auto at = [](int i,int j) -> Color {
            const float theta=std::numbers::pi_v<float>*i/m;
            const float phi=2*std::numbers::pi_v<float>*j/n;
            return {std::sin(theta)*std::cos(phi),std::cos(theta),std::sin(theta)*std::sin(phi)};
        };
        for (int i=0;i<m;++i) for (int j=0;j<n;++j) {
            const Color a=at(i,j), b=at(i,j+1), c=at(i+1,j), d=at(i+1,j+1);
            if (i>0) normals.insert(normals.end(),{a,b,c});
            if (i<m-1) normals.insert(normals.end(),{b,d,c});
        }
        return normals;
    }();
    batch.reserve(batch.capacity()+unit.size());
    for (const Color& n:unit) {
        batch.push_back({body.origin.cast<float>()+float(body.radius)*n,n,Color::Ones(),Color::Ones()});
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

// Smooth a corner only through neighboring faces that share its edge and
// have a shallow rest dihedral. Keep the groups fixed throughout deformation.
void Renderer::topology(const std::shared_ptr<const pd::TetMesh>& mesh) {
    std::set<std::array<int,2>> unique;
    for (const auto& e : mesh->elements()) {
        for (int i : e.vertices) for (int j : e.vertices) if (i < j) unique.insert({i,j});
    }
    edges_.assign(unique.begin(),unique.end());
    const auto& faces=mesh->boundary();
    const auto& X=mesh->vertices();
    groups_.resize(3*faces.size());
    std::iota(groups_.begin(),groups_.end(),0);
    const auto root=[&](int i) {
        while (groups_[i]!=i) {
            groups_[i]=groups_[groups_[i]];
            i=groups_[i];
        }
        return i;
    };
    std::map<std::pair<int,int>,int> previous;
    std::vector<V3> normal(faces.size());
    for (int k=0;k<int(faces.size());++k) {
        const auto& f=faces[k].vertices;
        const V3 a=X.row(f[0]), b=X.row(f[1]), c=X.row(f[2]);
        normal[k]=(b-a).cross(c-a).normalized();
        for (int j=0;j<3;++j) for (int d:{1,2}) {
            const int corner=3*k+j;
            const auto edge=std::pair{f[j],f[(j+d)%3]};
            auto [it,inserted]=previous.emplace(edge,corner);
            if (!inserted && normal[k].dot(normal[it->second/3])>0.72) {
                groups_[root(corner)]=root(it->second);
            }
        }
    }
    for (int& group:groups_) group=root(group);
    normals_.resize(groups_.size());
    mesh_=mesh;
}

Renderer::Renderer()
    : solid_(program(vertex,fragment.c_str())), floor_(program(floor_vertex,floor_fragment.c_str())),
      shadow_(program(depth_vertex,depth_fragment)) {
    glGenVertexArrays(1,&vao_);
    glGenBuffers(1,&vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER,vbo_);
    for (int i = 0; i < 4; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),
                              reinterpret_cast<void*>(sizeof(Color)*i));
    }
    glGenTextures(1,&shadow_map_);
    glBindTexture(GL_TEXTURE_2D,shadow_map_);
    glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,shadow_size,shadow_size,0,
                 GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_BORDER);
    constexpr float outside[]={1,1,1,1};
    glTexParameterfv(GL_TEXTURE_2D,GL_TEXTURE_BORDER_COLOR,outside);
    glGenFramebuffers(1,&shadow_fbo_);
    glBindFramebuffer(GL_FRAMEBUFFER,shadow_fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,shadow_map_,0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    check_buffer();
    glBindTexture(GL_TEXTURE_2D,0);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glGenFramebuffers(1,&fbo_);
    glGenFramebuffers(1,&resolved_);
    glGenRenderbuffers(1,&color_);
    glGenRenderbuffers(1,&depth_);
    glGenRenderbuffers(1,&image_);
}

Renderer::~Renderer() {
    glDeleteTextures(1,&shadow_map_);
    glDeleteFramebuffers(1,&shadow_fbo_);
    glDeleteProgram(shadow_);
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
                     Edges edges, bool heatmap, int hovered_face, bool smooth) {
    if (mesh_!=pair.rig().mesh()) topology(pair.rig().mesh());
    const auto& r = view.rect;
    const int x = std::lround(r.x*ratio_x_), y = std::lround(r.y*ratio_y_);
    const int w = std::lround((r.x+r.w)*ratio_x_) - x, h = std::lround((r.y+r.h)*ratio_y_) - y;
    const auto& q = pair.solver(index).state().positions;
    const Color tint = index == 0 ? Color(0.12f,0.82f,0.80f) : Color(1.0f,0.61f,0.235f);
    const bool falling = pair.scene()==pd::Scene::drop;
    auto position = [&](int i) -> Color { return q.row(i).transpose().cast<float>(); };

    // Upload the deformed surface, base and obstacle once for both passes.
    Batch batch;
    batch.reserve(3*pair.mesh().boundary().size()+100);
    const auto& ext=pair.rig().extents();
    const float hx=0.5f*float(ext.x()), hz=0.5f*float(ext.z());
    if (!falling) {
        plate(batch,-0.09f,-0.053f,hx+0.10f,hz+0.10f,Color(0.18f,0.24f,0.32f));
        plate(batch,-0.053f,-0.045f,hx+0.098f,hz+0.098f,tint);
        plate(batch,-0.045f,-0.001f,hx+0.10f,hz+0.10f,Color(0.35f,0.43f,0.55f),0.015f);
    }
    const int base_end = int(batch.size());
    if (pair.scene()==pd::Scene::indentation) {
        sphere(batch,pair.obstacle(int(pair.latest().step)));
    }
    const int surface_start = int(batch.size());
    int id = 0;
    for (const auto& face : pair.mesh().boundary()) {
        const auto& f = face.vertices;
        const double j = pair.volumes(index)(face.element);
        Color color = heatmap || j <= 0 ? volume_color(j) : tint;
        if (id++ == hovered_face) color = 0.62f*color + 0.38f*Color::Ones();
        triangle(batch,position(f[0]),position(f[1]),position(f[2]),color);
    }
    const int surface_end = int(batch.size());
    if (smooth && !heatmap && edges!=Edges::all) {
        std::fill(normals_.begin(),normals_.end(),Color::Zero());
        for (int k=0;k<surface_end-surface_start;++k) {
            normals_[groups_[k]]+=batch[surface_start+k].normal;
        }
        for (int k=0;k<surface_end-surface_start;++k) {
            const auto& n=normals_[groups_[k]];
            if (n.squaredNorm()>1e-8f) batch[surface_start+k].normal=n.normalized();
        }
    }
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER,vbo_);
    glBufferData(GL_ARRAY_BUFFER,batch.size()*sizeof(Vertex),batch.data(),GL_STREAM_DRAW);

    // An orthographic projection along (-0.56,1,0.38), with y as depth.
    Eigen::Matrix4f light = Eigen::Matrix4f::Identity();
    const float span=std::max(3.f,1.9f+std::max(hx,hz));
    light(0,0)=1.f/span; light(0,1)=0.56f/span;
    light(1,1)=-0.38f/span; light(1,2)=1.f/span;
    light(2,1)=-1.f/(span+1); light(2,2)=0;
    auto use = [&](GLuint program_id){
        glUseProgram(program_id);
        glUniform2f(glGetUniformLocation(program_id,"footprint"),hx,hz);
        glUniformMatrix4fv(glGetUniformLocation(program_id,"light"),1,GL_FALSE,light.data());
    };
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER,shadow_fbo_);
    glViewport(0,0,shadow_size,shadow_size);
    glClear(GL_DEPTH_BUFFER_BIT);
    use(shadow_);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.6f,2.f);
    glDrawArrays(GL_TRIANGLES,0,surface_end);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_FRAMEBUFFER,fbo_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,shadow_map_);
    glViewport(x,height_-y-h,w,h);
    glDisable(GL_DEPTH_TEST);
    use(floor_);
    auto uniform = [](GLuint id, const char* name, const V3& v) {
        glUniform3f(glGetUniformLocation(id, name),float(v.x()),float(v.y()),float(v.z()));
    };
    uniform(floor_,"eye",view.eye);
    uniform(floor_,"center",view.center);
    uniform(floor_,"u",view.right*r.w/(2*view.scale));
    uniform(floor_,"v",view.up*r.h/(2*view.scale));
    uniform(floor_,"foot",falling ? V3(q.col(0).mean(),q.col(1).minCoeff(),q.col(2).mean()) : V3::Zero());
    glUniform1f(glGetUniformLocation(floor_,"ground"),falling ? 0.f : -0.09f);
    glDrawArrays(GL_TRIANGLES,0,3);

    use(solid_);
    uniform(solid_,"eye",view.eye);
    glUniformMatrix4fv(glGetUniformLocation(solid_,"mvp"),1,GL_FALSE,view.matrix.data());
    glEnable(GL_DEPTH_TEST);
    const auto submit = [&](int mode, int first, int end, bool heat=false) {
        if (first==end) return;
        glUniform1i(glGetUniformLocation(solid_,"mode"),mode);
        glUniform1i(glGetUniformLocation(solid_,"heat"),heat);
        glDrawArrays(mode==3 ? GL_LINES : GL_TRIANGLES,first,end-first);
    };
    submit(5,0,base_end);
    submit(4,base_end,surface_start);
    if (edges == Edges::all) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        submit(2,surface_start,surface_end,heatmap);
        batch.clear();
        for (const auto& edge : edges_) {
            for (int i : edge) {
                batch.push_back({position(i),Color::UnitY(),tint,Color::Zero()});
            }
        }
        glBufferData(GL_ARRAY_BUFFER,batch.size()*sizeof(Vertex),batch.data(),GL_STREAM_DRAW);
        submit(3,0,int(batch.size()));
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    } else {
        submit(edges == Edges::surface ? 1 : 0,surface_start,surface_end,heatmap);
    }
    glBindTexture(GL_TEXTURE_2D,0);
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
void Renderer::save(const std::filesystem::path& path) const {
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
