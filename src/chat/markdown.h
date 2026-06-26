#pragma once

// Lightweight markdown parser and ImGui renderer for the chat transcript.
// Parses into a flat list of blocks; each block knows its type and its inline
// spans (bold, italic, code). Renders with the dione font system: Segoe UI for
// prose, Consolas for code, Segoe UI Bold for emphasis/headings.

#include <string>
#include <variant>
#include <vector>

namespace dione::chat {

// ---- inline spans ----------------------------------------------------------

enum class SpanType { Text, Bold, Italic, Code };

struct Span
{
    SpanType   type = SpanType::Text;
    std::string text;
};

// ---- block types -----------------------------------------------------------

enum class BlockType { Paragraph, Heading, CodeBlock, BulletList, NumberedList, Blockquote };

struct HeadingMeta       { int level = 1; };
struct CodeBlockMeta     { std::string language; };
struct NumberedListMeta  { int start = 1; };
struct BulletListMeta    {};
struct BlockquoteMeta    {};

using BlockMeta = std::variant<std::monostate, HeadingMeta, CodeBlockMeta,
                               BulletListMeta, NumberedListMeta, BlockquoteMeta>;

struct Block
{
    BlockType                type = BlockType::Paragraph;
    std::string              text;        // raw text (for plain / heading blocks)
    std::string              codeText;    // raw code content (for CodeBlocks)
    std::vector<Span>        spans;       // parsed inline spans (for Paragraph / Blockquote)
    BlockMeta                meta;
};

// ---- parser ----------------------------------------------------------------

// Parse a markdown string into a vector of Block.
std::vector<Block> ParseMarkdown(const std::string& markdown);

// ---- renderer --------------------------------------------------------------

// Render parsed blocks inside the current ImGui context.
void RenderMarkdown(const std::vector<Block>& blocks);

// Copy the content of a single code block to the clipboard.
void CopyCodeBlock(const Block& block);

} // namespace dione::chat