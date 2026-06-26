#include "ui/theme.h"
#include "ui/style.h"
#include "imgui.h"

namespace dione::ui {

void ApplyTheme()
{
    ImGuiStyle& s = ImGui::GetStyle();

    // Geometry: tight, near-square, thin borders.
    s.WindowPadding     = ImVec2(metric::WindowPad, metric::WindowPad);
    s.FramePadding      = ImVec2(8, 4);
    s.ItemSpacing       = ImVec2(8, 6);
    s.ItemInnerSpacing  = ImVec2(6, 4);
    s.IndentSpacing     = 16.0f;
    s.ScrollbarSize     = 11.0f;
    s.GrabMinSize       = 8.0f;

    s.WindowBorderSize  = 0.0f; // windows draw their own two-tone border
    s.ChildBorderSize   = 0.0f;
    s.PopupBorderSize   = 1.0f;
    s.FrameBorderSize   = 1.0f;

    s.WindowRounding    = metric::WindowRounding;
    s.ChildRounding     = metric::GroupRounding;
    s.FrameRounding     = metric::FrameRounding;
    s.PopupRounding     = metric::FrameRounding;
    s.ScrollbarRounding = metric::FrameRounding;
    s.GrabRounding      = metric::FrameRounding;
    s.TabRounding       = metric::FrameRounding;

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = col::Text;
    c[ImGuiCol_TextDisabled]         = col::TextDim;
    c[ImGuiCol_WindowBg]             = col::WindowBg;
    c[ImGuiCol_ChildBg]              = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg]              = RGBA(0x0C, 0x0C, 0x0F, 0xFA);
    c[ImGuiCol_Border]               = col::BorderInner;
    c[ImGuiCol_BorderShadow]         = ImVec4(0, 0, 0, 0);

    c[ImGuiCol_FrameBg]              = col::FrameBg;
    c[ImGuiCol_FrameBgHovered]       = col::FrameHover;
    c[ImGuiCol_FrameBgActive]        = col::FrameActive;

    c[ImGuiCol_TitleBg]              = col::WindowBg;
    c[ImGuiCol_TitleBgActive]        = col::WindowBg;
    c[ImGuiCol_MenuBarBg]            = col::GroupBg;

    c[ImGuiCol_ScrollbarBg]          = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab]        = RGBA(0x2A, 0x2A, 0x30);
    c[ImGuiCol_ScrollbarGrabHovered] = RGBA(0x34, 0x34, 0x3C);
    c[ImGuiCol_ScrollbarGrabActive]  = Accent();

    // Accent-driven states (popups / selectables / nav still use these).
    c[ImGuiCol_CheckMark]            = Accent();
    c[ImGuiCol_SliderGrab]           = Accent();
    c[ImGuiCol_SliderGrabActive]     = Lighten(Accent(), 0.2f);
    c[ImGuiCol_Header]               = WithAlpha(Accent(), 0.30f);
    c[ImGuiCol_HeaderHovered]        = WithAlpha(Accent(), 0.45f);
    c[ImGuiCol_HeaderActive]         = WithAlpha(Accent(), 0.60f);
    c[ImGuiCol_Button]               = col::FrameBg;
    c[ImGuiCol_ButtonHovered]        = col::FrameHover;
    c[ImGuiCol_ButtonActive]         = col::FrameActive;

    c[ImGuiCol_Separator]            = RGBA(0x22, 0x22, 0x28);
    c[ImGuiCol_SeparatorHovered]     = WithAlpha(Accent(), 0.6f);
    c[ImGuiCol_SeparatorActive]      = Accent();

    c[ImGuiCol_TextSelectedBg]       = WithAlpha(Accent(), 0.35f);
    c[ImGuiCol_NavHighlight]         = Accent();
    c[ImGuiCol_DragDropTarget]       = Accent();
}

} // namespace dione::ui
