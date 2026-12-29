#pragma once

#include <filesystem>
#include <vector>

namespace viewer {

[[nodiscard]] std::filesystem::path choose_model_file();
[[nodiscard]] std::vector<std::filesystem::path> arguments(int argc,char** argv);
[[nodiscard]] std::string filename_utf8(const std::filesystem::path& file);

}  // namespace viewer
