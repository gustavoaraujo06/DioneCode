#include "ui/widgets.h" // IMGUI_DEFINE_MATH_OPERATORS is set project-wide
#include "ui/style.h"
#include "ui/fonts.h"
#include "imgui.h"
#include "imgui_internal.h" // ImFormatString, FindRenderedTextEnd

#include <cstdio>
#include <cmath>

namespace dione::ui {
namespace {

// --------------------------------------------------------------------------
// internal drawing helpers
// --------------------------------------------------------------------------

// Animate a per-id float toward `target` (0/1), returning the eased value.
float Anim(const char* id, bool target, float speed = 12.0f)
{
    ImGuiStorage* st = ImGui::GetStateStorage();
    ImGuiID key = ImGui::GetID(id);
    float goal = target ? 1.0f : 0.0f;
    float cur  = st->GetFloat(key, goal);
    cur += (goal - cur) * ImMin(1.0f, ImGui::GetIO().DeltaTime * speed);
    st->SetFloat(key, cur);
    return cur;
}

// Two-tone gamesense bevel: black outer edge + a subtle lighter inner line.
void DrawBorder(ImDrawList* dl, ImVec2 p_min, ImVec2 p_max, float rounding)
{
    dl->AddRect(p_min, p_max, U32(col::BorderOuter), rounding, 0, 1.0f);
    dl->AddRect(p_min + ImVec2(1, 1), p_max - ImVec2(1, 1),
                U32(col::BorderInner), ImMax(0.0f, rounding - 1.0f), 0, 1.0f);
}

// Infinitely scrolling rainbow strip drawn as smooth horizontal gradient segments.
void DrawRainbowBar(ImDrawList* dl, ImVec2 p_min, ImVec2 p_max)
{
    const int   N     = 48;
    const float speed = 0.12f;             // hue cycles / second
    const float span  = 1.0f;              // full spectrum across the width
    float t = (float)ImGui::GetTime() * speed;
    float w = p_max.x - p_min.x;
    if (w <= 0) return;
    float seg = w / N;
    for (int i = 0; i < N; ++i)
    {
        float x0 = p_min.x + seg * i;
        float x1 = (i == N - 1) ? p_max.x : x0 + seg;
        ImU32 c0 = U32(RainbowHue(t, -span * (float)i / N));
        ImU32 c1 = U32(RainbowHue(t, -span * (float)(i + 1) / N));
        dl->AddRectFilledMultiColor(ImVec2(x0, p_min.y), ImVec2(x1, p_max.y),
                                    c0, c1, c1, c0);
    }
}

// A label that sits ON a border line: paint the background behind it first so the
// border "breaks", then draw the text.
void DrawFloatingLabel(ImDrawList* dl, ImVec2 pos, const char* text,
                       ImU32 bg, ImU32 fg)
{
    ImVec2 ts = ImGui::CalcTextSize(text);
    dl->AddRectFilled(pos + ImVec2(-4, -1), pos + ImVec2(ts.x + 4, ts.y + 1), bg);
    dl->AddText(pos, fg, text);
}

// Display length of a label, stopping at "##".
const char* LabelEnd(const char* label)
{
    return ImGui::FindRenderedTextEnd(label);
}

float Avail() { return ImMax(1.0f, ImGui::GetContentRegionAvail().x); }

} // namespace

// ==========================================================================
// window
// ==========================================================================
namespace { bool g_windowBodyOpen = false; }

bool BeginWindow(const char* title, ImVec2 size)
{
    if (size.x > 0 || size.y > 0)
        ImGui::SetNextWindowSize(size, ImGuiCond_FirstUseEver);

    ImGui::PushStyleColor(ImGuiCol_WindowBg, col::WindowBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, metric::WindowRounding);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(metric::WindowPad, metric::WindowPad));

    // No window-level scrolling: the header (rainbow + title) is fixed and the
    // content is sized to fit; only the inner groupboxes scroll. This stops
    // content from sliding up over the header.
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    bool visible = ImGui::Begin(title, nullptr, flags);
    if (visible)
    {
        ImVec2 p_min = ImGui::GetWindowPos();
        ImVec2 p_max = p_min + ImGui::GetWindowSize();
        ImDrawList* dl = ImGui::GetWindowDrawList();

        DrawBorder(dl, p_min, p_max, metric::WindowRounding);

        float r = metric::WindowRounding;
        DrawRainbowBar(dl, ImVec2(p_min.x + r, p_min.y + 1),
                       ImVec2(p_max.x - r, p_min.y + 1 + metric::RainbowThickness));

        float titleY = p_min.y + 1 + metric::RainbowThickness + 6;
        DrawFloatingLabel(dl, ImVec2(p_min.x + metric::WindowPad, titleY),
                          title, U32(col::WindowBg), U32(col::TextBright));

        // Reserve space for rainbow + title so content starts below them.
        float reserve = metric::RainbowThickness + 6 + ImGui::GetFontSize() + 8;
        ImGui::SetCursorPosY(reserve);

        // All content lives in a scrollable body child below the fixed header.
        // Its clip rect keeps content from ever sliding up over the rainbow/title,
        // while still letting the menu scroll when content overflows.
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
        ImGui::BeginChild("##body", ImVec2(0, 0), ImGuiChildFlags_None);
        ImGui::PopStyleColor();
        // Clearance so a groupbox sitting at the very top isn't clipped at its
        // floating label (which overhangs the box's top border).
        ImGui::Dummy(ImVec2(0, ImGui::GetFontSize() * 0.5f + 4.0f));
        g_windowBodyOpen = true;
    }
    else
    {
        g_windowBodyOpen = false;
    }
    return visible;
}

void EndWindow()
{
    if (g_windowBodyOpen)
    {
        ImGui::EndChild();
        g_windowBodyOpen = false;
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

// ==========================================================================
// groupbox
// ==========================================================================
namespace {
struct GroupEntry { char label[96]; ImVec2 boxMin; float band; };
GroupEntry g_groupStack[16];
int        g_groupDepth = 0;
} // namespace

void BeginGroupBox(const char* label, ImVec2 size)
{
    ImVec2 p0   = ImGui::GetCursorScreenPos();
    float  band = ImGui::GetFontSize() + 6.0f;          // reserved top label strip
    float  boxW = (size.x > 0.0f) ? size.x : Avail();

    int slot = ImMin(g_groupDepth, (int)IM_ARRAYSIZE(g_groupStack) - 1);
    ImFormatString(g_groupStack[slot].label, IM_ARRAYSIZE(g_groupStack[slot].label),
                   "%s", label ? label : "");
    g_groupStack[slot].boxMin = p0;
    g_groupStack[slot].band   = band;
    g_groupDepth++;

    // The scroll-child sits 1px inside the border and starts below the label band,
    // so its clip rect can never reach the label or the border.
    ImGui::SetCursorScreenPos(ImVec2(p0.x + 1.0f, p0.y + band));
    ImVec2 childSize(boxW - 2.0f, size.y > 0.0f ? size.y - band - 1.0f : 0.0f);

    ImGuiChildFlags cf = ImGuiChildFlags_AlwaysUseWindowPadding;
    if (childSize.y <= 0.0f) cf |= ImGuiChildFlags_AutoResizeY;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, col::GroupBg);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, metric::GroupRounding);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(metric::GroupPad, metric::GroupPad));
    ImGui::BeginChild(label, childSize, cf);
}

void EndGroupBox()
{
    ImGui::EndChild();
    ImVec2 cMin = ImGui::GetItemRectMin();
    ImVec2 cMax = ImGui::GetItemRectMax();

    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    g_groupDepth = ImMax(0, g_groupDepth - 1);
    GroupEntry& e = g_groupStack[g_groupDepth];

    ImVec2 boxMin(e.boxMin.x, e.boxMin.y);
    ImVec2 boxMax(cMax.x + 1.0f, cMax.y + 1.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Fill the label band above the child so it reads as one continuous box.
    dl->AddRectFilled(boxMin, ImVec2(boxMax.x, cMin.y), U32(col::GroupBg),
                      metric::GroupRounding, ImDrawFlags_RoundCornersTop);
    DrawBorder(dl, boxMin, boxMax, metric::GroupRounding);

    // Floating label straddling the top border. Erase with a two-tone patch so the
    // background behind the text matches both sides (window bg above the border,
    // group bg below) — only the 1px border line reads as "broken", no visible box.
    float fs = ImGui::GetFontSize();
    ImVec2 ts = ImGui::CalcTextSize(e.label);
    float lx = boxMin.x + metric::GroupPad;
    float ly = boxMin.y - fs * 0.5f;
    ImVec2 q0(lx - 4.0f, ly - 1.0f);
    ImVec2 q1(lx + ts.x + 4.0f, ly + ts.y + 1.0f);
    dl->AddRectFilled(q0, ImVec2(q1.x, boxMin.y), U32(col::WindowBg)); // above the border
    dl->AddRectFilled(ImVec2(q0.x, boxMin.y), q1, U32(col::GroupBg));  // below the border
    dl->AddText(ImVec2(lx, ly), U32(col::Text), e.label);
}

// ==========================================================================
// checkbox
// ==========================================================================
bool Checkbox(const char* label, bool* v)
{
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float box = 13.0f;
    float h   = ImMax(box, ImGui::GetFontSize());

    bool pressed = ImGui::InvisibleButton(label, ImVec2(Avail(), h));
    if (pressed) *v = !*v;
    bool hovered = ImGui::IsItemHovered();

    float on = Anim(label, *v, 14.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImVec2 b0(pos.x, pos.y + (h - box) * 0.5f);
    ImVec2 b1 = b0 + ImVec2(box, box);
    ImVec4 fill = Mix(col::Track, Accent(), on);
    dl->AddRectFilled(b0, b1, U32(fill), metric::FrameRounding);
    if (on > 0.01f) // soft accent glow
        dl->AddRect(b0 - ImVec2(1, 1), b1 + ImVec2(1, 1),
                    U32(WithAlpha(Accent(), 0.35f * on)), metric::FrameRounding + 1, 0, 1.0f);
    dl->AddRect(b0, b1, U32(Mix(col::BorderInner, Lighten(Accent(), 0.25f), on)),
                metric::FrameRounding, 0, 1.0f);

    ImU32 tc = U32(*v || hovered ? col::TextBright : col::Text);
    dl->AddText(ImVec2(b1.x + 8, pos.y + (h - ImGui::GetFontSize()) * 0.5f), tc,
                label, LabelEnd(label));
    return pressed;
}

// ==========================================================================
// sliders
// ==========================================================================
namespace {
bool SliderImpl(const char* label, float* v, float lo, float hi,
                const char* valueText)
{
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float fullW = Avail();
    float textH = ImGui::GetFontSize();
    float trackH = 4.0f, gap = 6.0f;
    float h = textH + gap + trackH + 2;

    bool clicked = ImGui::InvisibleButton(label, ImVec2(fullW, h));
    bool active  = ImGui::IsItemActive();
    bool hovered = ImGui::IsItemHovered();
    (void)clicked;

    float ty = pos.y + textH + gap;
    ImVec2 t0(pos.x, ty), t1(pos.x + fullW, ty + trackH);

    bool changed = false;
    if (active && t1.x > t0.x)
    {
        float frac = (ImGui::GetIO().MousePos.x - t0.x) / (t1.x - t0.x);
        frac = ImClamp(frac, 0.0f, 1.0f);
        float nv = lo + frac * (hi - lo);
        if (nv != *v) { *v = nv; changed = true; }
    }
    float frac = (hi > lo) ? ImClamp((*v - lo) / (hi - lo), 0.0f, 1.0f) : 0.0f;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(t0, t1, U32(col::Track), 2.0f);
    float fx = t0.x + frac * (t1.x - t0.x);
    if (frac > 0.0f)
        dl->AddRectFilled(t0, ImVec2(fx, t1.y), U32(Accent()), 2.0f);
    // handle
    float hy0 = ty - 3, hy1 = ty + trackH + 3;
    dl->AddRectFilled(ImVec2(fx - 1.5f, hy0), ImVec2(fx + 1.5f, hy1),
                      U32(Lighten(Accent(), active ? 0.4f : 0.2f)), 1.0f);

    dl->AddText(pos, U32(hovered || active ? col::TextBright : col::Text),
                label, LabelEnd(label));
    ImVec2 vs = ImGui::CalcTextSize(valueText);
    dl->AddText(ImVec2(pos.x + fullW - vs.x, pos.y), U32(col::TextDim), valueText);
    return changed;
}
} // namespace

bool SliderInt(const char* label, int* v, int lo, int hi, const char* fmt)
{
    float fv = (float)*v;
    char buf[64]; ImFormatString(buf, IM_ARRAYSIZE(buf), fmt, *v);
    bool changed = SliderImpl(label, &fv, (float)lo, (float)hi, buf);
    if (changed) *v = (int)lroundf(fv);
    return changed;
}

bool SliderFloat(const char* label, float* v, float lo, float hi, const char* fmt)
{
    char buf[64]; ImFormatString(buf, IM_ARRAYSIZE(buf), fmt, *v);
    return SliderImpl(label, v, lo, hi, buf);
}

// ==========================================================================
// combo
// ==========================================================================
bool Combo(const char* label, int* idx, const char* const items[], int count)
{
    if (label && label[0] && label[0] != '#')
        Caption(label);

    char id[160]; ImFormatString(id, IM_ARRAYSIZE(id), "##%s", label ? label : "combo");
    ImGui::SetNextItemWidth(-FLT_MIN);

    bool changed = false;
    const char* preview = (*idx >= 0 && *idx < count) ? items[*idx] : "";
    if (ImGui::BeginCombo(id, preview))
    {
        for (int i = 0; i < count; ++i)
        {
            bool sel = (*idx == i);
            if (ImGui::Selectable(items[i], sel)) { *idx = i; changed = true; }
            if (sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

// ==========================================================================
// button
// ==========================================================================
bool Button(const char* label, ImVec2 size)
{
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImVec2 sz  = size;
    if (sz.x <= 0) sz.x = Avail();
    if (sz.y <= 0) sz.y = 26.0f;

    bool pressed = ImGui::InvisibleButton(label, sz);
    bool hovered = ImGui::IsItemHovered();
    bool held    = ImGui::IsItemActive();

    ImVec4 bg = held ? col::FrameActive : hovered ? col::FrameHover : col::FrameBg;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, pos + sz, U32(bg), metric::FrameRounding);
    DrawBorder(dl, pos, pos + sz, metric::FrameRounding);
    if (hovered) // faint accent underline on hover
        dl->AddLine(ImVec2(pos.x + 2, pos.y + sz.y - 2),
                    ImVec2(pos.x + sz.x - 2, pos.y + sz.y - 2),
                    U32(WithAlpha(Accent(), 0.6f)), 1.0f);

    const char* end = LabelEnd(label);
    ImVec2 ts = ImGui::CalcTextSize(label, end);
    dl->AddText(pos + (sz - ts) * 0.5f,
                U32(hovered ? col::TextBright : col::Text), label, end);
    return pressed;
}

// ==========================================================================
// color edit (right-aligned swatch)
// ==========================================================================
bool ColorEdit(const char* label, float col4[4])
{
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label, LabelEnd(label));
    ImGui::SameLine();

    float sw = ImGui::GetFrameHeight() + 14.0f;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - sw);

    char id[160]; ImFormatString(id, IM_ARRAYSIZE(id), "##%s", label);
    ImGuiColorEditFlags f = ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel |
                            ImGuiColorEditFlags_AlphaPreviewHalf;
    return ImGui::ColorEdit4(id, col4, f);
}

// ==========================================================================
// keybind (click, then press a key)
// ==========================================================================
bool Keybind(const char* label, int* key)
{
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label, LabelEnd(label));
    ImGui::SameLine();

    ImGuiStorage* st = ImGui::GetStateStorage();
    ImGuiID listenKey = ImGui::GetID(label);
    bool listening = st->GetBool(listenKey, false);

    const char* name = listening ? "..." : ImGui::GetKeyName((ImGuiKey)*key);
    char btn[64]; ImFormatString(btn, IM_ARRAYSIZE(btn), "[%s]", name);
    ImVec2 ts = ImGui::CalcTextSize(btn);
    float w = ImMax(ts.x + 16.0f, 48.0f);

    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - w);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImVec2 sz(w, ImGui::GetFrameHeight());

    bool pressed = ImGui::InvisibleButton(label, sz);
    bool hovered = ImGui::IsItemHovered();
    if (pressed) { listening = !listening; st->SetBool(listenKey, listening); }

    bool changed = false;
    if (listening)
    {
        for (ImGuiKey k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END;
             k = (ImGuiKey)(k + 1))
        {
            if (k == ImGuiKey_MouseLeft || k == ImGuiKey_MouseRight) continue;
            if (ImGui::IsKeyPressed(k, false))
            {
                *key = (int)k; changed = true; listening = false;
                st->SetBool(listenKey, false);
                break;
            }
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, pos + sz, U32(listening ? col::FrameActive : col::FrameBg),
                      metric::FrameRounding);
    DrawBorder(dl, pos, pos + sz, metric::FrameRounding);
    ImU32 tc = U32(listening ? Accent() : hovered ? col::TextBright : col::TextDim);
    dl->AddText(pos + (sz - ts) * 0.5f, tc, btn);
    return changed;
}

// ==========================================================================
// misc
// ==========================================================================
void Caption(const char* text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, col::TextDim);
    ImGui::TextUnformatted(text, LabelEnd(text));
    ImGui::PopStyleColor();
}

// ==========================================================================
// icon tab-rail
// ==========================================================================
void BeginTabRail(float width)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col::GroupBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 6));
    ImGui::BeginChild("##tabrail", ImVec2(width, 0), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar);
}

bool TabRailButton(const char* icon, bool selected)
{
    float w = Avail();
    float h = 42.0f;
    ImVec2 pos = ImGui::GetCursorScreenPos();

    bool pressed = ImGui::InvisibleButton(icon, ImVec2(w, h));
    bool hovered = ImGui::IsItemHovered();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (selected)
        dl->AddRectFilled(pos, ImVec2(pos.x + 2.0f, pos.y + h), U32(Accent()));

    ImU32 c = U32(selected ? col::TextBright : hovered ? col::Text : col::TextDim);
    ImGui::PushFont(Fonts::Default, Fonts::RailIcon);
    ImVec2 is = ImGui::CalcTextSize(icon);
    dl->AddText(Fonts::Default, Fonts::RailIcon,
                ImVec2(pos.x + (w - is.x) * 0.5f, pos.y + (h - is.y) * 0.5f), c, icon);
    ImGui::PopFont();
    return pressed;
}

void EndTabRail()
{
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

} // namespace dione::ui
