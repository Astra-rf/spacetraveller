#ifndef SPACETRAVELLER_OVERMAP_HEAP_H
#define SPACETRAVELLER_OVERMAP_HEAP_H

#include <cstddef>
#include <vector>

namespace overmap {

// Binary min-heap of (key, value); equal keys come out in a fixed order for a given push order.
template <typename Value>
class MinHeap {
public:
    bool empty() const { return values.empty(); }
    size_t size() const { return values.size(); }

    void push(double p_key, Value p_value) {
        size_t i = values.size();
        keys.push_back(p_key);
        values.push_back(p_value);
        while (i > 0) {
            const size_t p = (i - 1) >> 1;
            if (keys[p] <= p_key) break;
            keys[i] = keys[p];
            values[i] = values[p];
            i = p;
        }
        keys[i] = p_key;
        values[i] = p_value;
    }

    Value pop() {
        const Value top = values[0];
        const double last_key = keys.back();
        const Value last_value = values.back();
        keys.pop_back();
        values.pop_back();
        const size_t n = values.size();
        if (n) {
            size_t i = 0;
            for (;;) {
                size_t c = 2 * i + 1;
                if (c >= n) break;
                if (c + 1 < n && keys[c + 1] < keys[c]) c++;
                if (keys[c] >= last_key) break;
                keys[i] = keys[c];
                values[i] = values[c];
                i = c;
            }
            keys[i] = last_key;
            values[i] = last_value;
        }
        return top;
    }

private:
    std::vector<double> keys;
    std::vector<Value> values;
};

}

#endif
