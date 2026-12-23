#include "pip/ui/hit.h"

namespace pip::ui {

void HitList::add(int id, const gfx::Rect &rect)
{
    if (count_ < static_cast<int>(items_.size())) {
        items_[count_++] = {id, rect};
    }
}

int HitList::find(int x, int y) const
{
    for (int i = 0; i < count_; ++i) {
        if (items_[i].rect.contains(x, y)) {
            return items_[i].id;
        }
    }
    return -1;
}

int HitList::index_of(int id) const
{
    for (int i = 0; i < count_; ++i) {
        if (items_[i].id == id) {
            return i;
        }
    }
    return -1;
}

}  // namespace pip::ui
