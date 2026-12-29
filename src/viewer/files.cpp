#include "files.hpp"

#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#endif

namespace viewer {
namespace fs=std::filesystem;

std::string filename_utf8(const fs::path& path) {
    const auto name=path.filename().u8string();
    return {name.begin(),name.end()};
}

fs::path choose_model_file() {
#ifdef _WIN32
    std::vector<wchar_t> name(32768);
    OPENFILENAMEW dlg{};
    dlg.lStructSize=sizeof(dlg);
    dlg.hwndOwner=GetActiveWindow();
    dlg.lpstrTitle=L"导入四面体网格或闭合表面";
    dlg.lpstrFilter=L"支持的三维模型\0*.mesh;*.msh;*.node;*.ele;*.obj\0"
                    L"四面体网格\0*.mesh;*.msh;*.node;*.ele\0闭合 OBJ 表面\0*.obj\0";
    dlg.lpstrFile=name.data();
    dlg.nMaxFile=static_cast<DWORD>(name.size());
    dlg.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&dlg)) return fs::path(name.data());
    if (CommDlgExtendedError()!=0) throw std::runtime_error("Cannot open the file dialog");
    return {};
#else
    throw std::runtime_error("Drop a mesh on this window or start with --mesh FILE");
#endif
}

std::vector<fs::path> arguments(int argc,char** argv) {
    std::vector<fs::path> args;
#ifdef _WIN32
    // Preserve non-ANSI filenames even when the console code page differs.
    int count=0;
    if (auto wide=CommandLineToArgvW(GetCommandLineW(),&count)) {
        for (int i=0;i<count;++i) args.emplace_back(wide[i]);
        LocalFree(wide);
        return args;
    }
#endif
    for (int i=0;i<argc;++i) args.emplace_back(argv[i]);
    return args;
}

}  // namespace viewer
