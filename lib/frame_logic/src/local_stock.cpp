#include "local_stock.h"
#include <algorithm>

namespace local_stock {

namespace {
bool contains(const std::vector<PhotoId>& photos, PhotoId photo) {
    return std::find(photos.begin(), photos.end(), photo) != photos.end();
}
}  // namespace

Plan plan(const std::vector<PhotoId>& existing, const std::vector<PhotoId>& stocked,
          const std::vector<PhotoId>& needed, std::size_t capacity) {
    std::vector<PhotoId> keep;  // most important first
    const auto add = [&](PhotoId photo) {
        if (keep.size() < capacity && !contains(keep, photo)) keep.push_back(photo);
    };
    for (PhotoId photo : needed) {
        if (contains(existing, photo)) add(photo);
    }
    std::for_each(existing.rbegin(), existing.rend(), add);

    Plan plan;
    for (PhotoId photo : keep) {
        if (!contains(stocked, photo)) plan.download.push_back(photo);
    }
    std::vector<PhotoId> surplus;
    for (PhotoId photo : stocked) {
        if (!contains(existing, photo)) {
            plan.remove.push_back(photo);
        } else if (!contains(keep, photo)) {
            surplus.push_back(photo);
        }
    }
    std::sort(surplus.begin(), surplus.end());  // a higher id is a newer Photo
    plan.remove.insert(plan.remove.end(), surplus.begin(), surplus.end());
    return plan;
}

}  // namespace local_stock
