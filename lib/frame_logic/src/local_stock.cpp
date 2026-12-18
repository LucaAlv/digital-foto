#include "local_stock.h"
#include <algorithm>

namespace local_stock {

namespace {
bool contains(const std::vector<PhotoId>& photos, PhotoId photo) {
    return std::find(photos.begin(), photos.end(), photo) != photos.end();
}

const Photo* find(const std::vector<Photo>& photos, PhotoId id) {
    const auto found = std::find_if(photos.begin(), photos.end(),
                                    [&](const Photo& photo) { return photo.id == id; });
    return found != photos.end() ? &*found : nullptr;
}
}  // namespace

Plan plan(const std::vector<Photo>& existing, const std::vector<Photo>& stocked,
          const std::vector<PhotoId>& needed, std::size_t capacity) {
    std::vector<Photo> keep;  // most important first
    const auto add = [&](const Photo& photo) {
        if (keep.size() < capacity && !find(keep, photo.id)) keep.push_back(photo);
    };
    for (PhotoId id : needed) {
        if (const Photo* photo = find(existing, id)) add(*photo);
    }
    std::for_each(existing.rbegin(), existing.rend(), add);

    Plan plan;
    for (const Photo& photo : keep) {
        const Photo* inStock = find(stocked, photo.id);
        if (!inStock || inStock->version != photo.version) plan.download.push_back(photo.id);
    }
    std::vector<PhotoId> surplus;
    for (const Photo& photo : stocked) {
        if (!find(existing, photo.id)) {
            plan.remove.push_back(photo.id);
        } else if (!find(keep, photo.id) && !contains(needed, photo.id)) {
            surplus.push_back(photo.id);
        }
    }
    std::sort(surplus.begin(), surplus.end());  // a higher id is a newer Photo
    plan.remove.insert(plan.remove.end(), surplus.begin(), surplus.end());
    // Needed Photos that don't fit go last, the least important of them first.
    std::vector<PhotoId> neededSurplus;  // most important first
    for (PhotoId id : needed) {
        if (find(existing, id) && find(stocked, id) && !find(keep, id) &&
            !contains(neededSurplus, id)) {
            neededSurplus.push_back(id);
        }
    }
    plan.remove.insert(plan.remove.end(), neededSurplus.rbegin(), neededSurplus.rend());
    return plan;
}

}  // namespace local_stock
