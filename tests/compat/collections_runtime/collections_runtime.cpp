#include "vm/collections/runtime/containers.h"

#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace {

using novaclr::gc::Heap;
using namespace novaclr::vm::collections;

void check(bool ok) {
    if (!ok) {
        throw std::logic_error("collection invariant failed");
    }
}

std::string boolean(bool value) {
    return value ? "True" : "False";
}

class Session {
public:
    explicit Session(Heap& owner) : heap(owner) {}

    std::string execute(const std::string& op, int32_t x, int32_t y) {
        if (op == "Lnew") {
            list = std::make_unique<IntList>(heap, x);
            li = list->enumerate();
        } else if (op == "Dnew") {
            map = std::make_unique<IntDictionary>(heap, x);
            di = map->enumerate();
        } else if (op == "Ladd") {
            list->add(x);
        } else if (op == "Lget") {
            return std::to_string(list->at(x));
        } else if (op == "Lset") {
            list->set(x, y);
        } else if (op == "Linsert") {
            list->insert(x, y);
        } else if (op == "Lremove") {
            return boolean(list->remove(x));
        } else if (op == "Lerase") {
            list->remove_at(x);
        } else if (op == "Lrange") {
            list->remove_range(x, y);
        } else if (op == "Lreverse") {
            list->reverse(x, y);
        } else if (op == "Ltrim") {
            list->trim_excess();
        } else if (op == "Lindex") {
            return std::to_string(list->index_of(x));
        } else if (op == "Lclear") {
            list->clear();
        } else if (op == "Lcapacity") {
            list->set_capacity(x);
        } else if (op == "Lensure") {
            return std::to_string(list->ensure_capacity(x));
        } else if (op == "Lstart") {
            li = list->enumerate();
        } else if (op == "Lnext") {
            return boolean(list->move_next(li));
        } else if (op == "Dadd") {
            map->add(x, y);
        } else if (op == "Dget") {
            return std::to_string(map->at(x));
        } else if (op == "Dset") {
            map->set(x, y);
        } else if (op == "Dtryadd") {
            return boolean(map->try_add(x, y));
        } else if (op == "Dlookup" || op == "Dremove") {
            int32_t value = -137;
            const bool found = op == "Dlookup" ? map->try_get(x, value) : map->remove(x, value);
            return boolean(found) + ":" + std::to_string(value);
        } else if (op == "Dclear") {
            map->clear();
        } else if (op == "Densure") {
            return std::to_string(map->ensure_capacity(x));
        } else if (op == "Dtrim") {
            map->trim_excess(x);
        } else if (op == "Dstart") {
            di = map->enumerate();
        } else if (op == "Dnext") {
            return boolean(map->move_next(di));
        } else {
            throw std::logic_error("unknown test operation");
        }
        return "OK";
    }

    void observe(char kind, const std::string& result) const {
        check(heap.collect());
        const std::size_t expected = (list->capacity() ? 1u : 0u) + (map->capacity() ? 1u : 0u);
        check(heap.live_count() == expected && heap.frame_depth() == 0);
        std::cout << result << '\t';
        int32_t seen = 0;
        if (kind == 'L') {
            std::cout << list->count() << '\t' << list->capacity() << '\t' << li.value() << "\t[";
            auto cursor = list->enumerate();
            while (list->move_next(cursor)) {
                check(list->at(seen) == cursor.value());
                std::cout << (seen++ ? "," : "") << cursor.value();
            }
            check(seen == list->count());
        } else {
            std::cout << map->count() << '\t' << map->capacity() << '\t'
                      << di.key() << ':' << di.value() << "\t[";
            auto cursor = map->enumerate();
            while (map->move_next(cursor)) {
                check(map->at(cursor.key()) == cursor.value());
                std::cout << (seen++ ? "," : "") << cursor.key() << ':' << cursor.value();
            }
            check(seen == map->count());
        }
        std::cout << "]\n";
    }

private:
    Heap& heap;
    std::unique_ptr<IntList> list = std::make_unique<IntList>(heap);
    std::unique_ptr<IntDictionary> map = std::make_unique<IntDictionary>(heap);
    Cursor li = list->enumerate();
    Cursor di = map->enumerate();
};

// Local resource limits are VM policy, deliberately separate from .NET results.
void limits(Heap& heap) {
    IntList list(heap, 8192);
    IntDictionary map(heap, 8419);
    for (int32_t i = 0; i < 8192; ++i) {
        list.add(i);
    }
    for (int32_t i = 0; i < 8419; ++i) {
        map.add(i, -i);
    }
    auto li = list.enumerate();
    auto di = map.enumerate();
    auto copy = di;
    try {
        list.insert(-1, 99);
        check(false);
    } catch (const CollectionError& error) {
        check(std::string(error.parameter) == "index");
    }
    try {
        map.add(8192, 99);
        check(false);
    } catch (const CollectionError& error) {
        check(std::string(error.type) == "System.ArgumentException");
    }
    check(!map.try_add(10, 99));
    try {
        list.add(0);
        check(false);
    } catch (const std::length_error&) {
        check(list.count() == 8192 && list.at(8191) == 8191);
    }
    try {
        map.add(-1, 0);
        check(false);
    } catch (const std::length_error&) {
        check(map.count() == 8419 && map.at(8192) == -8192);
    }
    try {
        list.move_next(di);
        check(false);
    } catch (const CollectionError& error) {
        check(std::string(error.type) == "System.InvalidOperationException");
    }
    check(heap.collect() && list.move_next(li) && li.value() == 0);
    check(map.move_next(di) && map.move_next(di) && di.key() == 1);
    check(map.move_next(copy) && copy.key() == 0);
}

}  // namespace

int main() {
    try {
        Heap heap;
        heap.set_stress(true);
        limits(heap);
        check(heap.collect() && heap.live_count() == 0);
        {
            Session session(heap);
            std::string op;
            while (std::cin >> op) {
                int32_t x, y;
                check(static_cast<bool>(std::cin >> x >> y));
                std::string result;
                try {
                    result = session.execute(op, x, y);
                } catch (const CollectionError& error) {
                    result = std::string(error.type) + "/" + error.parameter;
                }
                session.observe(op.front(), result);
            }
            check(std::cin.eof());
        }
        check(heap.collect() && heap.live_count() == 0);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    } catch (const CollectionError& error) {
        std::cerr << error.type << '\n';
    }
    return 1;
}
