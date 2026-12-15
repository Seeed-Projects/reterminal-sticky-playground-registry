#include "pip/books/epub.h"

#include <utility>

#include "pip/books/xml.h"

namespace pip::books {
namespace {

constexpr uint32_t kMaxContainer = 64 * 1024;
constexpr uint32_t kMaxPackage = 1024 * 1024;
constexpr uint32_t kMaxToc = 2 * 1024 * 1024;
constexpr size_t kMaxTocEntries = 2000;
constexpr size_t kMaxLabel = 160;

EpubError from_zip(Zip::Error error)
{
    switch (error) {
    case Zip::Error::None:
        return EpubError::None;
    case Zip::Error::NotZip:
        return EpubError::NotZip;
    case Zip::Error::TooBig:
        return EpubError::TooBig;
    case Zip::Error::ReadError:
        return EpubError::ReadError;
    case Zip::Error::NoMemory:
        return EpubError::NoMemory;
    case Zip::Error::Damaged:
    case Zip::Error::Unsupported:
    case Zip::Error::Stopped:
        break;
    }
    return EpubError::Damaged;
}

bool has_word(std::string_view list, std::string_view word)
{
    size_t at = 0;
    while (at < list.size()) {
        while (at < list.size() && list[at] == ' ') {
            ++at;
        }
        size_t end = at;
        while (end < list.size() && list[end] != ' ') {
            ++end;
        }
        if (list.substr(at, end - at) == word) {
            return true;
        }
        at = end;
    }
    return false;
}

void parse(std::string_view text, XmlHandler &handler)
{
    XmlParser parser(handler);
    parser.feed(text.data(), text.size());
    parser.finish();
}

struct ContainerHandler : XmlHandler {
    std::string package;
    void start(std::string_view name, const std::vector<XmlAttribute> &attributes, bool) override
    {
        if (name == "rootfile" && package.empty()) {
            const std::string *type = XmlParser::attribute(attributes, "media-type");
            const std::string *path = XmlParser::attribute(attributes, "full-path");
            if (path != nullptr && (type == nullptr || *type == "application/oebps-package+xml")) {
                package = *path;
            }
        }
    }
    void end(std::string_view) override {}
    void text(std::string_view) override {}
};

struct ManifestItem {
    std::string id;
    std::string href;
    std::string type;
    std::string properties;
};

struct PackageHandler : XmlHandler {
    bool in_metadata = false;
    std::string *capture = nullptr;
    std::string title;
    std::string author;
    std::string language;
    std::string cover_id;
    std::string ncx_id;
    std::vector<ManifestItem> manifest;
    std::vector<std::string> spine_ids;

    void start(std::string_view name, const std::vector<XmlAttribute> &attributes, bool empty) override
    {
        if (name == "metadata") {
            in_metadata = true;
        } else if (in_metadata && !empty) {
            if (name == "title" && title.empty()) {
                capture = &title;
            } else if (name == "creator" && author.empty()) {
                capture = &author;
            } else if (name == "language" && language.empty()) {
                capture = &language;
            }
        }
        if (in_metadata && name == "meta") {
            const std::string *meta_name = XmlParser::attribute(attributes, "name");
            const std::string *content = XmlParser::attribute(attributes, "content");
            if (meta_name != nullptr && content != nullptr && *meta_name == "cover") {
                cover_id = *content;
            }
        } else if (name == "item") {
            ManifestItem item;
            if (const std::string *v = XmlParser::attribute(attributes, "id")) {
                item.id = *v;
            }
            if (const std::string *v = XmlParser::attribute(attributes, "href")) {
                item.href = *v;
            }
            if (const std::string *v = XmlParser::attribute(attributes, "media-type")) {
                item.type = *v;
            }
            if (const std::string *v = XmlParser::attribute(attributes, "properties")) {
                item.properties = *v;
            }
            manifest.push_back(std::move(item));
        } else if (name == "spine") {
            if (const std::string *toc = XmlParser::attribute(attributes, "toc")) {
                ncx_id = *toc;
            }
        } else if (name == "itemref") {
            const std::string *idref = XmlParser::attribute(attributes, "idref");
            const std::string *linear = XmlParser::attribute(attributes, "linear");
            if (idref != nullptr && (linear == nullptr || *linear != "no")) {
                spine_ids.push_back(*idref);
            }
        }
    }
    void end(std::string_view name) override
    {
        if (name == "metadata") {
            in_metadata = false;
        }
        capture = nullptr;
    }
    void text(std::string_view text) override
    {
        if (capture != nullptr && capture->size() < 1024) {
            capture->append(text);
        }
    }
    const ManifestItem *item(std::string_view id) const
    {
        for (const ManifestItem &item : manifest) {
            if (item.id == id) {
                return &item;
            }
        }
        return nullptr;
    }
};

// EPUB 3: <nav epub:type="toc"> with nested <ol><li><a href>.
struct NavHandler : XmlHandler {
    std::string_view base;
    std::vector<TocEntry> &toc;
    int nav_depth = 0;  // inside the toc nav, counting nested navs
    int list_depth = 0;
    bool in_link = false;
    std::string href;
    std::string label;

    NavHandler(std::string_view base_dir, std::vector<TocEntry> &out) : base(base_dir), toc(out) {}

    void start(std::string_view name, const std::vector<XmlAttribute> &attributes, bool empty) override
    {
        if (name == "nav") {
            if (nav_depth > 0) {
                ++nav_depth;
            } else if (const std::string *type = XmlParser::attribute(attributes, "epub:type");
                       type != nullptr && has_word(*type, "toc") && !empty) {
                nav_depth = 1;
            }
            return;
        }
        if (nav_depth == 0) {
            return;
        }
        if (name == "ol" && !empty) {
            ++list_depth;
        } else if (name == "a" && !empty) {
            const std::string *link = XmlParser::attribute(attributes, "href");
            in_link = link != nullptr;
            href = link != nullptr ? *link : std::string();
            label.clear();
        }
    }
    void end(std::string_view name) override
    {
        if (nav_depth == 0) {
            return;
        }
        if (name == "nav") {
            --nav_depth;
        } else if (name == "ol") {
            --list_depth;
        } else if (name == "a" && in_link) {
            in_link = false;
            if (toc.size() < kMaxTocEntries) {
                TocEntry entry;
                entry.label = tidy_label(label);
                entry.path = resolve_href(base, href, &entry.fragment);
                entry.depth = static_cast<uint8_t>(list_depth > 0 ? list_depth - 1 : 0);
                if (!entry.label.empty() && !entry.path.empty()) {
                    toc.push_back(std::move(entry));
                }
            }
        }
    }
    void text(std::string_view text) override
    {
        if (in_link && label.size() < 4 * kMaxLabel) {
            label.append(text);
        }
    }
};

// EPUB 2: nested <navPoint> with <navLabel><text> and <content src>.
struct NcxHandler : XmlHandler {
    std::string_view base;
    std::vector<TocEntry> &toc;
    int depth = 0;
    bool in_label = false;
    bool in_text = false;
    std::string label;

    NcxHandler(std::string_view base_dir, std::vector<TocEntry> &out) : base(base_dir), toc(out) {}

    void start(std::string_view name, const std::vector<XmlAttribute> &attributes, bool empty) override
    {
        if (name == "navpoint" && !empty) {
            ++depth;
            label.clear();
        } else if (name == "navlabel" && depth > 0) {
            in_label = !empty;
        } else if (name == "text" && in_label) {
            in_text = !empty;
        } else if (name == "content" && depth > 0 && toc.size() < kMaxTocEntries) {
            if (const std::string *src = XmlParser::attribute(attributes, "src")) {
                TocEntry entry;
                entry.label = tidy_label(label);
                entry.path = resolve_href(base, *src, &entry.fragment);
                entry.depth = static_cast<uint8_t>(depth - 1);
                if (!entry.label.empty() && !entry.path.empty()) {
                    toc.push_back(std::move(entry));
                }
            }
        }
    }
    void end(std::string_view name) override
    {
        if (name == "navpoint" && depth > 0) {
            --depth;
        } else if (name == "navlabel") {
            in_label = false;
        } else if (name == "text") {
            in_text = false;
        }
    }
    void text(std::string_view text) override
    {
        if (in_text && label.size() < 4 * kMaxLabel) {
            label.append(text);
        }
    }
};

// META-INF/encryption.xml: which files are encrypted.
struct EncryptionHandler : XmlHandler {
    std::vector<std::string> uris;
    void start(std::string_view name, const std::vector<XmlAttribute> &attributes, bool) override
    {
        if (name == "cipherreference") {
            if (const std::string *uri = XmlParser::attribute(attributes, "uri")) {
                uris.push_back(resolve_href("", *uri));
            }
        }
    }
    void end(std::string_view) override {}
    void text(std::string_view) override {}
};

int hex_value(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

}  // namespace

const char *epub_error_name(EpubError error)
{
    switch (error) {
    case EpubError::None:
        return "ok";
    case EpubError::NotZip:
        return "not a zip";
    case EpubError::Damaged:
        return "damaged";
    case EpubError::NoPackage:
        return "no package";
    case EpubError::NoText:
        return "no text";
    case EpubError::Locked:
        return "locked";
    case EpubError::TooBig:
        return "too big";
    case EpubError::NoMemory:
        return "no memory";
    case EpubError::ReadError:
        return "read error";
    }
    return "?";
}

std::string_view directory_of(std::string_view path)
{
    const size_t slash = path.rfind('/');
    return slash == std::string_view::npos ? std::string_view() : path.substr(0, slash + 1);
}

std::string tidy_label(std::string_view text)
{
    std::string out;
    bool space = false;
    for (char c : text) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            space = !out.empty();
            continue;
        }
        if (space) {
            out.push_back(' ');
            space = false;
        }
        out.push_back(c);
    }
    if (out.size() > kMaxLabel) {
        size_t cut = kMaxLabel;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) {
            --cut;  // don't split a character
        }
        out.resize(cut);
        out += "\xE2\x80\xA6";  // …
    }
    return out;
}

std::string resolve_href(std::string_view base_dir, std::string_view href, std::string *fragment)
{
    const size_t hash = href.find('#');
    if (fragment != nullptr) {
        fragment->clear();
        if (hash != std::string_view::npos) {
            fragment->assign(href.substr(hash + 1));
        }
    }
    href = href.substr(0, hash);
    if (const size_t query = href.find('?'); query != std::string_view::npos) {
        href = href.substr(0, query);
    }
    std::string decoded;
    for (size_t i = 0; i < href.size(); ++i) {
        if (href[i] == '%' && i + 2 < href.size() && hex_value(href[i + 1]) >= 0 && hex_value(href[i + 2]) >= 0) {
            decoded.push_back(static_cast<char>(hex_value(href[i + 1]) * 16 + hex_value(href[i + 2])));
            i += 2;
        } else {
            decoded.push_back(href[i]);
        }
    }
    if (decoded.empty()) {
        return decoded;  // a link within the same document
    }
    std::string joined = decoded[0] == '/' ? decoded.substr(1) : std::string(base_dir) + decoded;
    // Resolve the "." and ".." segments.
    std::vector<std::string_view> parts;
    std::string_view rest = joined;
    while (!rest.empty()) {
        const size_t slash = rest.find('/');
        const std::string_view part = rest.substr(0, slash);
        rest = slash == std::string_view::npos ? std::string_view() : rest.substr(slash + 1);
        if (part.empty() || part == ".") {
            continue;
        }
        if (part == "..") {
            if (!parts.empty()) {
                parts.pop_back();
            }
            continue;
        }
        parts.push_back(part);
    }
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out.push_back('/');
        }
        out.append(parts[i]);
    }
    return out;
}

EpubError read_epub(const Zip &zip, Inflater &inflater, EpubInfo &info, bool with_toc)
{
    info = EpubInfo{};
    std::string text;
    Zip::Error error = zip.read("META-INF/container.xml", inflater, text, kMaxContainer);
    if (error != Zip::Error::None) {
        return zip.find("META-INF/container.xml") == nullptr ? EpubError::NoPackage : from_zip(error);
    }
    ContainerHandler container;
    parse(text, container);
    if (container.package.empty()) {
        return EpubError::NoPackage;
    }
    const std::string package_path = resolve_href("", container.package);
    error = zip.read(package_path, inflater, text, kMaxPackage);
    if (error != Zip::Error::None) {
        return zip.find(package_path) == nullptr ? EpubError::NoPackage : from_zip(error);
    }
    PackageHandler package;
    parse(text, package);
    text = std::string();
    const std::string_view base = directory_of(package_path);
    info.title = tidy_label(package.title);
    info.author = tidy_label(package.author);
    info.language = tidy_label(package.language);

    std::string nav_path;
    std::string ncx_path;
    for (const ManifestItem &item : package.manifest) {
        if (has_word(item.properties, "cover-image") && info.cover.empty()) {
            info.cover = resolve_href(base, item.href);
        }
        if (has_word(item.properties, "nav") && nav_path.empty()) {
            nav_path = resolve_href(base, item.href);
        }
        if (item.type == "application/x-dtbncx+xml" && ncx_path.empty()) {
            ncx_path = resolve_href(base, item.href);
        }
    }
    if (info.cover.empty() && !package.cover_id.empty()) {
        if (const ManifestItem *item = package.item(package.cover_id)) {
            info.cover = resolve_href(base, item->href);
        }
    }
    if (!package.ncx_id.empty()) {
        if (const ManifestItem *item = package.item(package.ncx_id)) {
            ncx_path = resolve_href(base, item->href);
        }
    }
    for (const std::string &id : package.spine_ids) {
        const ManifestItem *item = package.item(id);
        if (item == nullptr || item->href.empty()) {
            continue;
        }
        // Text only: images or fonts in the spine have nothing to read.
        if (!item->type.empty() && item->type != "application/xhtml+xml" && item->type != "text/html" &&
            item->type != "application/x-dtbook+xml") {
            continue;
        }
        std::string path = resolve_href(base, item->href);
        if (zip.find(path) != nullptr) {
            info.spine.push_back(std::move(path));
        }
    }
    if (info.spine.empty()) {
        return EpubError::NoText;
    }

    if (zip.find("META-INF/encryption.xml") != nullptr &&
        zip.read("META-INF/encryption.xml", inflater, text, kMaxPackage) == Zip::Error::None) {
        EncryptionHandler encryption;
        parse(text, encryption);
        for (const std::string &uri : encryption.uris) {
            for (const std::string &document : info.spine) {
                if (uri == document) {
                    return EpubError::Locked;
                }
            }
        }
    }

    if (!with_toc) {
        return EpubError::None;
    }
    if (!nav_path.empty() && zip.read(nav_path, inflater, text, kMaxToc) == Zip::Error::None) {
        NavHandler nav(directory_of(nav_path), info.toc);
        parse(text, nav);
    }
    if (info.toc.empty() && !ncx_path.empty() && zip.read(ncx_path, inflater, text, kMaxToc) == Zip::Error::None) {
        NcxHandler ncx(directory_of(ncx_path), info.toc);
        parse(text, ncx);
    }
    return EpubError::None;
}

}  // namespace pip::books
