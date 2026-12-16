#ifndef CH_DIRECTORY_WINDOW_H
#define CH_DIRECTORY_WINDOW_H

#include <stddef.h>
#include <string.h>
#include <type_traits>

// A sorted, bounded window. Scanner calls visit(item) for each entry and
// returns false on I/O failure. Compare implements a strict total ordering.
// The caller owns storage; no allocations or PSRAM accesses here.
template<class Item, class Compare>
class directory_window {
    static_assert(std::is_trivially_copyable<Item>::value, "plain directory entries required");
    Item *items_;
    int capacity_, total_ = 0, offset_ = 0, count_ = 0;
    Compare compare_;

    bool less(const Item &a, const Item &b) const { return compare_(a, b); }
    static int min(int a, int b) { return a < b ? a : b; }

    // Keep either the smallest or largest n items in ascending order.
    void offer(Item *out, int n, int &used, const Item &item, bool largest) {
        if (!n) return;
        if (used == n) {
            if (largest) {
                if (!less(out[0], item)) return;
                memmove(out, out + 1, (n - 1) * sizeof(Item));
                --used;
            } else {
                if (!less(item, out[n - 1])) return;
                --used;
            }
        }
        int pos = used;
        while (pos && less(item, out[pos - 1])) --pos;
        memmove(out + pos + 1, out + pos, (used - pos) * sizeof(Item));
        out[pos] = item;
        ++used;
    }

    template<class Scan>
    bool collect(Scan &scan, Item *out, int n, const Item *anchor,
                 bool largest, int &used, int &total) {
        used = total = 0;
        return scan([&](const Item &item) {
            ++total;
            if (!anchor || (largest ? less(item, *anchor) : less(*anchor, item)))
                offer(out, n, used, item, largest);
        });
    }

    bool invalidate() { total_ = offset_ = count_ = 0; return false; }

public:
    directory_window(Item *storage, int capacity, Compare compare)
        : items_(storage), capacity_(capacity), compare_(compare) {}
    int total() const { return total_; }
    int offset() const { return offset_; }
    int count() const { return count_; }
    const Item &at(int row) const { return items_[row]; }

    template<class Scan>
    bool reset(Scan &scan) {
        offset_ = 0;
        if (capacity_ <= 0 || !collect(scan, items_, capacity_, nullptr, false, count_, total_))
            return invalidate();
        return true;
    }

    template<class Scan>
    bool seek(int target, Scan &scan) {
        if (target < 0 || target > (total_ > capacity_ ? total_ - capacity_ : 0))
            return false;
        if (target == offset_) return true;
        if (target == 0) {
            const int old_total = total_;
            return reset(scan) && (total_ == old_total || invalidate());
        }
        if (target == total_ - capacity_) {
            int used, seen;
            if (!collect(scan, items_, capacity_, nullptr, true, used, seen) ||
                seen != total_ || used != capacity_) return invalidate();
            offset_ = target; count_ = used;
            return true;
        }
        while (target != offset_) {
            const bool forward = target > offset_;
            const int step = min(forward ? target - offset_ : offset_ - target, capacity_);
            const int next = offset_ + (forward ? step : -step);
            const int wanted = min(capacity_, total_ - next);
            const int keep = min(count_ - (forward ? step : 0), wanted - (forward ? 0 : step));
            const int need = wanted - keep;
            const Item anchor = items_[forward ? count_ - 1 : 0];
            if (forward) memmove(items_, items_ + step, keep * sizeof(Item));
            else memmove(items_ + step, items_, keep * sizeof(Item));
            int used = 0, seen = total_;
            if (need && (!collect(scan, items_ + (forward ? keep : 0), need, &anchor,
                                   !forward, used, seen) || used != need || seen != total_))
                return invalidate();
            offset_ = next; count_ = wanted;
        }
        return true;
    }
};
#endif
