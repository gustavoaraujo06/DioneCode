#include "chat/markdown.h"

#include "ui/style.h"
#include "ui/fonts.h"
#include "IconsFontAwesome6.h"

#include "imgui.h"

#include <algorithm>
#include <cstring>
#include <regex>
#include <sstream>

namespace dione::chat {
namespace {

// ---- inline parser ---------------------------------------------------------

// Parse a single line of text into inline spans (bold **, italic *, inline code `).
std::vector<Span> ParseInlineSpans(const std::string& line)
{
    std::vector<Span> spans;
    size_t i = 0;
    while (i < line.size())
    {
        // Bold: **...**
        if (i + 1 < line.size() && line[i] == '*' && line[i + 1] == '*')
        {
            size_t end = line.find("**", i + 2);
            if (end != std::string::npos)
            {
                if (end > i + 2)
                    spans.push_back({ SpanType::Bold, line.substr(i + 2, end - i - 2) });
                i = end + 2;
                continue;
            }
        }
        // Italic: *...* (single, not double)
        if (line[i] == '*' && !(i + 1 < line.size() && line[i + 1] == '*'))
        {
            size_t end = line.find('*', i + 1);
            if (end != std::string::npos)
            {
                if (end > i + 1)
                    spans.push_back({ SpanType::Italic, line.substr(i + 1, end - i - 1) });
                i = end + 1;
                continue;
            }
        }
        // Inline code: `...`
        if (line[i] == '`')
        {
            size_t end = line.find('`', i + 1);
            if (end != std::string::npos)
            {
                if (end > i + 1)
                    spans.push_back({ SpanType::Code, line.substr(i + 1, end - i - 1) });
                i = end + 1;
                continue;
            }
        }
        // Plain text (or an unmatched delimiter): consume at least the current
        // character, then run up to the next potential span start. Scanning from
        // i + 1 guarantees forward progress even when line[i] is a '*' or '`' that
        // did not open a complete span — e.g. a half-streamed "**bold" before its
        // closing delimiter has arrived. Without this the loop never advances and
        // the UI thread hangs while re-parsing partial markdown every frame.
        size_t next = line.size();
        for (size_t j = i + 1; j < line.size(); ++j)
        {
            if (line[j] == '*' || line[j] == '`')
            {
                next = j;
                break;
            }
        }
        spans.push_back({ SpanType::Text, line.substr(i, next - i) });
        i = next;
    }
    return spans;
}

// ---- block parser ----------------------------------------------------------

// Split raw markdown into logical lines, handling \r\n and \n.
std::vector<std::string> SplitLines(const std::string& text)
{
    std::vector<std::string> out;
    std::istringstream ss(text);
    std::string line;
    while (std::getline(ss, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        out.push_back(line);
    }
    return out;
}

// Trim leading spaces (up to 3) from a line — used for blockquotes.
std::string TrimLeft(const std::string& s, size_t max = 3)
{
    size_t i = 0;
    while (i < s.size() && i < max && s[i] == ' ') ++i;
    return s.substr(i);
}

bool StartsWith(const std::string& s, const std::string& prefix)
{
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool IsHeading(const std::string& line)
{
    return StartsWith(line, "### ") || StartsWith(line, "## ") || StartsWith(line, "# ");
}

int HeadingLevel(const std::string& line)
{
    int n = 0;
    while (n < 3 && n < (int)line.size() && line[n] == '#') ++n;
    if (n > 0 && n < (int)line.size() && line[n] == ' ') return n;
    return 0;
}

bool IsCodeFence(const std::string& line)
{
    return StartsWith(line, "```");
}

bool IsBulletList(const std::string& line)
{
    return StartsWith(line, "- ") || StartsWith(line, "* ");
}

bool IsNumberedList(const std::string& line)
{
    // Must start with digits + ". "
    if (line.empty() || !std::isdigit(line[0])) return false;
    size_t i = 0;
    while (i < line.size() && std::isdigit(line[i])) ++i;
    return i > 0 && i + 1 < line.size() && line[i] == '.' && line[i + 1] == ' ';
}

bool IsBlockquote(const std::string& line)
{
    return StartsWith(line, "> ");
}

// Strip list marker from a line (- / * / 1.)
std::string StripListMarker(const std::string& line)
{
    if (StartsWith(line, "- "))
        return line.substr(2);
    if (StartsWith(line, "* "))
        return line.substr(2);
    // Numbered
    size_t i = 0;
    while (i < line.size() && std::isdigit(line[i])) ++i;
    if (i > 0 && i + 2 <= line.size() && line[i] == '.' && line[i + 1] == ' ')
        return line.substr(i + 2);
    return line;
}

// Collect consecutive lines with a predicate; returns the range [pos, end).
size_t TakeWhile(const std::vector<std::string>& lines, size_t pos,
                 bool (*pred)(const std::string&))
{
    size_t end = pos;
    while (end < lines.size() && pred(lines[end])) ++end;
    return end;
}

} // namespace

std::vector<Block> ParseMarkdown(const std::string& markdown)
{
    std::vector<Block> blocks;
    auto lines = SplitLines(markdown);
    size_t i = 0;

    while (i < lines.size())
    {
        const std::string& line = lines[i];

        // Skip empty lines
        if (line.empty())
        {
            ++i;
            continue;
        }

        // Code fence: collect until closing fence
        if (IsCodeFence(line))
        {
            std::string lang;
            std::string open = line.substr(3);
            lang = TrimLeft(open);
            if (!lang.empty() && lang.back() == '`') lang.pop_back();
            lang = TrimLeft(lang);

            std::string code;
            ++i;
            while (i < lines.size() && !IsCodeFence(lines[i]))
            {
                if (!code.empty()) code += '\n';
                code += lines[i];
                ++i;
            }
            if (i < lines.size()) ++i; // skip closing fence

            Block b;
            b.type = BlockType::CodeBlock;
            b.codeText = code;
            b.meta = CodeBlockMeta{ lang };
            blocks.push_back(std::move(b));
            continue;
        }

        // Heading
        if (IsHeading(line))
        {
            int level = HeadingLevel(line);
            std::string text = line.substr(level + 1);
            Block b;
            b.type = BlockType::Heading;
            b.text = text;
            b.meta = HeadingMeta{ level };
            blocks.push_back(std::move(b));
            ++i;
            continue;
        }

        // Blockquote
        if (IsBlockquote(line))
        {
            std::string text = line.substr(2);
            ++i;
            // Collect continuation lines (also > -prefixed or indented)
            while (i < lines.size() && IsBlockquote(lines[i]))
            {
                text += '\n';
                text += lines[i].substr(2);
                ++i;
            }
            Block b;
            b.type = BlockType::Blockquote;
            b.text = text;
            b.spans = ParseInlineSpans(text);
            b.meta = BlockquoteMeta{};
            blocks.push_back(std::move(b));
            continue;
        }

        // Bullet list
        if (IsBulletList(line))
        {
            // Take all consecutive bullet items
            std::vector<std::string> items;
            while (i < lines.size() && IsBulletList(lines[i]))
            {
                items.push_back(StripListMarker(lines[i]));
                ++i;
            }
            Block b;
            b.type = BlockType::BulletList;
            b.meta = BulletListMeta{};
            for (const auto& item : items)
            {
                if (!b.text.empty()) b.text += '\n';
                b.text += item;
                auto s = ParseInlineSpans(item);
                b.spans.insert(b.spans.end(), s.begin(), s.end());
            }
            blocks.push_back(std::move(b));
            continue;
        }

        // Numbered list
        if (IsNumberedList(line))
        {
            std::vector<std::string> items;
            while (i < lines.size() && IsNumberedList(lines[i]))
            {
                items.push_back(StripListMarker(lines[i]));
                ++i;
            }
            Block b;
            b.type = BlockType::NumberedList;
            b.meta = NumberedListMeta{ 1 };
            for (const auto& item : items)
            {
                if (!b.text.empty()) b.text += '\n';
                b.text += item;
                auto s = ParseInlineSpans(item);
                b.spans.insert(b.spans.end(), s.begin(), s.end());
            }
            blocks.push_back(std::move(b));
            continue;
        }

        // Paragraph: collect non-empty lines until a special block start or blank line
        {
            std::string para;
            while (i < lines.size() && !lines[i].empty() &&
                   !IsHeading(lines[i]) && !IsCodeFence(lines[i]) &&
                   !IsBulletList(lines[i]) && !IsNumberedList(lines[i]) &&
                   !IsBlockquote(lines[i]))
            {
                if (!para.empty()) para += '\n';
                para += lines[i];
                ++i;
            }

            if (!para.empty())
            {
                Block b;
                b.type = BlockType::Paragraph;
                b.text = para;
                b.spans = ParseInlineSpans(para);
                blocks.push_back(std::move(b));
            }
        }
    }

    return blocks;
}

// ---- renderer --------------------------------------------------------------

namespace {

// Push mono for code, bold for emphasis, dim for italic; else default font.
void PushSpanStyle(SpanType type)
{
    if (type == SpanType::Code)
    {
        ImGui::PushFont(ui::Fonts::Mono);
        ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::Accent()));
    }
    else if (type == SpanType::Bold)
    {
        ImGui::PushFont(ui::Fonts::Bold);
        ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::TextBright));
    }
    else if (type == SpanType::Italic)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::TextDim));
    }
}

void PopSpanStyle(SpanType type)
{
    if (type == SpanType::Code || type == SpanType::Bold)
    {
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    else if (type == SpanType::Italic)
    {
        ImGui::PopStyleColor();
    }
}

// Render inline spans as flowing text wrapped to `wrapWidth`. ImGui cannot reflow
// mixed-style text on its own, so we lay the spans out word by word and break to a
// new line whenever the next word would overrun the right edge. (The old approach
// rendered each span with one SameLine + PushTextWrapPos, which collapsed to a 1px
// wrap width near the right edge and printed text one character per line.)
void RenderInlineSpans(const std::vector<Span>& spans, float wrapWidth)
{
    const float startX = ImGui::GetCursorPosX();
    const float avail  = (wrapWidth > 0) ? wrapWidth : ImGui::GetContentRegionAvail().x;
    const float rightX = startX + avail;
    const float spaceW = ImGui::CalcTextSize(" ").x;

    bool atLineStart = true;  // next word starts a fresh (possibly wrapped) line
    bool pendingSpace = false; // a separating space seen but not yet emitted

    for (const auto& s : spans)
    {
        size_t i = 0;
        while (i < s.text.size())
        {
            char c = s.text[i];
            if (c == '\n') { atLineStart = true; pendingSpace = false; ++i; continue; }
            if (c == ' ')  { pendingSpace = true; ++i; continue; }

            size_t j = i;
            while (j < s.text.size() && s.text[j] != ' ' && s.text[j] != '\n') ++j;
            std::string word = s.text.substr(i, j - i);
            i = j;

            PushSpanStyle(s.type);
            float wordW = ImGui::CalcTextSize(word.c_str()).x;
            if (!atLineStart)
            {
                float gap = pendingSpace ? spaceW : 0.0f;
                if (ImGui::GetCursorPosX() + gap + wordW > rightX)
                    atLineStart = true;            // wrap: next item drops to a new line
                else
                    ImGui::SameLine(0.0f, gap);
            }
            ImGui::TextUnformatted(word.c_str());
            PopSpanStyle(s.type);

            atLineStart = false;
            pendingSpace = false;
        }
    }
}

} // namespace

void RenderMarkdown(const std::vector<Block>& blocks)
{
    float contentW = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    for (size_t bi = 0; bi < blocks.size(); ++bi)
    {
        const Block& b = blocks[bi];

        switch (b.type)
        {
        case BlockType::Paragraph:
        {
            RenderInlineSpans(b.spans, contentW);
            ImGui::Dummy(ImVec2(0, 4));
            break;
        }

        case BlockType::Heading:
        {
            auto& hm = std::get<HeadingMeta>(b.meta);
            ImGui::PushFont(ui::Fonts::Bold);
            float scale = (hm.level == 1 ? 1.6f : (hm.level == 2 ? 1.35f : 1.15f));
            ImGui::SetWindowFontScale(scale);
            ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::TextBright));
            ImGui::TextUnformatted(b.text.c_str());
            ImGui::PopStyleColor();
            ImGui::SetWindowFontScale(1.0f);
            ImGui::PopFont();
            ImGui::Dummy(ImVec2(0, 6));
            break;
        }

        case BlockType::CodeBlock:
        {
            auto& cm = std::get<CodeBlockMeta>(b.meta);
            ImVec2 cursor = ImGui::GetCursorScreenPos();

            // Background
            const float pad = 10.0f;
            float codeW = contentW;
            float textH = ImGui::CalcTextSize(b.codeText.c_str(), nullptr, false, codeW - pad * 2).y;
            float boxH = textH + pad * 2.0f;

            // Language label + copy button row
            float labelH = 0;
            if (!cm.language.empty())
            {
                labelH = ImGui::GetTextLineHeight() + 4;
                boxH += labelH + 4;
            }

            // Reserve space and draw background
            ImGui::Dummy(ImVec2(codeW, boxH));
            ImVec2 end = cursor + ImVec2(codeW, boxH);
            dl->AddRectFilled(cursor, end, ui::U32(ui::col::FrameBg), 3.0f);

            // Language label
            if (!cm.language.empty())
            {
                ImGui::SetCursorScreenPos(cursor + ImVec2(pad, 4));
                ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::TextDim));
                ImGui::TextUnformatted(cm.language.c_str());
                ImGui::PopStyleColor();
            }

            // Copy button (right-aligned in header row)
            if (!cm.language.empty())
            {
                ImGui::SetCursorScreenPos(cursor + ImVec2(codeW - 70, 2));
                if (ImGui::SmallButton(ICON_FA_COPY " Copy"))
                    CopyCodeBlock(b);
            }

            // Code text
            float textStartY = labelH > 0 ? cursor.y + labelH + 4 : cursor.y + pad;
            ImGui::SetCursorScreenPos(ImVec2(cursor.x + pad, textStartY));
            ImGui::PushFont(ui::Fonts::Mono);
            ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::Text));
            ImGui::PushTextWrapPos(cursor.x + codeW - pad);
            ImGui::TextUnformatted(b.codeText.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
            ImGui::PopFont();

            ImGui::Dummy(ImVec2(0, 4));
            break;
        }

        case BlockType::BulletList:
        {
            // Split text by newlines for list items
            std::istringstream ss(b.text);
            std::string item;
            size_t itemIdx = 0;
            while (std::getline(ss, item))
            {
                if (item.empty()) continue;
                ImGui::Bullet();
                ImGui::SameLine();

                // Find the spans that correspond to this item (crude: find in b.spans)
                // For simplicity, just render the item as is
                std::vector<Span> itemSpans = ParseInlineSpans(item);
                RenderInlineSpans(itemSpans, contentW - 20);
                ++itemIdx;
            }
            ImGui::Dummy(ImVec2(0, 4));
            break;
        }

        case BlockType::NumberedList:
        {
            auto& nm = std::get<NumberedListMeta>(b.meta);
            std::istringstream ss(b.text);
            std::string item;
            int num = nm.start;
            while (std::getline(ss, item))
            {
                if (item.empty()) continue;
                ImGui::Text("%d.", num++);
                ImGui::SameLine();
                std::vector<Span> itemSpans = ParseInlineSpans(item);
                RenderInlineSpans(itemSpans, contentW - 30);
            }
            ImGui::Dummy(ImVec2(0, 4));
            break;
        }

        case BlockType::Blockquote:
        {
            ImVec2 cursor = ImGui::GetCursorScreenPos();
            const float barW = 3.0f;
            float textH = ImGui::CalcTextSize(b.text.c_str(), nullptr, false, contentW - barW - 10).y + 8;
            ImGui::Dummy(ImVec2(contentW, textH));

            // Accent bar on the left
            dl->AddRectFilled(cursor, cursor + ImVec2(barW, textH),
                              ui::U32(ui::Accent()), 2.0f);

            // Text
            ImGui::SetCursorScreenPos(cursor + ImVec2(barW + 8, 4));
            ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::TextDim));
            RenderInlineSpans(b.spans, contentW - barW - 10);
            ImGui::PopStyleColor();

            ImGui::Dummy(ImVec2(0, 4));
            break;
        }
        }
    }
}

void CopyCodeBlock(const Block& block)
{
    ImGui::SetClipboardText(block.codeText.c_str());
}

} // namespace dione::chat