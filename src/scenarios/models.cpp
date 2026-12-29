#include "pd/models.hpp"

#include "pd/mesh_io.hpp"
#include "pd/obj_volume.hpp"

namespace pd {
namespace fs=std::filesystem;

fs::path model_directory(const fs::path& executable) {
    auto base=fs::absolute(executable).parent_path();
    for (int level=0;level<=4;++level) {
        auto dir=base/"assets"/"meshes";
        if (fs::is_directory(dir)) return dir;
        if (base==base.root_path()) break;
        base=base.parent_path();
    }
    return fs::current_path()/"assets"/"meshes";
}

bool is_obj(const fs::path& path) {
    auto ext=path.extension().u8string();
    for (auto& c:ext) if (c>=u8'A' && c<=u8'Z') c+=u8'a'-u8'A';
    return ext==u8".obj";
}

CompressionRig load_model(const fs::path& path,int resolution) {
    auto mesh=is_obj(path) ? voxelize_obj(path,resolution) : load_tet_mesh(path);
    return CompressionRig(std::make_shared<const TetMesh>(std::move(mesh)));
}

}  // namespace pd
