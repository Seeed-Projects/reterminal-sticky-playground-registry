#include "pip/books/xml.h"

#include <cstdlib>

namespace pip::books {
namespace {

constexpr size_t kMaxToken = 64 * 1024;  // a tag or comment longer than this is taken as text
constexpr size_t kMaxReference = 32;

struct Named {
    const char *name;
    uint16_t codepoint;
};

// XML's five, HTML 4's Latin-1, typographic and Greek references.
constexpr Named kNamed[] = {
    {"amp", 38}, {"lt", 60}, {"gt", 62}, {"quot", 34}, {"apos", 39},
    {"nbsp", 160}, {"iexcl", 161}, {"cent", 162}, {"pound", 163}, {"curren", 164}, {"yen", 165},
    {"brvbar", 166}, {"sect", 167}, {"uml", 168}, {"copy", 169}, {"ordf", 170}, {"laquo", 171},
    {"not", 172}, {"shy", 173}, {"reg", 174}, {"macr", 175}, {"deg", 176}, {"plusmn", 177},
    {"sup2", 178}, {"sup3", 179}, {"acute", 180}, {"micro", 181}, {"para", 182}, {"middot", 183},
    {"cedil", 184}, {"sup1", 185}, {"ordm", 186}, {"raquo", 187}, {"frac14", 188}, {"frac12", 189},
    {"frac34", 190}, {"iquest", 191}, {"Agrave", 192}, {"Aacute", 193}, {"Acirc", 194}, {"Atilde", 195},
    {"Auml", 196}, {"Aring", 197}, {"AElig", 198}, {"Ccedil", 199}, {"Egrave", 200}, {"Eacute", 201},
    {"Ecirc", 202}, {"Euml", 203}, {"Igrave", 204}, {"Iacute", 205}, {"Icirc", 206}, {"Iuml", 207},
    {"ETH", 208}, {"Ntilde", 209}, {"Ograve", 210}, {"Oacute", 211}, {"Ocirc", 212}, {"Otilde", 213},
    {"Ouml", 214}, {"times", 215}, {"Oslash", 216}, {"Ugrave", 217}, {"Uacute", 218}, {"Ucirc", 219},
    {"Uuml", 220}, {"Yacute", 221}, {"THORN", 222}, {"szlig", 223}, {"agrave", 224}, {"aacute", 225},
    {"acirc", 226}, {"atilde", 227}, {"auml", 228}, {"aring", 229}, {"aelig", 230}, {"ccedil", 231},
    {"egrave", 232}, {"eacute", 233}, {"ecirc", 234}, {"euml", 235}, {"igrave", 236}, {"iacute", 237},
    {"icirc", 238}, {"iuml", 239}, {"eth", 240}, {"ntilde", 241}, {"ograve", 242}, {"oacute", 243},
    {"ocirc", 244}, {"otilde", 245}, {"ouml", 246}, {"divide", 247}, {"oslash", 248}, {"ugrave", 249},
    {"uacute", 250}, {"ucirc", 251}, {"uuml", 252}, {"yacute", 253}, {"thorn", 254}, {"yuml", 255},
    {"OElig", 338}, {"oelig", 339}, {"Scaron", 352}, {"scaron", 353}, {"Yuml", 376}, {"fnof", 402},
    {"circ", 710}, {"tilde", 732}, {"ensp", 8194}, {"emsp", 8195}, {"thinsp", 8201}, {"zwnj", 8204},
    {"zwj", 8205}, {"lrm", 8206}, {"rlm", 8207}, {"ndash", 8211}, {"mdash", 8212}, {"lsquo", 8216},
    {"rsquo", 8217}, {"sbquo", 8218}, {"ldquo", 8220}, {"rdquo", 8221}, {"bdquo", 8222}, {"dagger", 8224},
    {"Dagger", 8225}, {"bull", 8226}, {"hellip", 8230}, {"permil", 8240}, {"prime", 8242}, {"Prime", 8243},
    {"lsaquo", 8249}, {"rsaquo", 8250}, {"oline", 8254}, {"frasl", 8260}, {"euro", 8364}, {"trade", 8482},
    {"larr", 8592}, {"uarr", 8593}, {"rarr", 8594}, {"darr", 8595}, {"harr", 8596}, {"minus", 8722},
    {"Alpha", 913}, {"Beta", 914}, {"Gamma", 915}, {"Delta", 916}, {"Epsilon", 917}, {"Zeta", 918},
    {"Eta", 919}, {"Theta", 920}, {"Iota", 921}, {"Kappa", 922}, {"Lambda", 923}, {"Mu", 924},
    {"Nu", 925}, {"Xi", 926}, {"Omicron", 927}, {"Pi", 928}, {"Rho", 929}, {"Sigma", 931},
    {"Tau", 932}, {"Upsilon", 933}, {"Phi", 934}, {"Chi", 935}, {"Psi", 936}, {"Omega", 937},
    {"alpha", 945}, {"beta", 946}, {"gamma", 947}, {"delta", 948}, {"epsilon", 949}, {"zeta", 950},
    {"eta", 951}, {"theta", 952}, {"iota", 953}, {"kappa", 954}, {"lambda", 955}, {"mu", 956},
    {"nu", 957}, {"xi", 958}, {"omicron", 959}, {"pi", 960}, {"rho", 961}, {"sigmaf", 962},
    {"sigma", 963}, {"tau", 964}, {"upsilon", 965}, {"phi", 966}, {"chi", 967}, {"psi", 968},
    {"omega", 969},
};

bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

bool is_name_start(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == ':' ||
           static_cast<unsigned char>(c) >= 0x80;
}

char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

void assign_lower(std::string &out, std::string_view in)
{
    out.resize(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        out[i] = lower(in[i]);
    }
}

std::string_view local_name(std::string_view name)
{
    const size_t colon = name.rfind(':');
    return colon == std::string_view::npos ? name : name.substr(colon + 1);
}

// The length of an incomplete UTF-8 sequence at the end of `s`, to hold back.
size_t partial_utf8_tail(std::string_view s)
{
    for (size_t back = 1; back <= 3 && back <= s.size(); ++back) {
        const auto c = static_cast<unsigned char>(s[s.size() - back]);
        if ((c & 0xC0) == 0x80) {
            continue;  // a continuation byte: keep looking for the lead
        }
        size_t need = 1;
        if ((c & 0xE0) == 0xC0) {
            need = 2;
        } else if ((c & 0xF0) == 0xE0) {
            need = 3;
        } else if ((c & 0xF8) == 0xF0) {
            need = 4;
        }
        return need > back ? back : 0;
    }
    return 0;
}

bool decode_one(std::string_view name, std::string &out)
{
    if (name.size() >= 2 && name[0] == '#') {
        uint32_t value = 0;
        const bool hex = name[1] == 'x' || name[1] == 'X';
        const std::string_view digits = name.substr(hex ? 2 : 1);
        if (digits.empty() || digits.size() > 8) {
            return false;
        }
        for (char c : digits) {
            uint32_t d;
            if (c >= '0' && c <= '9') {
                d = static_cast<uint32_t>(c - '0');
            } else if (hex && c >= 'a' && c <= 'f') {
                d = static_cast<uint32_t>(c - 'a' + 10);
            } else if (hex && c >= 'A' && c <= 'F') {
                d = static_cast<uint32_t>(c - 'A' + 10);
            } else {
                return false;
            }
            value = value * (hex ? 16 : 10) + d;
        }
        if (value == 0 || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) {
            value = 0xFFFD;
        }
        append_utf8(out, value);
        return true;
    }
    for (const Named &named : kNamed) {
        if (name == named.name) {
            append_utf8(out, named.codepoint);
            return true;
        }
    }
    return false;
}

}  // namespace

void append_utf8(std::string &out, uint32_t cp)
{
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

void decode_references(std::string_view raw, std::string &out)
{
    size_t at = 0;
    while (at < raw.size()) {
        const size_t amp = raw.find('&', at);
        if (amp == std::string_view::npos) {
            out.append(raw.substr(at));
            return;
        }
        out.append(raw.substr(at, amp - at));
        const size_t semi = raw.find(';', amp + 1);
        if (semi != std::string_view::npos && semi - amp - 1 <= kMaxReference &&
            decode_one(raw.substr(amp + 1, semi - amp - 1), out)) {
            at = semi + 1;
        } else {
            out.push_back('&');
            at = amp + 1;
        }
    }
}

const std::string *XmlParser::attribute(const std::vector<XmlAttribute> &attributes, std::string_view name)
{
    for (const XmlAttribute &a : attributes) {
        if (a.name == name) {
            return &a.value;
        }
    }
    return nullptr;
}

void XmlParser::feed(const char *data, size_t len)
{
    pending_.append(data, len);
    process(false);
}

void XmlParser::finish()
{
    process(true);
    pending_.clear();
}

void XmlParser::emit_text(std::string_view raw)
{
    if (raw.empty()) {
        return;
    }
    decoded_.clear();
    decode_references(raw, decoded_);
    handler_.text(decoded_);
}

void XmlParser::process(bool final)
{
    const std::string_view all = pending_;
    size_t at = 0;
    while (at < all.size()) {
        if (all[at] != '<') {
            const size_t lt = all.find('<', at);
            size_t stop = lt == std::string_view::npos ? all.size() : lt;
            if (lt == std::string_view::npos && !final) {
                // Hold back what may continue in the next piece: a reference or a character.
                const size_t amp = all.rfind('&');
                if (amp != std::string_view::npos && amp >= at && all.find(';', amp) == std::string_view::npos &&
                    stop - amp <= kMaxReference) {
                    stop = amp;
                } else {
                    stop -= partial_utf8_tail(all.substr(at, stop - at));
                }
            }
            emit_text(all.substr(at, stop - at));
            at = stop;
            if (lt == std::string_view::npos) {
                break;
            }
            continue;
        }
        const std::string_view rest = all.substr(at);
        // Wait for enough to tell what kind of markup this is ("<![CDATA[" is the longest).
        if (!final && (rest.size() < 2 || (rest[1] == '!' && rest.size() < 9))) {
            break;
        }
        std::string_view close;
        size_t skip = 0;
        bool cdata = false;
        bool tag = false;
        if (rest.substr(0, 4) == "<!--") {
            close = "-->";
            skip = 4;
        } else if (rest.substr(0, 9) == "<![CDATA[") {
            close = "]]>";
            skip = 9;
            cdata = true;
        } else if (rest.substr(0, 2) == "<?") {
            close = "?>";
            skip = 2;
        } else if (rest.substr(0, 2) == "<!") {
            close = ">";
            skip = 2;
        } else if (rest.size() >= 2 && (is_name_start(rest[1]) || rest[1] == '/')) {
            tag = true;
        } else {
            emit_text("<");  // not markup: "a < b"
            at += 1;
            continue;
        }
        size_t end = std::string_view::npos;
        if (tag) {
            char quote = 0;
            for (size_t i = 1; i < rest.size(); ++i) {
                const char c = rest[i];
                if (quote != 0) {
                    if (c == quote) {
                        quote = 0;
                    }
                } else if (c == '"' || c == '\'') {
                    quote = c;
                } else if (c == '>') {
                    end = i;
                    break;
                }
            }
        } else {
            const size_t found = rest.find(close, skip);
            if (found != std::string_view::npos) {
                end = found + close.size() - 1;
            }
        }
        if (end == std::string_view::npos) {
            if (!final && rest.size() <= kMaxToken) {
                break;  // wait for the rest
            }
            emit_text("<");
            at += 1;
            continue;
        }
        if (tag) {
            parse_tag(rest.substr(1, end - 1));
        } else if (cdata) {
            handler_.text(rest.substr(skip, end + 1 - close.size() - skip));
        }
        at += end + 1;
    }
    pending_.erase(0, at);
}

void XmlParser::parse_tag(std::string_view body)
{
    std::string name;
    if (!body.empty() && body[0] == '/') {
        size_t n = 1;
        while (n < body.size() && !is_space(body[n])) {
            ++n;
        }
        assign_lower(name, local_name(body.substr(1, n - 1)));
        handler_.end(name);
        return;
    }
    bool empty = false;
    if (!body.empty() && body.back() == '/') {
        empty = true;
        body.remove_suffix(1);
    }
    size_t at = 0;
    while (at < body.size() && !is_space(body[at])) {
        ++at;
    }
    assign_lower(name, local_name(body.substr(0, at)));
    attributes_.clear();
    while (at < body.size()) {
        while (at < body.size() && is_space(body[at])) {
            ++at;
        }
        const size_t name_start = at;
        while (at < body.size() && !is_space(body[at]) && body[at] != '=') {
            ++at;
        }
        if (at == name_start) {
            ++at;
            continue;
        }
        XmlAttribute attribute;
        assign_lower(attribute.name, body.substr(name_start, at - name_start));
        while (at < body.size() && is_space(body[at])) {
            ++at;
        }
        if (at < body.size() && body[at] == '=') {
            ++at;
            while (at < body.size() && is_space(body[at])) {
                ++at;
            }
            size_t value_start = at;
            size_t value_end;
            if (at < body.size() && (body[at] == '"' || body[at] == '\'')) {
                const char quote = body[at];
                value_start = at + 1;
                const size_t closing = body.find(quote, value_start);
                value_end = closing == std::string_view::npos ? body.size() : closing;
                at = value_end == body.size() ? value_end : value_end + 1;
            } else {
                while (at < body.size() && !is_space(body[at])) {
                    ++at;
                }
                value_end = at;
            }
            decode_references(body.substr(value_start, value_end - value_start), attribute.value);
        }
        attributes_.push_back(std::move(attribute));
    }
    handler_.start(name, attributes_, empty);
}

}  // namespace pip::books
