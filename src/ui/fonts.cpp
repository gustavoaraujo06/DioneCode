#include "ui/fonts.h"
#include "IconsFontAwesome6.h"
#include "imgui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>

namespace dione::ui {
namespace {

// Directory containing the running executable (UTF-8), so assets resolve whether
// the app is launched from Visual Studio or standalone.
std::string ExeDir()
{
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring w(buf, n);
    size_t slash = w.find_last_of(L"\\/");
    std::wstring dir = (slash == std::wstring::npos) ? L"." : w.substr(0, slash);

    int len = WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string out(len > 0 ? len - 1 : 0, '\0');
    if (len > 0)
        WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), -1, out.data(), len, nullptr, nullptr);
    return out;
}

bool FileExists(const char* path)
{
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

} // namespace

void LoadFonts()
{
    ImGuiIO& io = ImGui::GetIO();
    const float base = Fonts::BaseSize;

    // --- Text: Segoe UI (always present on Windows) ---
    ImFont* text = nullptr;
    const char* segoe = "C:\\Windows\\Fonts\\segoeui.ttf";
    if (FileExists(segoe))
    {
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 1;
        text = io.Fonts->AddFontFromFileTTF(segoe, base, &cfg);
    }
    if (!text)
        text = io.Fonts->AddFontDefault();

    // --- Icons: merge Font Awesome 6 Solid into the same font ---
    std::string fa = ExeDir() + "\\fonts\\fa-solid-900.ttf";   // copied next to exe
    if (!FileExists(fa.c_str()))
        fa = "assets/fonts/fa-solid-900.ttf";                   // dev working dir
    if (FileExists(fa.c_str()))
    {
        static const ImWchar ranges[] = { ICON_MIN_FA, ICON_MAX_16_FA, 0 };
        ImFontConfig cfg;
        cfg.MergeMode        = true;
        cfg.PixelSnapH       = true;
        cfg.GlyphMinAdvanceX = base;            // keep icons monospaced
        cfg.GlyphOffset      = ImVec2(0.0f, 1.0f);
        io.Fonts->AddFontFromFileTTF(fa.c_str(), base, &cfg, ranges);
    }

    Fonts::Default  = text;
    io.FontDefault  = text;

    // --- Bold: Segoe UI Bold (markdown emphasis / headings) ---
    ImFont* bold = nullptr;
    const char* segoeb = "C:\\Windows\\Fonts\\segoeuib.ttf";
    if (FileExists(segoeb))
    {
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 1;
        bold = io.Fonts->AddFontFromFileTTF(segoeb, base, &cfg);
    }
    Fonts::Bold = bold ? bold : text;

    // --- Mono: Consolas (code blocks / inline code), always present on Windows ---
    ImFont* mono = nullptr;
    const char* consola = "C:\\Windows\\Fonts\\consola.ttf";
    if (FileExists(consola))
    {
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 1;
        mono = io.Fonts->AddFontFromFileTTF(consola, Fonts::MonoSize, &cfg);
    }
    Fonts::Mono = mono ? mono : text;
}

} // namespace dione::ui
