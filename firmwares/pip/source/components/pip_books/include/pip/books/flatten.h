#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "pip/books/io.h"
#include "pip/books/text.h"
#include "pip/books/xml.h"

namespace pip::books {

// A place in the book text worth a name: a contents entry or a heading.
struct Chapter {
    std::string title;
    uint32_t offset = 0;  // into the book text
    uint8_t depth = 0;
};

// Turns XHTML documents, one after another, into the book text (text.h).
// CSS is not read; a few hints in class and style attributes are (italic,
// bold, centered, hidden, Gutenberg's page numbers).
class Flattener : public XmlHandler {
public:
    // An id to find in the next document; its offset is written to *offset.
    struct Anchor {
        std::string_view id;
        uint32_t *offset;
    };

    // Contents entries this close to the last page break don't start another
    // page: a subtitle under its chapter's heading.
    static constexpr uint32_t kBreakGap = 600;

    explicit Flattener(Sink &out) : out_(out) {}

    // A new document starts a new page, if anything came since the last break.
    void begin_document();
    // Ids in this document that start contents entries: each gets a page
    // break before it (see kBreakGap) and its offset recorded.
    void set_anchors(std::vector<Anchor> anchors) { anchors_ = std::move(anchors); }
    void end_document();

    uint32_t written() const { return written_; }
    bool failed() const { return failed_; }
    // Headings seen (h1 and h2), as a fallback for books without contents.
    const std::vector<Chapter> &headings() const { return headings_; }

    void start(std::string_view name, const std::vector<XmlAttribute> &attributes, bool empty) override;
    void end(std::string_view name) override;
    void text(std::string_view text) override;

private:
    enum class Tag : uint8_t {
        Other, Block, P, H12, H36, Pre, Li, Blockquote, Row, Cell, Italic, Bold
    };
    struct Open {
        std::string name;
        Tag tag = Tag::Other;
        bool italic = false;
        bool bold = false;
        bool centered = false;
    };

    void write(std::string_view bytes);
    void put(std::string_view bytes);  // visible text
    void open_paragraph();
    void end_paragraph();
    void page_break();
    void sync_styles();
    text::Kind current_kind() const;

    Sink &out_;
    uint32_t written_ = 0;
    uint32_t since_break_ = 0;
    bool failed_ = false;

    std::vector<Open> stack_;
    std::vector<Anchor> anchors_;
    int skip_depth_ = 0;
    int italic_ = 0;
    int bold_ = 0;
    int pre_ = 0;

    bool para_text_ = false;  // the paragraph has visible text
    text::Kind para_kind_ = text::Kind::Body;
    bool out_italic_ = false;
    bool out_bold_ = false;
    bool pending_space_ = false;
    int pending_breaks_ = 0;
    bool blank_requested_ = false;
    bool last_blank_ = true;  // a blank line, a page break or the start came last
    text::Kind last_kind_ = text::Kind::PageBreak;
    bool line_start_ = true;  // in <pre>: at the start of a line

    std::vector<Chapter> headings_;
    std::string heading_text_;
    bool heading_open_ = false;
    uint32_t heading_offset_ = 0;
};

// A plain-text book into the book text. UTF-8, else Windows-1252. Lines
// wrapped by hand (most of them 45 to 80 characters) are joined into
// paragraphs at blank lines. Lines like "CHAPTER IV." become headings on new
// pages and chapters. Project Gutenberg's "Title:" and "Author:" lines fill
// `title` and `author` when found.
bool flatten_txt(Source &in, Sink &out, std::vector<Chapter> &chapters, std::string &title, std::string &author);

}  // namespace pip::books
