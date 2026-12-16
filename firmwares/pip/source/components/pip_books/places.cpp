#include "pip/books/places.h"

#include <algorithm>

#include "cJSON.h"

namespace pip::books {
namespace {

constexpr int kVersion = 1;
constexpr size_t kIdLength = 16;

bool valid_id(std::string_view id)
{
    return id.size() == kIdLength &&
           std::all_of(id.begin(), id.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

}  // namespace

const Place *find_place(const ReaderState &state, std::string_view id)
{
    for (const Place &place : state.places) {
        if (place.id == id) {
            return &place;
        }
    }
    return nullptr;
}

void remember(ReaderState &state, std::string_view id, uint32_t offset, uint32_t text_size)
{
    if (!valid_id(id)) {
        return;
    }
    auto it = std::find_if(state.places.begin(), state.places.end(), [&](const Place &p) { return p.id == id; });
    if (it == state.places.end()) {
        if (state.places.size() >= ReaderState::kMaxPlaces) {
            const auto oldest = std::min_element(state.places.begin(), state.places.end(),
                                                 [](const Place &a, const Place &b) { return a.opened < b.opened; });
            state.places.erase(oldest);
        }
        state.places.push_back(Place{std::string(id), 0, 0, 0, {}});
        it = state.places.end() - 1;
    }
    it->offset = text_size > 0 ? std::min(offset, text_size - 1) : 0;
    it->text_size = text_size;
    it->opened = ++state.clock;
    state.last = std::string(id);
}

int percent_read(const ReaderState &state, std::string_view id)
{
    const Place *place = find_place(state, id);
    if (place == nullptr) {
        return -1;
    }
    if (place->text_size <= 1) {
        return 0;
    }
    return static_cast<int>(static_cast<uint64_t>(place->offset) * 100 / (place->text_size - 1));
}

namespace {

size_t all_marks(const ReaderState &state)
{
    size_t count = 0;
    for (const Place &place : state.places) {
        count += place.marks.size();
    }
    return count;
}

// The most bookmarks a place may hold, given those in the other books.
size_t most_marks(const ReaderState &state, const Place &place)
{
    const size_t others = all_marks(state) - place.marks.size();
    return std::min(ReaderState::kMaxMarks, ReaderState::kMaxAllMarks - std::min(others, ReaderState::kMaxAllMarks));
}

// Sorted, without duplicates or offsets past the text, at most `most`.
void tidy(std::vector<uint32_t> &marks, uint32_t text_size, size_t most)
{
    std::sort(marks.begin(), marks.end());
    marks.erase(std::unique(marks.begin(), marks.end()), marks.end());
    marks.erase(std::lower_bound(marks.begin(), marks.end(), text_size), marks.end());
    if (marks.size() > most) {
        marks.resize(most);
    }
}

}  // namespace

std::vector<uint32_t> marks_of(const ReaderState &state, std::string_view id)
{
    const Place *place = find_place(state, id);
    return place != nullptr ? place->marks : std::vector<uint32_t>{};
}

size_t marks_room(const ReaderState &state, std::string_view id)
{
    const Place *place = find_place(state, id);
    if (place == nullptr) {
        return 0;
    }
    const size_t most = most_marks(state, *place);
    return most > place->marks.size() ? most - place->marks.size() : 0;
}

void set_marks(ReaderState &state, std::string_view id, std::vector<uint32_t> marks)
{
    auto it = std::find_if(state.places.begin(), state.places.end(), [&](const Place &p) { return p.id == id; });
    if (it == state.places.end()) {
        return;
    }
    tidy(marks, it->text_size, most_marks(state, *it));
    it->marks = std::move(marks);
}

std::string to_json(const ReaderState &state)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "v", kVersion);
    cJSON_AddNumberToObject(root, "seq", state.seq);
    cJSON_AddNumberToObject(root, "size", state.size);
    cJSON_AddBoolToObject(root, "clockwise", state.clockwise);
    cJSON_AddStringToObject(root, "last", state.last.c_str());
    cJSON_AddNumberToObject(root, "clock", state.clock);
    cJSON *places = cJSON_AddArrayToObject(root, "places");
    for (const Place &p : state.places) {
        cJSON *item = cJSON_CreateArray();
        cJSON_AddItemToArray(item, cJSON_CreateString(p.id.c_str()));
        cJSON_AddItemToArray(item, cJSON_CreateNumber(p.offset));
        cJSON_AddItemToArray(item, cJSON_CreateNumber(p.text_size));
        cJSON_AddItemToArray(item, cJSON_CreateNumber(p.opened));
        // Bookmarks, when there are any (older firmware reads the first four).
        if (!p.marks.empty()) {
            cJSON *marks = cJSON_CreateArray();
            for (const uint32_t mark : p.marks) {
                cJSON_AddItemToArray(marks, cJSON_CreateNumber(mark));
            }
            cJSON_AddItemToArray(item, marks);
        }
        cJSON_AddItemToArray(places, item);
    }
    char *printed = cJSON_PrintUnformatted(root);
    std::string out = printed != nullptr ? printed : "";
    cJSON_free(printed);
    cJSON_Delete(root);
    return out;
}

bool from_json(std::string_view json, ReaderState &state)
{
    cJSON *root = cJSON_ParseWithLength(json.data(), json.size());
    if (root == nullptr) {
        return false;
    }
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(root, "v");
    if (!cJSON_IsNumber(v) || v->valueint != kVersion) {
        cJSON_Delete(root);
        return false;
    }
    ReaderState out;
    const auto number = [&](const char *name, double fallback) {
        const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, name);
        return cJSON_IsNumber(item) ? item->valuedouble : fallback;
    };
    out.seq = static_cast<uint32_t>(number("seq", 0));
    out.size = static_cast<int>(number("size", 1));
    out.clock = static_cast<uint32_t>(number("clock", 0));
    const cJSON *clockwise = cJSON_GetObjectItemCaseSensitive(root, "clockwise");
    out.clockwise = !cJSON_IsBool(clockwise) || cJSON_IsTrue(clockwise);
    const cJSON *last = cJSON_GetObjectItemCaseSensitive(root, "last");
    if (cJSON_IsString(last) && valid_id(last->valuestring)) {
        out.last = last->valuestring;
    }
    const cJSON *item = nullptr;
    size_t marks_left = ReaderState::kMaxAllMarks;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, "places"))
    {
        const cJSON *id = cJSON_GetArrayItem(item, 0);
        const cJSON *offset = cJSON_GetArrayItem(item, 1);
        const cJSON *size = cJSON_GetArrayItem(item, 2);
        const cJSON *opened = cJSON_GetArrayItem(item, 3);
        if (cJSON_IsString(id) && valid_id(id->valuestring) && cJSON_IsNumber(offset) && cJSON_IsNumber(size) &&
            out.places.size() < ReaderState::kMaxPlaces) {
            Place place{id->valuestring, static_cast<uint32_t>(offset->valuedouble),
                        static_cast<uint32_t>(size->valuedouble),
                        cJSON_IsNumber(opened) ? static_cast<uint32_t>(opened->valuedouble) : 0, {}};
            const cJSON *mark = nullptr;
            cJSON_ArrayForEach(mark, cJSON_GetArrayItem(item, 4))
            {
                if (cJSON_IsNumber(mark) && mark->valuedouble >= 0 && place.marks.size() < ReaderState::kMaxMarks) {
                    place.marks.push_back(static_cast<uint32_t>(mark->valuedouble));
                }
            }
            tidy(place.marks, place.text_size, std::min(ReaderState::kMaxMarks, marks_left));
            marks_left -= place.marks.size();
            out.places.push_back(std::move(place));
        }
    }
    cJSON_Delete(root);
    state = std::move(out);
    return true;
}

int load_newest(const std::vector<std::string> &copies, ReaderState &out)
{
    int best = -1;
    ReaderState newest;
    for (size_t i = 0; i < copies.size(); ++i) {
        ReaderState candidate;
        if (!copies[i].empty() && from_json(copies[i], candidate) && (best < 0 || candidate.seq > newest.seq)) {
            best = static_cast<int>(i);
            newest = std::move(candidate);
        }
    }
    if (best >= 0) {
        out = std::move(newest);
    }
    return best;
}

}  // namespace pip::books
