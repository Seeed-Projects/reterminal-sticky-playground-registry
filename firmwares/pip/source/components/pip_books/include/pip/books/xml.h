#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pip::books {

struct XmlAttribute {
    std::string name;   // lowercased, prefix kept ("epub:type")
    std::string value;  // references decoded
};

class XmlHandler {
public:
    virtual ~XmlHandler() = default;
    // `name` is lowercased with any namespace prefix dropped ("dc:title" is
    // "title"). `empty` is <name/>, which gets no end().
    virtual void start(std::string_view name, const std::vector<XmlAttribute> &attributes, bool empty) = 0;
    virtual void end(std::string_view name) = 0;
    // Text with references decoded and whitespace as found. One run of text
    // may come in several calls.
    virtual void text(std::string_view text) = 0;
};

// A forgiving streaming reader for the XML and XHTML inside books. Data comes
// in pieces of any size. It never fails: whatever it can't make sense of
// ("<" that starts no tag, a tag that never ends) is passed on as text.
// Comments, processing instructions and DOCTYPEs are skipped; CDATA is text.
// HTML's named references (&nbsp; &mdash; ...) are known, not just XML's five.
class XmlParser {
public:
    explicit XmlParser(XmlHandler &handler) : handler_(handler) {}
    void feed(const char *data, size_t len);
    void finish();

    static const std::string *attribute(const std::vector<XmlAttribute> &attributes, std::string_view name);

private:
    void process(bool final);
    void parse_tag(std::string_view body);
    void emit_text(std::string_view raw);

    XmlHandler &handler_;
    std::string pending_;
    std::string decoded_;
    std::vector<XmlAttribute> attributes_;
};

// Decodes &...; references into `out` (appending). An unknown name is kept as
// written.
void decode_references(std::string_view raw, std::string &out);
void append_utf8(std::string &out, uint32_t codepoint);

}  // namespace pip::books
