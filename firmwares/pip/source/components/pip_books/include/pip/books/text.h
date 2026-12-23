#pragma once

#include <cstdint>

// Pip's book text, the one format the reader lays out. EPUB and TXT books are
// turned into it once, when first opened, and kept on the card. It is UTF-8
// with a few control bytes, which never occur in the cleaned text:
//
//   '\n'          ends a paragraph
//   '\x0B'        a line break inside a paragraph (<br>)
//   '\x01' '\x02' italic on, off
//   '\x03' '\x04' bold on, off
//
// Styles never cross a paragraph's end. A paragraph may start with a kind
// byte, kKindBase + the kind; without one it is Body. Two kinds of paragraph
// hold only their kind byte: PageBreak and Rule. An empty paragraph is a
// blank line.
namespace pip::books::text {

inline constexpr int kVersion = 1;

inline constexpr char kParagraphEnd = '\n';
inline constexpr char kLineBreak = '\x0B';
inline constexpr char kItalicOn = '\x01';
inline constexpr char kItalicOff = '\x02';
inline constexpr char kBoldOn = '\x03';
inline constexpr char kBoldOff = '\x04';
inline constexpr char kKindBase = '\x10';

enum class Kind : uint8_t {
    Body = 0,        // first line indented, justified
    Heading = 1,     // h1, h2: larger, bold, centered
    Subheading = 2,  // h3 to h6: bold, centered
    Centered = 3,
    Quote = 4,       // indented on both sides
    Verse = 5,       // <pre> and poems: lines kept, nothing justified
    Item = 6,        // a list item, with a bullet
    Plain = 7,       // Body without the indent: after headings, table rows
    PageBreak = 8,   // the rest of the page stays empty
    Rule = 9,        // a short line across (<hr>)
};

inline constexpr int kKinds = 10;

inline bool is_kind_byte(char c)
{
    return c >= kKindBase && c < kKindBase + kKinds;
}

}  // namespace pip::books::text
