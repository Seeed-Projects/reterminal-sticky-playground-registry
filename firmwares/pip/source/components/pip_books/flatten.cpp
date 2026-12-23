#include "pip/books/flatten.h"

#include <algorithm>
#include <cstring>

#include "pip/books/epub.h"

namespace pip::books {
namespace {

using text::Kind;

constexpr size_t kMaxHeadings = 2000;
constexpr size_t kMaxHeadingText = 240;

char kind_byte(Kind kind)
{
    return static_cast<char>(text::kKindBase + static_cast<int>(kind));
}

std::string lowered(std::string_view s)
{
    std::string out(s);
    for (char &c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

bool has(const std::string &hay, std::string_view needle)
{
    return hay.find(needle) != std::string::npos;
}

bool is_skipped(std::string_view name)
{
    static constexpr std::string_view kSkipped[] = {"head",  "script", "style", "svg",    "math",   "rt",
                                                    "rp",    "template", "object", "video", "audio", "iframe",
                                                    "canvas", "select", "textarea"};
    return std::find(std::begin(kSkipped), std::end(kSkipped), name) != std::end(kSkipped);
}

bool is_space_byte(char c)
{
    return static_cast<unsigned char>(c) <= 0x20 || c == 0x7F;
}

}  // namespace

void Flattener::write(std::string_view bytes)
{
    if (failed_ || bytes.empty()) {
        return;
    }
    if (!out_.write(bytes.data(), bytes.size())) {
        failed_ = true;
        return;
    }
    written_ += static_cast<uint32_t>(bytes.size());
    since_break_ += static_cast<uint32_t>(bytes.size());
}

void Flattener::begin_document()
{
    page_break();
    stack_.clear();
    anchors_.clear();
    skip_depth_ = 0;
    italic_ = 0;
    bold_ = 0;
    pre_ = 0;
}

void Flattener::end_document()
{
    end_paragraph();
    stack_.clear();
    anchors_.clear();
}

void Flattener::page_break()
{
    end_paragraph();
    if (since_break_ > 0) {
        const char page_break[] = {kind_byte(Kind::PageBreak), text::kParagraphEnd};
        write({page_break, 2});
        since_break_ = 0;
        last_blank_ = true;
        last_kind_ = Kind::PageBreak;
    }
}

Kind Flattener::current_kind() const
{
    int best = 0;
    Kind kind = Kind::Body;
    const auto consider = [&](Kind k, int rank) {
        if (rank > best) {
            best = rank;
            kind = k;
        }
    };
    for (const Open &o : stack_) {
        switch (o.tag) {
        case Tag::H12:
            consider(Kind::Heading, 7);
            break;
        case Tag::H36:
            consider(Kind::Subheading, 6);
            break;
        case Tag::Pre:
            consider(Kind::Verse, 5);
            break;
        case Tag::Li:
            consider(Kind::Item, 3);
            break;
        case Tag::Blockquote:
            consider(Kind::Quote, 2);
            break;
        case Tag::Row:
        case Tag::Cell:
            consider(Kind::Plain, 1);
            break;
        default:
            break;
        }
        if (o.centered) {
            consider(Kind::Centered, 4);
        }
    }
    return kind;
}

void Flattener::open_paragraph()
{
    para_kind_ = current_kind();
    if (para_kind_ == Kind::Body && (last_kind_ == Kind::Heading || last_kind_ == Kind::Subheading ||
                                     last_kind_ == Kind::PageBreak || last_kind_ == Kind::Rule)) {
        para_kind_ = Kind::Plain;  // no indent under a heading or a break
    }
    heading_offset_ = written_;
    heading_open_ = para_kind_ == Kind::Heading;
    heading_text_.clear();
    if (para_kind_ != Kind::Body) {
        const char byte = kind_byte(para_kind_);
        write({&byte, 1});
    }
    para_text_ = true;
    out_italic_ = false;
    out_bold_ = false;
    pending_space_ = false;
    pending_breaks_ = 0;
    blank_requested_ = false;
}

void Flattener::end_paragraph()
{
    if (para_text_) {
        if (out_italic_) {
            write({&text::kItalicOff, 1});
        }
        if (out_bold_) {
            write({&text::kBoldOff, 1});
        }
        write({&text::kParagraphEnd, 1});
        if (heading_open_ && headings_.size() < kMaxHeadings) {
            std::string title = tidy_label(heading_text_);
            if (!title.empty()) {
                headings_.push_back({std::move(title), heading_offset_, 0});
            }
        }
        heading_open_ = false;
        last_kind_ = para_kind_;
        last_blank_ = false;
        para_text_ = false;
    } else if (blank_requested_ && !last_blank_) {
        write({&text::kParagraphEnd, 1});
        last_blank_ = true;
    }
    blank_requested_ = false;
    pending_space_ = false;
    pending_breaks_ = 0;
    line_start_ = true;
}

void Flattener::sync_styles()
{
    const bool italic = italic_ > 0;
    const bool bold = bold_ > 0;
    if (italic != out_italic_) {
        write({italic ? &text::kItalicOn : &text::kItalicOff, 1});
        out_italic_ = italic;
    }
    if (bold != out_bold_) {
        write({bold ? &text::kBoldOn : &text::kBoldOff, 1});
        out_bold_ = bold;
    }
}

void Flattener::put(std::string_view bytes)
{
    if (!para_text_) {
        open_paragraph();
    } else if (pending_breaks_ > 0) {
        for (int i = 0; i < pending_breaks_; ++i) {
            write({&text::kLineBreak, 1});
        }
        if (heading_open_) {
            heading_text_.push_back(' ');
        }
    } else if (pending_space_) {
        write(" ");
        if (heading_open_) {
            heading_text_.push_back(' ');
        }
    }
    pending_space_ = false;
    pending_breaks_ = 0;
    sync_styles();
    write(bytes);
    if (heading_open_ && heading_text_.size() < kMaxHeadingText) {
        heading_text_.append(bytes);
    }
}

void Flattener::start(std::string_view name, const std::vector<XmlAttribute> &attributes, bool empty)
{
    if (skip_depth_ > 0) {
        if (!empty) {
            ++skip_depth_;
        }
        return;
    }
    if (is_skipped(name)) {
        if (!empty) {
            skip_depth_ = 1;
        }
        return;
    }
    std::string cls;
    std::string style;
    if (const std::string *v = XmlParser::attribute(attributes, "class")) {
        cls = lowered(*v);
    }
    if (const std::string *v = XmlParser::attribute(attributes, "style")) {
        style = lowered(*v);
        style.erase(std::remove(style.begin(), style.end(), ' '), style.end());
    }
    const std::string *type = XmlParser::attribute(attributes, "epub:type");
    if (has(cls, "pagenum") || has(style, "display:none") || (type != nullptr && has(*type, "pagebreak"))) {
        if (!empty) {
            skip_depth_ = 1;  // page numbers from the printed book, hidden text
        }
        return;
    }
    if (name == "br") {
        if (para_text_) {
            pending_breaks_ = std::min(pending_breaks_ + 1, 2);
        } else {
            blank_requested_ = true;
        }
        return;
    }
    if (name == "hr") {
        end_paragraph();
        if (last_kind_ != Kind::Rule && since_break_ > 0) {
            const char rule[] = {kind_byte(Kind::Rule), text::kParagraphEnd};
            write({rule, 2});
            last_kind_ = Kind::Rule;
            last_blank_ = false;
        }
        return;
    }

    Tag tag = Tag::Other;
    if (name == "p") {
        tag = Tag::P;
    } else if (name == "h1" || name == "h2") {
        tag = Tag::H12;
    } else if (name == "h3" || name == "h4" || name == "h5" || name == "h6") {
        tag = Tag::H36;
    } else if (name == "pre") {
        tag = Tag::Pre;
    } else if (name == "li") {
        tag = Tag::Li;
    } else if (name == "blockquote" || name == "dd") {
        tag = Tag::Blockquote;
    } else if (name == "tr" || name == "dt" || name == "caption" || name == "figcaption") {
        tag = Tag::Row;
    } else if (name == "td" || name == "th") {
        tag = Tag::Cell;
    } else if (name == "i" || name == "em" || name == "cite" || name == "var" || name == "dfn") {
        tag = Tag::Italic;
    } else if (name == "b" || name == "strong") {
        tag = Tag::Bold;
    } else if (name == "div" || name == "section" || name == "article" || name == "header" || name == "footer" ||
               name == "aside" || name == "nav" || name == "figure" || name == "center" || name == "address" ||
               name == "ul" || name == "ol" || name == "dl" || name == "table" || name == "tbody" ||
               name == "thead" || name == "tfoot" || name == "body" || name == "main" || name == "hgroup" ||
               name == "details" || name == "summary") {
        tag = Tag::Block;
    }
    const bool block = tag == Tag::Block || tag == Tag::P || tag == Tag::H12 || tag == Tag::H36 ||
                       tag == Tag::Pre || tag == Tag::Li || tag == Tag::Blockquote || tag == Tag::Row;
    if (block) {
        end_paragraph();
    } else if (tag == Tag::Cell && para_text_) {
        pending_space_ = true;
    }

    // A contents entry starts here: a new page, unless one just started.
    const std::string *id = XmlParser::attribute(attributes, "id");
    if (id == nullptr && name == "a") {
        id = XmlParser::attribute(attributes, "name");
    }
    if (id != nullptr && !anchors_.empty()) {
        for (auto it = anchors_.begin(); it != anchors_.end(); ++it) {
            if (it->id == *id) {
                if (!para_text_ && since_break_ >= kBreakGap) {
                    page_break();
                }
                *it->offset = written_;
                anchors_.erase(it);
                break;
            }
        }
    }
    if (empty) {
        return;
    }
    Open open;
    open.name = name;
    open.tag = tag;
    open.italic = tag == Tag::Italic || has(style, "font-style:italic");
    open.bold = tag == Tag::Bold || has(style, "font-weight:bold");
    open.centered = name == "center" || has(cls, "center") || has(style, "text-align:center");
    if (open.italic) {
        ++italic_;
    }
    if (open.bold) {
        ++bold_;
    }
    if (tag == Tag::Pre) {
        ++pre_;
        line_start_ = true;
    }
    stack_.push_back(std::move(open));
}

void Flattener::end(std::string_view name)
{
    if (skip_depth_ > 0) {
        --skip_depth_;
        return;
    }
    size_t at = stack_.size();
    while (at > 0 && stack_[at - 1].name != name) {
        --at;
    }
    if (at == 0) {
        return;  // nothing open by that name: ignore it
    }
    bool block = false;
    while (stack_.size() >= at) {
        const Open &o = stack_.back();
        if (o.italic) {
            --italic_;
        }
        if (o.bold) {
            --bold_;
        }
        if (o.tag == Tag::Pre) {
            --pre_;
        }
        if (o.tag != Tag::Other && o.tag != Tag::Italic && o.tag != Tag::Bold && o.tag != Tag::Cell) {
            block = true;
        }
        stack_.pop_back();
    }
    if (block) {
        end_paragraph();
    }
}

void Flattener::text(std::string_view t)
{
    if (skip_depth_ > 0) {
        return;
    }
    size_t i = 0;
    while (i < t.size()) {
        const char c = t[i];
        if (pre_ > 0) {
            if (c == '\n') {
                if (para_text_) {
                    pending_breaks_ = std::min(pending_breaks_ + 1, 2);
                }
                line_start_ = true;
                ++i;
                continue;
            }
            if (c == ' ' || c == '\t') {
                if (line_start_) {
                    for (int n = c == '\t' ? 4 : 1; n > 0; --n) {
                        put("\xC2\xA0");  // keep the verse's indent: no-break spaces
                    }
                } else {
                    pending_space_ = para_text_;
                }
                ++i;
                continue;
            }
        }
        if (is_space_byte(c)) {
            pending_space_ = para_text_;
            ++i;
            continue;
        }
        size_t j = i;
        while (j < t.size() && !is_space_byte(t[j])) {
            ++j;
        }
        std::string_view run = t.substr(i, j - i);
        // Drop byte-order marks.
        size_t bom;
        while ((bom = run.find("\xEF\xBB\xBF")) != std::string_view::npos) {
            if (bom > 0) {
                put(run.substr(0, bom));
            }
            run.remove_prefix(bom + 3);
        }
        if (!run.empty()) {
            put(run);
        }
        line_start_ = false;
        i = j;
    }
}

// --- Plain-text books ---

namespace {

// Windows-1252's 0x80-0x9F; the rest of the high half is Latin-1.
constexpr uint16_t kCp1252High[32] = {
    0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD, 0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178,
};

std::string_view trim(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
        s.remove_suffix(1);
    }
    return s;
}

size_t characters(std::string_view s)
{
    size_t n = 0;
    for (char c : s) {
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
            ++n;
        }
    }
    return n;
}

bool starts_with_word(std::string_view line, std::string_view word)
{
    if (line.size() < word.size()) {
        return false;
    }
    for (size_t i = 0; i < word.size(); ++i) {
        char c = line[i];
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        if (c != word[i]) {
            return false;
        }
    }
    return line.size() == word.size() || !((line[word.size()] >= 'a' && line[word.size()] <= 'z') ||
                                           (line[word.size()] >= 'A' && line[word.size()] <= 'Z'));
}

// "CHAPTER IV.", "Chapter 12: The Storm", "PART TWO", "Prologue".
bool is_heading_line(std::string_view line)
{
    if (line.size() > 60) {
        return false;
    }
    for (std::string_view word : {"prologue", "epilogue", "preface"}) {
        if (starts_with_word(line, word) && characters(line) <= word.size() + 2) {
            return true;
        }
    }
    for (std::string_view word : {"chapter", "book", "part"}) {
        if (!starts_with_word(line, word) || line.size() < word.size() + 2 || line[word.size()] != ' ') {
            continue;
        }
        const std::string_view rest = line.substr(word.size() + 1);
        size_t n = 0;
        while (n < rest.size() && ((rest[n] >= '0' && rest[n] <= '9') || std::strchr("IVXLCivxlc", rest[n]))) {
            ++n;
        }
        if (n > 0 && (n == rest.size() || !((rest[n] >= 'a' && rest[n] <= 'z') || (rest[n] >= 'A' && rest[n] <= 'Z')))) {
            return true;
        }
        for (std::string_view number : {"one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten",
                                        "first", "second", "third", "the"}) {
            if (starts_with_word(rest, number)) {
                return true;
            }
        }
    }
    return false;
}

struct TextWriter {
    Sink &out;
    uint32_t written = 0;
    uint32_t since_break = 0;
    bool failed = false;
    Kind last = Kind::PageBreak;
    bool last_blank = true;

    void write(std::string_view bytes)
    {
        if (!failed && !bytes.empty()) {
            failed = !out.write(bytes.data(), bytes.size());
            written += static_cast<uint32_t>(bytes.size());
            since_break += static_cast<uint32_t>(bytes.size());
        }
    }
    void paragraph(Kind kind, std::string_view body)
    {
        if (kind == Kind::Body && (last == Kind::Heading || last == Kind::PageBreak)) {
            kind = Kind::Plain;
        }
        if (kind != Kind::Body) {
            const char byte = kind_byte(kind);
            write({&byte, 1});
        }
        write(body);
        write("\n");
        last = kind;
        last_blank = false;
    }
    void blank()
    {
        if (!last_blank) {
            write("\n");
            last_blank = true;
        }
    }
    void page_break()
    {
        if (since_break > 0) {
            const char page_break[] = {kind_byte(Kind::PageBreak), text::kParagraphEnd};
            write({page_break, 2});
            since_break = 0;
            last = Kind::PageBreak;
            last_blank = true;
        }
    }
};

// Calls on_line for each line (without its end), the last one even unended.
template <typename F>
bool for_each_line(Source &in, std::string &buffer, F &&on_line)
{
    constexpr size_t kChunk = 4096;
    std::string line;
    const uint32_t size = in.size();
    for (uint32_t at = 0; at < size;) {
        buffer.resize(std::min<size_t>(kChunk, size - at));
        const size_t got = in.read(at, buffer.data(), buffer.size());
        if (got == 0) {
            return false;
        }
        at += static_cast<uint32_t>(got);
        size_t start = 0;
        for (size_t i = 0; i < got; ++i) {
            if (buffer[i] == '\n') {
                line.append(buffer, start, i - start);
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                if (!on_line(std::string_view(line))) {
                    return false;
                }
                line.clear();
                start = i + 1;
            }
        }
        line.append(buffer, start, got - start);
        if (line.size() > 64 * 1024) {
            if (!on_line(std::string_view(line))) {  // no line ends: pass it on in pieces
                return false;
            }
            line.clear();
        }
    }
    if (!line.empty()) {
        if (line.back() == '\r') {
            line.pop_back();
        }
        return on_line(std::string_view(line));
    }
    return true;
}

}  // namespace

bool flatten_txt(Source &in, Sink &out, std::vector<Chapter> &chapters, std::string &title, std::string &author)
{
    chapters.clear();
    std::string buffer;

    // First pass: the encoding, how lines are wrapped, Gutenberg's header.
    bool utf8 = true;
    int continuation = 0;
    size_t nonempty = 0;
    size_t wrapped = 0;
    size_t line_number = 0;
    const bool read_ok = for_each_line(in, buffer, [&](std::string_view line) {
        if (line_number == 0 && line.substr(0, 3) == "\xEF\xBB\xBF") {
            line.remove_prefix(3);  // a byte-order mark
        }
        for (char ch : line) {
            const auto c = static_cast<unsigned char>(ch);
            if (continuation > 0) {
                if ((c & 0xC0) != 0x80) {
                    utf8 = false;
                }
                --continuation;
            } else if (c >= 0xF0 && c < 0xF8) {
                continuation = 3;
            } else if (c >= 0xE0 && c < 0xF0) {
                continuation = 2;
            } else if (c >= 0xC2 && c < 0xE0) {
                continuation = 1;
            } else if (c >= 0x80) {
                utf8 = false;
            }
        }
        continuation = 0;  // a sequence cut by a line end is not UTF-8 either
        const std::string_view trimmed = trim(line);
        if (!trimmed.empty()) {
            ++nonempty;
            const size_t n = characters(trimmed);
            if (n >= 45 && n <= 80) {
                ++wrapped;
            }
        }
        if (line_number++ < 200) {
            if (title.empty() && trimmed.substr(0, 6) == "Title:") {
                title = trim(trimmed.substr(6));
            } else if (author.empty() && trimmed.substr(0, 7) == "Author:") {
                author = trim(trimmed.substr(7));
            }
        }
        return true;
    });
    if (!read_ok) {
        return false;
    }
    const bool hard_wrapped = nonempty >= 20 && wrapped * 10 >= nonempty * 6;

    // Second pass: paragraphs.
    TextWriter writer{out};
    std::string paragraph;
    std::string clean;
    int blank_lines = 0;
    const auto flush = [&]() {
        if (paragraph.empty()) {
            return;
        }
        if (is_heading_line(paragraph)) {
            writer.page_break();
            chapters.push_back({paragraph, writer.written, 0});
            writer.paragraph(Kind::Heading, paragraph);
        } else {
            writer.paragraph(Kind::Body, paragraph);
        }
        paragraph.clear();
    };
    bool first = true;
    const bool write_ok = for_each_line(in, buffer, [&](std::string_view line) {
        if (first) {
            first = false;
            if (line.substr(0, 3) == "\xEF\xBB\xBF") {
                line.remove_prefix(3);
            }
        }
        clean.clear();
        for (char ch : line) {
            const auto c = static_cast<unsigned char>(ch);
            if (c < 0x20 || c == 0x7F) {
                clean.push_back(' ');
            } else if (c >= 0x80 && !utf8) {
                append_utf8(clean, c < 0xA0 ? kCp1252High[c - 0x80] : c);
            } else {
                clean.push_back(ch);
            }
        }
        const std::string_view trimmed = trim(clean);
        if (trimmed.empty()) {
            flush();
            if (++blank_lines == 2) {
                writer.blank();
            }
            return !writer.failed;
        }
        blank_lines = 0;
        if (!hard_wrapped || is_heading_line(trimmed)) {
            flush();
            paragraph = trimmed;
            flush();
        } else {
            if (!paragraph.empty()) {
                paragraph.push_back(' ');
            }
            paragraph.append(trimmed);
        }
        return !writer.failed;
    });
    flush();
    return write_ok && !writer.failed;
}

}  // namespace pip::books
