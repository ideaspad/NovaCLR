#include "query.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace novaclr::vm::linq {
namespace {

void require(bool present, const char* name) {
    if (!present) {
        throw QueryError{"System.ArgumentNullException", name};
    }
}

int32_t checked_add(int32_t a, int32_t b) {
    const auto result = static_cast<int64_t>(a) + b;
    if (result < std::numeric_limits<int32_t>::min() ||
        result > std::numeric_limits<int32_t>::max()) {
        throw QueryError{"System.OverflowException", ""};
    }
    return static_cast<int32_t>(result);
}

template<class Action>
void consume(IntEnumerator& cursor, Action action) {
    try {
        action();
    } catch (...) {
        cursor.dispose();
        throw;
    }
    cursor.dispose();
}

class ListEnumerator final : public IntEnumerator {
public:
    ListEnumerator(std::shared_ptr<collections::IntList> list, bool indexed)
        : list_(std::move(list)), position_(list_->enumerate()), indexed_(indexed) {}

    bool move_next() override {
        if (!list_) {
            return false;
        }
        if (!indexed_) {
            return list_->move_next(position_);
        }
        if (index_ >= list_->count()) {
            return false;
        }
        value_ = list_->at(index_++);
        return true;
    }
    int32_t current() const override { return indexed_ ? value_ : position_.value(); }
    void dispose() override { list_.reset(); }

private:
    std::shared_ptr<collections::IntList> list_;
    collections::Cursor position_;
    bool indexed_;
    int32_t index_ = 0;
    int32_t value_ = 0;
};

class IndexedEnumerator final : public IntEnumerator {
public:
    IndexedEnumerator(int32_t length, const IntQuery::Selector& read)
        : length_(length), read_(read) {}
    bool move_next() override {
        if (position_ >= length_) {
            return false;
        }
        current_ = read_(position_++);
        return true;
    }
    int32_t current() const override { return current_; }
    void dispose() override { position_ = length_; }

private:
    int32_t length_;
    const IntQuery::Selector& read_;  // Kept alive by the parent Enumerator.
    int32_t position_ = 0;
    int32_t current_ = 0;
};

}  // namespace

class IntQuery::Enumerator final : public IntEnumerator {
public:
    explicit Enumerator(const IntQuery& query, bool nested_cleanup = true, bool skip_values = false)
        : query_(query), nested_cleanup_(nested_cleanup), skip_values_(skip_values) {
        remaining_.reserve(query_.stages_.size());
        bool can_index = query_.list_ != nullptr;
        for (const auto& stage : query_.stages_) {
            remaining_.push_back(stage->count);
            // Select preserves the source positions. A Take before the first
            // Where uses the live list indexer, not its versioned enumerator.
            if (stage->predicate) {
                can_index = false;
            } else if (!stage->selector) {
                indexed_ |= can_index;
                exhausted_ |= stage->count <= 0;
            }
        }
    }

    ~Enumerator() override {
        // Only a fallback for an abandoned manual enumeration. for_each and
        // explicit dispose propagate cleanup failures to the caller.
        try {
            dispose();
        } catch (...) {
        }
    }

    bool move_next() override {
        if (closed_) {
            return false;
        }
        if (!exhausted_ && !input_) {
            if (query_.list_) {
                input_ = std::make_unique<ListEnumerator>(query_.list_, indexed_);
            } else if (query_.read_) {
                input_ = std::make_unique<IndexedEnumerator>(query_.length_, *query_.read_);
            } else {
                input_ = (*query_.source_)();
            }
            if (!input_) {
                throw QueryError{"System.NullReferenceException", ""};
            }
        }
        while (!exhausted_ && input_->move_next()) {
            if (query_.stages_.empty()) {
                // A bare source has separate MoveNext and Current effects.
                return true;
            }
            int32_t value = skip_values_ ? 0 : input_->current();
            if (apply(value)) {
                current_ = value;
                return true;
            }
        }
        // Nested LINQ exhaustion disposes the source before returning false.
        // If that call throws, foreach still has its own finally to run.
        if (input_ && nested_cleanup_ && !query_.stages_.empty()) {
            input_->dispose();
            input_.reset();
        }
        dispose();
        return false;
    }

    int32_t current() const override {
        return query_.stages_.empty() && input_ ? input_->current() : current_;
    }

    void dispose() override {
        closed_ = true;
        current_ = 0;
        if (input_) {
            // Explicit cleanup runs once, even when it throws.
            auto owned = std::move(input_);
            owned->dispose();
        }
    }

private:
    bool apply(int32_t& value) {
        for (std::size_t i = 0; i < query_.stages_.size(); ++i) {
            const auto& stage = *query_.stages_[i];
            if (stage.predicate) {
                if (!stage.predicate(value)) {
                    return false;
                }
            } else if (stage.selector) {
                value = stage.selector(value);
            } else if (--remaining_[i] == 0) {
                // Finish downstream work on this item even if it is filtered.
                exhausted_ = true;
            }
        }
        return true;
    }

    IntQuery query_;
    std::vector<int32_t> remaining_;
    std::unique_ptr<IntEnumerator> input_;
    int32_t current_ = 0;
    bool nested_cleanup_;
    bool skip_values_;
    bool indexed_ = false;
    bool exhausted_ = false;
    bool closed_ = false;
};

IntQuery::IntQuery(Factory source) {
    require(static_cast<bool>(source), "source");
    source_ = std::make_shared<const Factory>(std::move(source));
}

IntQuery::IntQuery(std::shared_ptr<collections::IntList> list) : list_(std::move(list)) {
    require(static_cast<bool>(list_), "source");
}

IntQuery IntQuery::from_list(std::shared_ptr<collections::IntList> list) {
    return IntQuery(std::move(list));
}

IntQuery::IntQuery(int32_t length, Selector read) : length_(length) {
    if (length < 0) {
        throw QueryError{"System.ArgumentOutOfRangeException", "length"};
    }
    require(static_cast<bool>(read), "read");
    read_ = std::make_shared<const Selector>(std::move(read));
}

IntQuery IntQuery::from_indexed(int32_t length, Selector read) {
    return IntQuery(length, std::move(read));
}

IntQuery IntQuery::append(Stage stage) const {
    auto next = *this;
    next.stages_.push_back(std::make_shared<const Stage>(std::move(stage)));
    return next;
}

IntQuery IntQuery::where(Predicate predicate) const {
    require(static_cast<bool>(predicate), "predicate");
    return append({std::move(predicate), {}, 0});
}

IntQuery IntQuery::select(Selector selector) const {
    require(static_cast<bool>(selector), "selector");
    return append({{}, std::move(selector), 0});
}

IntQuery IntQuery::take(int32_t count) const {
    return append({{}, {}, count});
}

class IntQuery::SkipFactory {
public:
    SkipFactory(IntQuery input, int32_t offset) : input_(std::move(input)), offset_(offset) {}

    std::unique_ptr<IntEnumerator> operator()() const {
        return std::make_unique<Cursor>(*this);
    }

    bool indexed() const { return (input_.list_ || input_.read_) && input_.stages_.empty(); }
    int32_t size() const {
        const int32_t count = input_.list_ ? input_.list_->count() : input_.length_;
        return std::max(0, count - offset_);
    }
    int32_t read(int32_t index) const { return input_.read_index(offset_ + index); }
    int32_t count() const { return std::max(0, input_.count() - offset_); }
    int32_t offset() const { return offset_; }
    const IntQuery& input() const { return input_; }
    bool element(int32_t index, int32_t& value) const {
        if (index <= std::numeric_limits<int32_t>::max() - offset_) {
            return input_.try_element(index + offset_, value);
        }
        return false;
    }

    // Direct consumers can walk the underlying sequence in a single cleanup
    // scope instead of driving the intermediate partition to exhaustion.
    template<class Emit>
    void scan(int32_t limit, Emit emit) const {
        if (limit == 0) {
            return;
        }
        auto cursor = input_.open_source();
        consume(*cursor, [&] {
            for (int32_t i = 0; i < offset_; ++i) {
                if (!cursor->move_next()) {
                    return;
                }
            }
            while (limit != 0 && cursor->move_next()) {
                emit(cursor->current());
                if (limit > 0) {
                    --limit;
                }
            }
        });
    }

private:
    class Cursor final : public IntEnumerator {
    public:
        explicit Cursor(const SkipFactory& plan) : plan_(plan) {}
        bool move_next() override {
            if (closed_) {
                return false;
            }
            if (plan_.indexed()) {
                if (position_ < plan_.size()) {
                    ++position_;
                    return true;
                }
            } else {
                if (!inner_) {
                    inner_ = plan_.input_.open_source();
                    for (int32_t i = 0; i < plan_.offset_; ++i) {
                        if (!inner_->move_next()) {
                            dispose();
                            return false;
                        }
                    }
                }
                if (inner_->move_next()) {
                    return true;
                }
            }
            dispose();
            return false;
        }
        int32_t current() const override {
            return inner_ ? inner_->current() : plan_.read(position_ - 1);
        }
        void dispose() override {
            closed_ = true;
            if (inner_) {
                // Keep the source until successful cleanup. If this was the
                // natural end, an enclosing finally may still dispose it.
                inner_->dispose();
                inner_.reset();
            }
        }
    private:
        const SkipFactory& plan_;
        std::unique_ptr<IntEnumerator> inner_;
        int32_t position_ = 0;
        bool closed_ = false;
    };
    IntQuery input_;
    int32_t offset_;
};

IntQuery IntQuery::skip(int32_t count) const {
    count = std::max(count, 0);
    if (count == 0 && !stages_.empty()) {
        return *this;
    }
    int32_t limit = 0;
    auto end = stages_.size();
    while (end && !stages_[end - 1]->predicate && !stages_[end - 1]->selector) {
        const auto size = stages_[--end]->count;
        if (size <= count) {
            return take(0);
        }
        limit = limit ? std::min(limit, size) : size;
    }
    const auto* prior = source_ ? source_->target<SkipFactory>() : nullptr;
    if (prior && !end && count <= std::numeric_limits<int32_t>::max() - prior->offset()) {
        IntQuery result(SkipFactory(prior->input(), prior->offset() + count));
        return limit ? result.take(limit - count) : result;
    }
    // Index-preserving projections need only run on the surviving elements.
    if ((list_ || read_) && std::none_of(stages_.begin(), stages_.end(),
            [](const auto& s) { return static_cast<bool>(s->predicate); })) {
        IntQuery source = *this;
        source.stages_.clear();
        IntQuery result(SkipFactory(std::move(source), count));
        for (const auto& stage : stages_) {
            if (stage->selector) {
                result.stages_.push_back(stage);
            } else if (stage->count > count) {
                result = result.take(stage->count - count);
            } else {
                return take(0);
            }
        }
        return result;
    }
    IntQuery prefix = *this;
    prefix.stages_.resize(end);
    IntQuery result(SkipFactory(std::move(prefix), count));
    return limit ? result.take(limit - count) : result;
}

// The shared factory owns the input queries, never an in-progress traversal.
// Integer keys use the VM dictionary's hash chains, GC roots and growth limit.
class IntQuery::SetFactory {
public:
    enum class Op { Distinct, Union, Intersect, Except };

    SetFactory(Op operation, gc::Heap& heap, const IntQuery& first, const IntQuery* second = nullptr)
        : op_(operation), heap_(heap) {
        // Consecutive unions with the same equality semantics share one
        // traversal, including the acquisition order at every source boundary.
        const auto* prior = first.source_ ? first.source_->target<SetFactory>() : nullptr;
        if (op_ == Op::Union && first.stages_.empty() && prior && prior->op_ == Op::Union) {
            inputs_ = prior->inputs_;
        } else {
            inputs_.push_back(first);
        }
        if (second) {
            inputs_.push_back(*second);
        }
    }

    std::unique_ptr<IntEnumerator> operator()() const {
        return std::make_unique<Cursor>(*this);
    }

    bool combines() const { return op_ == Op::Distinct || op_ == Op::Union; }

    // Direct Count and ToArray finish each input before acquiring the next.
    // Contains need not store keys or acquire the second source on a hit.
    int32_t collect(std::vector<int32_t>* destination) const {
        collections::IntDictionary keys(heap_);
        const auto insert = [&](int32_t value) {
            if (keys.try_add(value, 0) && destination) {
                destination->push_back(value);
            }
            return true;
        };
        for (const auto& input : inputs_) {
            input.for_each(insert);
        }
        return keys.count();
    }

    bool contains(int32_t value) const {
        return std::any_of(inputs_.begin(), inputs_.end(), [value](const IntQuery& input) {
            return input.contains(value);
        });
    }

    // A first element cannot be a duplicate. Finish each empty input before
    // trying the next instead of constructing the general union traversal.
    bool first(int32_t& value) const {
        for (const auto& input : inputs_) {
            if (input.try_element(0, value)) {
                return true;
            }
        }
        return false;
    }

private:
    class Cursor final : public IntEnumerator {
    public:
        explicit Cursor(const SetFactory& plan) : plan_(plan), keys_(plan.heap_) {}

        bool move_next() override {
            if (closed_) {
                return false;
            }
            if (!active_) {
                if (!plan_.combines()) {
                    // Intersect and Except must finish the second source
                    // (including its cleanup) before opening the first.
                    plan_.inputs_[1].for_each([&](int32_t value) {
                        keys_.try_add(value, 0);
                        return true;
                    });
                }
                active_ = plan_.inputs_[0].open_source();
            }
            for (;;) {
                while (active_->move_next()) {
                    const int32_t value = active_->current();
                    int32_t ignored;
                    const bool emit = plan_.op_ == Op::Intersect
                        ? keys_.remove(value, ignored) : keys_.try_add(value, 0);
                    if (emit) {
                        current_ = value;
                        return true;
                    }
                }
                if (!plan_.combines()) {
                    dispose();
                    return false;
                }
                // Union obtains the next iterator before releasing the old
                // one. A failed acquisition still leaves the old one owned.
                const bool more = next_ < plan_.inputs_.size();
                auto next = more ? plan_.inputs_[next_].open_source() : nullptr;
                active_->dispose();
                active_ = std::move(next);
                if (!more) {
                    closed_ = true;
                    current_ = 0;
                    return false;
                }
                ++next_;
            }
        }

        int32_t current() const override { return current_; }

        void dispose() override {
            closed_ = true;
            current_ = 0;
            if (active_) {
                auto owned = std::move(active_);
                owned->dispose();
            }
        }

    private:
        const SetFactory& plan_;  // Owned by the parent query for this traversal.
        collections::IntDictionary keys_;
        std::unique_ptr<IntEnumerator> active_;
        int32_t current_ = 0;
        bool closed_ = false;
        std::size_t next_ = 1;
    };

    Op op_;
    gc::Heap& heap_;
    std::vector<IntQuery> inputs_;
};

IntQuery IntQuery::distinct(gc::Heap& heap) const {
    return IntQuery(SetFactory(SetFactory::Op::Distinct, heap, *this));
}

IntQuery IntQuery::union_with(const IntQuery& other, gc::Heap& heap) const {
    return IntQuery(SetFactory(SetFactory::Op::Union, heap, *this, &other));
}

IntQuery IntQuery::intersect(const IntQuery& other, gc::Heap& heap) const {
    return IntQuery(SetFactory(SetFactory::Op::Intersect, heap, *this, &other));
}

IntQuery IntQuery::except(const IntQuery& other, gc::Heap& heap) const {
    return IntQuery(SetFactory(SetFactory::Op::Except, heap, *this, &other));
}

std::unique_ptr<IntEnumerator> IntQuery::enumerate() const {
    return std::make_unique<Enumerator>(*this);
}

std::unique_ptr<IntEnumerator> IntQuery::open_source() const {
    if (source_ && stages_.empty()) {
        auto raw = (*source_)();
        if (!raw) {
            throw QueryError{"System.NullReferenceException", ""};
        }
        return raw;
    }
    return enumerate();
}

void IntQuery::for_each(const Predicate& visit) const {
    require(static_cast<bool>(visit), "visit");
    auto cursor = enumerate();
    consume(*cursor, [&] {
        while (cursor->move_next() && visit(cursor->current())) {
        }
    });
}

bool IntQuery::known_count(bool skip_selectors, int32_t& result) const {
    bool known = list_ || read_;
    result = list_ ? list_->count() : length_;
    const auto* skipped = source_ ? source_->target<SkipFactory>() : nullptr;
    if (skipped && skipped->indexed()) {
        result = skipped->size();
        known = true;
    }
    for (const auto& stage : stages_) {
        if (stage->predicate || stage->selector) {
            if (stage->predicate || !skip_selectors) {
                known = false;
            }
        } else if (stage->count <= 0) {
            result = 0;
            return true;
        } else {
            result = std::min(result, stage->count);
        }
    }
    return known;
}

int32_t IntQuery::read_index(int32_t index) const {
    if (list_) {
        return list_->at(index);
    }
    if (read_) {
        return (*read_)(index);
    }
    return source_->target<SkipFactory>()->read(index);
}

// A single fused Where/Select group (or a single partition) can scan the
// source directly for Count and TryGetFirst. Other shapes nest enumerators.
bool IntQuery::nested() const {
    bool filtered = false, projected = false, partitioned = false;
    for (const auto& stage : stages_) {
        if (stage->predicate) {
            if (projected || partitioned) {
                return true;
            }
            filtered = true;
        } else if (stage->selector) {
            if (partitioned) {
                return true;
            }
            projected = true;
        } else {
            if (filtered || projected) {
                return true;
            }
            partitioned = true;
        }
    }
    return false;
}

bool IntQuery::try_one(int32_t& value, bool unique, const Predicate* predicate) const {
    if (predicate) {
        require(static_cast<bool>(*predicate), "predicate");
    } else if (!unique) {
        return try_element(0, value);
    }
    if (!predicate && (list_ || read_) && stages_.empty()) {
        const int32_t size = list_ ? list_->count() : length_;
        if (size == 0) {
            return false;
        }
        if (size != 1) {
            throw QueryError{"System.InvalidOperationException", ""};
        }
        value = list_ ? list_->at(0) : (*read_)(0);
        return true;
    }

    bool found = false;
    Enumerator cursor(*this);
    consume(cursor, [&] {
        while (cursor.move_next()) {
            if (found && !predicate) {
                throw QueryError{"System.InvalidOperationException", ""};
            }
            const int32_t item = cursor.current();
            if (predicate && !(*predicate)(item)) {
                continue;
            }
            if (found) {
                throw QueryError{"System.InvalidOperationException", ""};
            }
            found = true;
            value = item;
            if (!unique) {
                break;
            }
        }
    });
    return found;
}

bool IntQuery::try_element(int32_t index, int32_t& value) const {
    if (index < 0) {
        return false;
    }
    if (index == 0 && stages_.empty() && source_) {
        const auto* sets = source_->target<SetFactory>();
        if (sets && sets->combines()) {
            return sets->first(value);
        }
    }
    const auto project = [&](std::size_t begin, std::size_t end) {
        for (auto i = begin; i < end; ++i) {
            if (stages_[i]->selector) {
                value = stages_[i]->selector(value);
            }
        }
    };
    int32_t size;
    if (known_count(true, size)) {
        if (index >= size) {
            return false;
        }
        value = read_index(index);
        project(0, stages_.size());
        return true;
    }

    // Select does not change the index. Search the filtered prefix, skipping
    // Current on bare enumerators until the requested element is reached.
    std::size_t end = stages_.size();
    while (end && !stages_[end - 1]->predicate) {
        --end;
    }
    auto partition = stages_.size();
    for (auto i = end; i < stages_.size(); ++i) {
        if (!stages_[i]->selector) {
            if (index >= stages_[i]->count) {
                return false;
            }
            partition = std::min(partition, i);
        }
    }
    const auto* skipped = source_ ? source_->target<SkipFactory>() : nullptr;
    if (skipped && end == 0) {
        if (!skipped->element(index, value)) {
            return false;
        }
        project(0, stages_.size());
        return true;
    }
    IntQuery prefix = *this;
    prefix.stages_.resize(end);
    Enumerator cursor(prefix, prefix.nested());
    bool found = false;
    consume(cursor, [&] {
        while (cursor.move_next()) {
            if (index-- == 0) {
                value = cursor.current();
                project(end, partition);
                found = true;
                break;
            }
        }
    });
    if (found) {
        // A selector downstream of Take sees the value after upstream disposal.
        project(partition, stages_.size());
    }
    return found;
}

int32_t IntQuery::element_at(int32_t index) const {
    int32_t value;
    if (!try_element(index, value)) {
        throw QueryError{"System.ArgumentOutOfRangeException", "index"};
    }
    return value;
}

int32_t IntQuery::element_at_or_default(int32_t index) const {
    int32_t value;
    return try_element(index, value) ? value : 0;
}

int32_t IntQuery::one(bool unique, const Predicate* predicate, const int32_t* fallback) const {
    int32_t value;
    if (try_one(value, unique, predicate)) {
        return value;
    }
    if (!fallback) {
        throw QueryError{"System.InvalidOperationException", ""};
    }
    return *fallback;
}

int32_t IntQuery::first() const { return one(false, nullptr, nullptr); }
int32_t IntQuery::first(const Predicate& predicate) const { return one(false, &predicate, nullptr); }
int32_t IntQuery::first_or_default(int32_t fallback) const { return one(false, nullptr, &fallback); }
int32_t IntQuery::first_or_default(const Predicate& predicate, int32_t fallback) const {
    return one(false, &predicate, &fallback);
}

bool IntQuery::try_last(int32_t& value) const {
    const auto project = [&](std::size_t start) {
        for (auto i = start; i < stages_.size(); ++i) {
            if (stages_[i]->selector) {
                value = stages_[i]->selector(value);
            }
        }
    };
    int32_t size;
    if (known_count(true, size)) {
        if (size == 0) {
            return false;
        }
        value = read_index(size - 1);
        project(0);
        return true;
    }

    // Work backward only on an array/list with leading filters. A preceding
    // projection or partition changes the order of observable callbacks.
    std::size_t filters = 0;
    while (filters < stages_.size() && stages_[filters]->predicate) {
        ++filters;
    }
    const auto matches = [&](int32_t item) {
        for (std::size_t i = 0; i < filters; ++i) {
            if (!stages_[i]->predicate(item)) {
                return false;
            }
        }
        return true;
    };
    std::size_t end = 0;
    int32_t limit = 0;
    for (std::size_t i = 0; i < stages_.size(); ++i) {
        const auto& stage = *stages_[i];
        if (stage.predicate) {
            end = i + 1;
            limit = 0;
        } else if (!stage.selector) {
            if (limit == 0) {
                end = i;
                limit = stage.count;
            } else {
                limit = std::min(limit, stage.count);
            }
        }
    }
    bool found = false;
    const auto* skipped = source_ ? source_->target<SkipFactory>() : nullptr;
    if (skipped && end == 0 && limit == 0) {
        skipped->scan(-1, [&](int32_t item) {
            found = true;
            value = item;
        });
        if (found) {
            project(0);
        }
        return found;
    }
    if (end == filters && limit == 0) {
        if (list_ || read_) {
            auto index = list_ ? list_->count() : length_;
            while (index > 0) {
                --index;
                value = list_ ? list_->at(index) : (*read_)(index);
                if (matches(value)) {
                    project(end);
                    return true;
                }
            }
            return false;
        }
        auto cursor = (*source_)();
        if (!cursor) {
            throw QueryError{"System.NullReferenceException", ""};
        }
        consume(*cursor, [&] {
            while (cursor->move_next()) {
                const auto item = cursor->current();
                if (matches(item)) {
                    found = true;
                    value = item;
                }
            }
            if (found) {
                project(end);
            }
        });
        return found;
    }
    IntQuery prefix = *this;
    prefix.stages_.resize(end);
    prefix.for_each([&](int32_t item) {
        found = true;
        value = item;
        return limit == 0 || --limit != 0;
    });
    if (found) {
        project(end);
    }
    return found;
}

int32_t IntQuery::last() const {
    int32_t result;
    if (!try_last(result)) {
        throw QueryError{"System.InvalidOperationException", ""};
    }
    return result;
}

int32_t IntQuery::last_or_default(int32_t fallback) const {
    int32_t result;
    return try_last(result) ? result : fallback;
}

int32_t IntQuery::single() const { return one(true, nullptr, nullptr); }
int32_t IntQuery::single(const Predicate& predicate) const { return one(true, &predicate, nullptr); }
int32_t IntQuery::single_or_default(int32_t fallback) const { return one(true, nullptr, &fallback); }
int32_t IntQuery::single_or_default(const Predicate& predicate, int32_t fallback) const {
    return one(true, &predicate, &fallback);
}

bool IntQuery::any() const {
    int32_t result;
    if (known_count(true, result)) {
        return result != 0;
    }
    if (stages_.empty()) {
        if (source_ && source_->target<SkipFactory>()) {
            return try_element(0, result);
        }
        const auto* sets = source_ ? source_->target<SetFactory>() : nullptr;
        if (sets && sets->combines()) {
            return sets->first(result);
        }
        Enumerator cursor(*this);
        bool present = false;
        consume(cursor, [&] { present = cursor.move_next(); });
        return present;
    }
    return try_one(result, false, nullptr);
}

bool IntQuery::any(const Predicate& predicate) const {
    int32_t result;
    return try_one(result, false, &predicate);
}

bool IntQuery::all(const Predicate& predicate) const {
    require(static_cast<bool>(predicate), "predicate");
    bool result = true;
    for_each([&](int32_t value) {
        result = predicate(value);
        return result;
    });
    return result;
}

bool IntQuery::contains(int32_t value) const {
    if (stages_.empty()) {
        const auto* sets = source_ ? source_->target<SetFactory>() : nullptr;
        if (sets && sets->combines()) {
            return sets->contains(value);
        }
        if (list_) {
            return list_->index_of(value) >= 0;
        }
        if (read_) {
            for (int32_t i = 0; i < length_; ++i) {
                if ((*read_)(i) == value) {
                    return true;
                }
            }
            return false;
        }
    }
    const bool fused_filter = !stages_.empty() && stages_.front()->predicate && !nested();
    Enumerator cursor(*this, !fused_filter);
    bool found = false;
    consume(cursor, [&] {
        while (cursor.move_next()) {
            if (cursor.current() == value) {
                found = true;
                break;
            }
        }
    });
    return found;
}

int32_t IntQuery::extremum(bool maximum) const {
    int32_t result = 0;
    bool found = false;
    const auto update = [&](int32_t value) {
        if (!found || (maximum ? value > result : value < result)) {
            result = value;
            found = true;
        }
        return true;
    };
    if (read_ && stages_.empty()) {
        for (int32_t i = 0; i < length_; ++i) {
            update((*read_)(i));
        }
    } else {
        for_each(update);
    }
    if (!found) {
        throw QueryError{"System.InvalidOperationException", ""};
    }
    return result;
}

int32_t IntQuery::min() const { return extremum(false); }
int32_t IntQuery::max() const { return extremum(true); }

int32_t IntQuery::count() const {
    const auto* skip_plan = source_ ? source_->target<SkipFactory>() : nullptr;
    if (skip_plan && stages_.empty()) {
        return skip_plan->count();
    }
    const auto* sets = source_ ? source_->target<SetFactory>() : nullptr;
    if (sets && sets->combines() && stages_.empty()) {
        return sets->collect(nullptr);
    }
    int32_t result;
    if (known_count(false, result)) {
        return result;
    }
    // A terminal partition counts up to its limit and exits without another
    // MoveNext. A projection over a partition must instead drain the iterator
    // through its normal end, even if another Take narrows that partition.
    int32_t limit = 0;
    bool projected_partition = false;
    bool skip_values = true;
    for (const auto& stage : stages_) {
        if (stage->predicate) {
            skip_values = false;
            limit = 0;
            projected_partition = false;
        } else if (stage->selector) {
            skip_values = false;
            projected_partition = limit > 0;
        } else {
            limit = limit == 0 ? stage->count : std::min(limit, stage->count);
        }
    }
    Enumerator cursor(*this, nested(), skip_values);
    result = 0;
    consume(cursor, [&] {
        while ((limit == 0 || projected_partition || result < limit) && cursor.move_next()) {
            result = checked_add(result, 1);
        }
    });
    return result;
}

int32_t IntQuery::count(const Predicate& predicate) const {
    require(static_cast<bool>(predicate), "predicate");
    int32_t result = 0;
    for_each([&](int32_t value) {
        if (predicate(value)) {
            result = checked_add(result, 1);
        }
        return true;
    });
    return result;
}

int32_t IntQuery::sum() const {
    int32_t result = 0;
    if (read_ && stages_.empty()) {
        for (int32_t i = 0; i < length_; ++i) {
            result = checked_add(result, (*read_)(i));
        }
        return result;
    }
    for_each([&](int32_t value) {
        result = checked_add(result, value);
        return true;
    });
    return result;
}

int64_t IntQuery::long_count() const {
    if (stages_.empty() && (read_ || list_)) {
        return list_ ? list_->count() : length_;
    }
    int64_t size = 0;
    const bool skip_partition = source_ && source_->target<SkipFactory>() && stages_.empty();
    auto cursor = open_source();
    consume(*cursor, [&] {
        while (cursor->move_next()) {
            if (skip_partition) {
                (void)cursor->current();
            }
            if (size == std::numeric_limits<int64_t>::max()) {
                throw QueryError{"System.OverflowException", ""};
            }
            ++size;
        }
    });
    return size;
}

double IntQuery::average() const {
    int64_t total = 0;
    int64_t size = 0;
    const auto include = [&](int32_t value) {
        if ((value > 0 && total > std::numeric_limits<int64_t>::max() - value) ||
            (value < 0 && total < std::numeric_limits<int64_t>::min() - value) ||
            size == std::numeric_limits<int64_t>::max()) {
            throw QueryError{"System.OverflowException", ""};
        }
        total += value;
        ++size;
        return true;
    };
    if (read_ && stages_.empty()) {
        for (int32_t i = 0; i < length_; ++i) {
            include((*read_)(i));
        }
    } else {
        for_each(include);
    }
    if (size == 0) {
        throw QueryError{"System.InvalidOperationException", ""};
    }
    return static_cast<double>(total) / static_cast<double>(size);
}

bool IntQuery::sequence_equal(const IntQuery& other) const {
    if (stages_.empty() && other.stages_.empty() &&
        (list_ || read_) && (other.list_ || other.read_)) {
        const auto size = list_ ? list_->count() : length_;
        if (size != (other.list_ ? other.list_->count() : other.length_)) {
            return false;
        }
        for (int32_t i = 0; i < size; ++i) {
            const int32_t left = list_ ? list_->at(i) : (*read_)(i);
            const int32_t right = other.list_ ? other.list_->at(i) : (*other.read_)(i);
            if (left != right) {
                return false;
            }
        }
        return true;
    }
    auto left = open_source();
    bool equal = false;
    consume(*left, [&] {
        auto right = other.open_source();
        consume(*right, [&] {
            while (left->move_next()) {
                if (!right->move_next()) {
                    return;
                }
                const auto value = left->current();
                if (value != right->current()) {
                    return;
                }
            }
            equal = !right->move_next();
        });
    });
    return equal;
}

std::vector<int32_t> IntQuery::to_array() const {
    std::vector<int32_t> result;
    const auto* skip_plan = source_ ? source_->target<SkipFactory>() : nullptr;
    if (skip_plan && !skip_plan->indexed() && std::none_of(stages_.begin(), stages_.end(),
            [](const auto& stage) { return stage->predicate || stage->selector; })) {
        int32_t limit = -1;
        for (const auto& stage : stages_) {
            if (stage->count <= 0) {
                return result;
            }
            limit = limit < 0 ? stage->count : std::min(limit, stage->count);
        }
        skip_plan->scan(limit, [&](int32_t item) { result.push_back(item); });
        return result;
    }
    const auto* sets = source_ ? source_->target<SetFactory>() : nullptr;
    if (sets && sets->combines() && stages_.empty()) {
        sets->collect(&result);
        return result;
    }
    int32_t capacity;
    if (known_count(true, capacity)) {
        result.reserve(static_cast<std::size_t>(capacity));
    }
    if (read_ && stages_.empty()) {
        for (int32_t i = 0; i < length_; ++i) {
            result.push_back((*read_)(i));
        }
    } else {
        for_each([&](int32_t value) {
            result.push_back(value);
            return true;
        });
    }
    return result;
}

bool IntQuery::try_get_non_enumerated_count(int32_t& result) const {
    if (known_count(true, result)) {
        return true;
    }
    result = 0;
    return false;
}

}  // namespace novaclr::vm::linq
