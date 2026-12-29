#pragma once

#include "pd/compression.hpp"

#include <filesystem>

namespace pd {

// Assets can be installed next to the executable or run from the Xmake build tree.
[[nodiscard]] std::filesystem::path model_directory(const std::filesystem::path& executable);
[[nodiscard]] bool is_obj(const std::filesystem::path& file);
[[nodiscard]] CompressionRig load_model(const std::filesystem::path& file, int resolution=7);

}  // namespace pd
