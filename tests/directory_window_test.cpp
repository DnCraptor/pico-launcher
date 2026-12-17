#include "../src/ui/directory_window.h"
#include <algorithm>
#include <cassert>
#include <numeric>
#include <random>
#include <vector>

struct less_int { bool operator()(int a, int b) const { return a < b; } };

int main() {
    std::mt19937 rng(0x2350);
    for (int cap : {1, 5, 27, 97}) {
        for (int n : {0, 1, 4, 27, 28, 60, 2501}) {
            std::vector<int> values(n), storage(cap + 2, -999);
            std::iota(values.begin(), values.end(), 0);
            std::shuffle(values.begin(), values.end(), rng);
            int scans = 0;
            auto scan = [&](auto visit) {
                ++scans;
                for (int v : values) visit(v);
                return true;
            };
            directory_window<int, less_int> win(storage.data() + 1, cap, {});
            assert(win.reset(scan));
            assert(win.total() == n);
            const int last = std::max(0, n - cap);
            auto check = [&](int target) {
                assert(win.seek(target, scan));
                assert(win.offset() == target);
                assert(win.count() == std::min(cap, n - target));
                for (int i = 0; i < win.count(); ++i) assert(win.at(i) == target + i);
                assert(storage.front() == -999 && storage.back() == -999);
            };
            check(0); check(last); check(0);
            for (int target : {0, n / 2, n - 1, n + 10}) {
                assert(win.reset(scan));
                const int before = scans;
                int row = -1;
                assert(win.focus(scan, [=](int item) { return item == target; }, row));
                assert(scans - before <= 3);
                if (target >= 0 && target < n) {
                    assert(win.at(row) == target && win.offset() + row == target);
                    assert(win.count() == std::min(cap, n));
                    for (int i = 0; i < win.count(); ++i) assert(win.at(i) == win.offset() + i);
                } else assert(row == 0 && win.offset() == 0);
                assert(storage.front() == -999 && storage.back() == -999);
            }
            for (int i = 0; i < 100; ++i) check(int(rng() % (last + 1)));
            if (last > 2) {
                check(1);
                int before = scans;
                check(2);
                assert(scans - before == 1);
                before = scans;
                check(1);
                assert(scans - before == 1);
                values.pop_back();
                assert(!win.seek(last, scan));
                assert(win.count() == 0);
            }
        }
    }
    int storage[4];
    directory_window<int, less_int> win(storage, 4, {});
    auto bad_scan = [](auto visit) { visit(1); return false; };
    assert(!win.reset(bad_scan));
    assert(win.count() == 0);

    directory_window<int, less_int> mutating(storage, 4, {});
    int pass = 0;
    auto changed_scan = [&](auto visit) {
        ++pass;
        for (int i = 0; i < 10; ++i) visit(i == 9 && pass >= 3 ? -1 : i);
        return true;
    };
    assert(mutating.reset(changed_scan));
    int row = 0;
    assert(!mutating.focus(changed_scan, [](int x) { return x == 9; }, row));
    assert(mutating.count() == 0);
}
