#include "pip/notes/notes.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "cJSON.h"

namespace pip::notes {
namespace {

constexpr const char *kKindNames[] = {"list", "note"};

// Owns a cJSON tree.
struct Json {
    cJSON *node;
    explicit Json(cJSON *n) : node(n) {}
    ~Json() { cJSON_Delete(node); }
    Json(const Json &) = delete;
    Json &operator=(const Json &) = delete;
};

bool get_id(const cJSON *object, const char *name, uint32_t &out)
{
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(object, name);
    if (!cJSON_IsNumber(value) || value->valuedouble < 1 || value->valuedouble > 4294967295.0 ||
        value->valuedouble != std::floor(value->valuedouble)) {
        return false;
    }
    out = static_cast<uint32_t>(value->valuedouble);
    return true;
}

bool get_string(const cJSON *object, const char *name, std::string &out)
{
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(object, name);
    if (!cJSON_IsString(value) || value->valuestring == nullptr) {
        return false;
    }
    out = value->valuestring;
    return true;
}

size_t total_items(const Book &book)
{
    size_t total = 0;
    for (const Entry &entry : book.entries) {
        total += entry.items.size();
    }
    return total;
}

Entry *find_mutable(Book &book, uint32_t id)
{
    for (Entry &entry : book.entries) {
        if (entry.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

const char *default_title(Kind kind)
{
    return kind == Kind::List ? "New list" : "New note";
}

// Length of the UTF-8 sequence starting at p (1-4), or 0 when it isn't valid.
size_t utf8_length(const unsigned char *p, size_t left)
{
    const unsigned char c = p[0];
    size_t length = 0;
    uint32_t code = 0;
    if (c < 0x80) {
        return 1;
    } else if ((c & 0xE0) == 0xC0) {
        length = 2;
        code = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
        length = 3;
        code = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
        length = 4;
        code = c & 0x07;
    } else {
        return 0;
    }
    if (length > left) {
        return 0;
    }
    for (size_t i = 1; i < length; ++i) {
        if ((p[i] & 0xC0) != 0x80) {
            return 0;
        }
        code = code << 6 | (p[i] & 0x3F);
    }
    // Overlong forms, surrogates and values past Unicode are invalid.
    static constexpr uint32_t kMin[] = {0, 0, 0x80, 0x800, 0x10000};
    if (code < kMin[length] || (code >= 0xD800 && code <= 0xDFFF) || code > 0x10FFFF) {
        return 0;
    }
    // C1 control characters (U+0080-U+009F) count as invalid here too.
    if (code >= 0x80 && code <= 0x9F) {
        return 0;
    }
    return length;
}

}  // namespace

std::string clean(const std::string &text, size_t max_bytes, bool multiline)
{
    std::string out;
    out.reserve(std::min(text.size(), max_bytes));
    const auto *p = reinterpret_cast<const unsigned char *>(text.data());
    const size_t size = text.size();
    for (size_t at = 0; at < size;) {
        const unsigned char c = p[at];
        if (c == '\n' || c == '\t') {
            out += multiline && c == '\n' ? '\n' : ' ';
            ++at;
            continue;
        }
        if (c < 0x20 || c == 0x7F) {
            ++at;  // other control characters (and \r) are dropped
            continue;
        }
        const size_t length = utf8_length(p + at, size - at);
        if (length == 0) {
            out += '?';
            ++at;
            continue;
        }
        out.append(text, at, length);
        at += length;
    }
    // Trim spaces and newlines at both ends.
    const size_t first = out.find_first_not_of(" \n");
    if (first == std::string::npos) {
        return {};
    }
    out = out.substr(first, out.find_last_not_of(" \n") - first + 1);
    if (out.size() > max_bytes) {
        size_t cut = max_bytes;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) {
            --cut;  // back to the start of a character
        }
        out.resize(cut);
        out.erase(out.find_last_not_of(" \n") + 1);
    }
    return out;
}

const Entry *find(const Book &book, uint32_t id)
{
    for (const Entry &entry : book.entries) {
        if (entry.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

size_t open_items(const Entry &entry)
{
    return static_cast<size_t>(
        std::count_if(entry.items.begin(), entry.items.end(), [](const Item &item) { return !item.done; }));
}

std::string to_json(const Book &book)
{
    Json root(cJSON_CreateObject());
    cJSON_AddNumberToObject(root.node, "v", kVersion);
    cJSON_AddNumberToObject(root.node, "seq", book.seq);
    cJSON_AddNumberToObject(root.node, "next_id", book.next_id);
    cJSON *entries = cJSON_AddArrayToObject(root.node, "entries");
    for (const Entry &entry : book.entries) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "id", entry.id);
        cJSON_AddStringToObject(e, "kind", kKindNames[static_cast<int>(entry.kind)]);
        cJSON_AddStringToObject(e, "title", entry.title.c_str());
        cJSON_AddNumberToObject(e, "updated", static_cast<double>(entry.updated_at));
        if (entry.kind == Kind::Note) {
            cJSON_AddStringToObject(e, "body", entry.body.c_str());
        } else {
            cJSON *items = cJSON_AddArrayToObject(e, "items");
            for (const Item &item : entry.items) {
                cJSON *i = cJSON_CreateObject();
                cJSON_AddNumberToObject(i, "id", item.id);
                cJSON_AddStringToObject(i, "text", item.text.c_str());
                cJSON_AddBoolToObject(i, "done", item.done);
                cJSON_AddItemToArray(items, i);
            }
        }
        cJSON_AddItemToArray(entries, e);
    }
    char *text = cJSON_PrintUnformatted(root.node);
    std::string out = text != nullptr ? text : "";
    cJSON_free(text);
    return out;
}

bool from_json(const std::string &json, Book &book)
{
    Json root(cJSON_ParseWithLength(json.data(), json.size()));
    if (!cJSON_IsObject(root.node)) {
        return false;
    }
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(root.node, "v");
    const cJSON *seq = cJSON_GetObjectItemCaseSensitive(root.node, "seq");
    const cJSON *entries = cJSON_GetObjectItemCaseSensitive(root.node, "entries");
    if (!cJSON_IsNumber(version) || version->valuedouble != kVersion || !cJSON_IsNumber(seq) ||
        seq->valuedouble < 0 || seq->valuedouble > 4294967295.0 || !cJSON_IsArray(entries)) {
        return false;
    }
    Book parsed;
    parsed.seq = static_cast<uint32_t>(seq->valuedouble);
    uint32_t next_id = 1;
    get_id(root.node, "next_id", next_id);
    uint32_t max_id = 0;
    std::vector<uint32_t> seen;
    auto fresh = [&](uint32_t id) {
        if (std::find(seen.begin(), seen.end(), id) != seen.end()) {
            return false;
        }
        seen.push_back(id);
        max_id = std::max(max_id, id);
        return true;
    };
    size_t total = 0;
    const cJSON *e = nullptr;
    cJSON_ArrayForEach(e, entries)
    {
        if (parsed.entries.size() >= kMaxEntries) {
            break;
        }
        Entry entry;
        std::string kind;
        if (!cJSON_IsObject(e) || !get_id(e, "id", entry.id) || !get_string(e, "kind", kind) ||
            !fresh(entry.id)) {
            continue;
        }
        if (kind == "list") {
            entry.kind = Kind::List;
        } else if (kind == "note") {
            entry.kind = Kind::Note;
        } else {
            continue;
        }
        std::string title;
        get_string(e, "title", title);
        entry.title = clean(title, kMaxTitleBytes, false);
        if (entry.title.empty()) {
            entry.title = default_title(entry.kind);
        }
        const cJSON *updated = cJSON_GetObjectItemCaseSensitive(e, "updated");
        if (cJSON_IsNumber(updated) && updated->valuedouble > 0 && updated->valuedouble < 1e12) {
            entry.updated_at = static_cast<int64_t>(updated->valuedouble);
        }
        if (entry.kind == Kind::Note) {
            std::string body;
            get_string(e, "body", body);
            entry.body = clean(body, kMaxBodyBytes, true);
        } else {
            const cJSON *items = cJSON_GetObjectItemCaseSensitive(e, "items");
            const cJSON *i = nullptr;
            cJSON_ArrayForEach(i, items)
            {
                if (entry.items.size() >= kMaxItems || total >= kMaxTotalItems) {
                    break;
                }
                Item item;
                std::string text;
                if (!cJSON_IsObject(i) || !get_id(i, "id", item.id) || !get_string(i, "text", text) ||
                    !fresh(item.id)) {
                    continue;
                }
                item.text = clean(text, kMaxItemBytes, false);
                if (item.text.empty()) {
                    continue;
                }
                item.done = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(i, "done"));
                entry.items.push_back(std::move(item));
                ++total;
            }
        }
        parsed.entries.push_back(std::move(entry));
    }
    // Ids are never reused; 0 means they ran out, and nothing more can be added.
    parsed.next_id = max_id == UINT32_MAX ? 0 : std::max(next_id, max_id + 1);
    book = std::move(parsed);
    return true;
}

int load_newest(const std::vector<std::string> &copies, Book &book)
{
    int best = -1;
    Book best_book;
    for (size_t i = 0; i < copies.size(); ++i) {
        Book candidate;
        if (from_json(copies[i], candidate) && (best < 0 || candidate.seq > best_book.seq)) {
            best = static_cast<int>(i);
            best_book = std::move(candidate);
        }
    }
    if (best >= 0) {
        book = std::move(best_book);
    }
    return best;
}

bool parse_edit(const std::string &json, Edit &edit)
{
    Json root(cJSON_ParseWithLength(json.data(), json.size()));
    std::string op;
    if (!cJSON_IsObject(root.node) || !get_string(root.node, "op", op)) {
        return false;
    }
    static constexpr struct {
        const char *name;
        Op op;
        bool needs_entry;
        bool needs_item;
    } kOps[] = {
        {"add_list", Op::AddList, false, false},       {"add_note", Op::AddNote, false, false},
        {"rename", Op::Rename, true, false},           {"set_body", Op::SetBody, true, false},
        {"add_items", Op::AddItems, true, false},      {"set_item", Op::SetItem, true, true},
        {"remove_item", Op::RemoveItem, true, true},   {"remove_entry", Op::RemoveEntry, true, false},
        {"clear_done", Op::ClearDone, true, false},
    };
    Edit parsed;
    bool known = false;
    for (const auto &candidate : kOps) {
        if (op != candidate.name) {
            continue;
        }
        known = true;
        parsed.op = candidate.op;
        if ((candidate.needs_entry && !get_id(root.node, "entry", parsed.entry)) ||
            (candidate.needs_item && !get_id(root.node, "item", parsed.item))) {
            return false;
        }
    }
    if (!known) {
        return false;
    }
    get_string(root.node, "title", parsed.title);
    parsed.has_text = get_string(root.node, "text", parsed.text);
    const cJSON *done = cJSON_GetObjectItemCaseSensitive(root.node, "done");
    if (cJSON_IsBool(done)) {
        parsed.done = cJSON_IsTrue(done) ? 1 : 0;
    } else if (done != nullptr) {
        return false;
    }
    if (parsed.op == Op::SetItem && !parsed.has_text && parsed.done < 0) {
        return false;  // nothing to change
    }
    if ((parsed.op == Op::SetBody || parsed.op == Op::AddItems) && !parsed.has_text) {
        return false;
    }
    edit = std::move(parsed);
    return true;
}

bool apply(Book &book, const Edit &edit, int64_t now, uint32_t *created)
{
    Entry *entry = nullptr;
    if (edit.op != Op::AddList && edit.op != Op::AddNote) {
        entry = find_mutable(book, edit.entry);
        if (entry == nullptr) {
            return false;
        }
    }
    auto find_item = [&](uint32_t id) -> Item * {
        for (Item &item : entry->items) {
            if (item.id == id) {
                return &item;
            }
        }
        return nullptr;
    };
    switch (edit.op) {
    case Op::AddList:
    case Op::AddNote: {
        if (book.entries.size() >= kMaxEntries || book.next_id == 0) {
            return false;
        }
        Entry added;
        added.id = book.next_id++;
        added.kind = edit.op == Op::AddList ? Kind::List : Kind::Note;
        added.title = clean(edit.title, kMaxTitleBytes, false);
        if (added.title.empty()) {
            added.title = default_title(added.kind);
        }
        if (added.kind == Kind::Note) {
            added.body = clean(edit.text, kMaxBodyBytes, true);
        }
        added.updated_at = now;
        if (created != nullptr) {
            *created = added.id;
        }
        book.entries.push_back(std::move(added));
        break;
    }
    case Op::Rename: {
        std::string title = clean(edit.title, kMaxTitleBytes, false);
        if (title.empty()) {
            return false;
        }
        entry->title = std::move(title);
        break;
    }
    case Op::SetBody:
        if (entry->kind != Kind::Note) {
            return false;
        }
        entry->body = clean(edit.text, kMaxBodyBytes, true);
        break;
    case Op::AddItems: {
        if (entry->kind != Kind::List) {
            return false;
        }
        size_t added = 0;
        size_t start = 0;
        size_t total = total_items(book);
        const std::string &text = edit.text;
        while (start <= text.size() && entry->items.size() < kMaxItems && total < kMaxTotalItems) {
            size_t end = text.find('\n', start);
            if (end == std::string::npos) {
                end = text.size();
            }
            std::string line = clean(text.substr(start, end - start), kMaxItemBytes, false);
            if (!line.empty() && book.next_id != 0) {
                entry->items.push_back({book.next_id++, std::move(line), false});
                ++added;
                ++total;
            }
            start = end + 1;
        }
        if (added == 0) {
            return false;
        }
        break;
    }
    case Op::SetItem: {
        Item *item = find_item(edit.item);
        if (item == nullptr) {
            return false;
        }
        if (edit.has_text) {
            std::string text = clean(edit.text, kMaxItemBytes, false);
            if (text.empty()) {
                return false;
            }
            item->text = std::move(text);
        }
        if (edit.done >= 0) {
            item->done = edit.done != 0;
        }
        break;
    }
    case Op::RemoveItem: {
        const auto before = entry->items.size();
        entry->items.erase(std::remove_if(entry->items.begin(), entry->items.end(),
                                          [&](const Item &item) { return item.id == edit.item; }),
                           entry->items.end());
        if (entry->items.size() == before) {
            return false;
        }
        break;
    }
    case Op::RemoveEntry:
        book.entries.erase(std::remove_if(book.entries.begin(), book.entries.end(),
                                          [&](const Entry &e) { return e.id == edit.entry; }),
                           book.entries.end());
        entry = nullptr;
        break;
    case Op::ClearDone: {
        const auto before = entry->items.size();
        entry->items.erase(
            std::remove_if(entry->items.begin(), entry->items.end(), [](const Item &item) { return item.done; }),
            entry->items.end());
        if (entry->items.size() == before) {
            return false;
        }
        break;
    }
    }
    if (entry != nullptr) {
        entry->updated_at = now;
    }
    ++book.seq;
    return true;
}

}  // namespace pip::notes
