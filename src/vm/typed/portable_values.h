#ifndef NOVACLR_VM_TYPED_PORTABLE_VALUES_H
#define NOVACLR_VM_TYPED_PORTABLE_VALUES_H

#include "vm/typed/table_read.h"

namespace novaclr::vm::typed::symbols {

// Values and enumerators are immutable snapshots. Moving one copy appends a
// new state and does not alter saved Current values or a second enumerator.
class PortableValues final {
    static constexpr uint32_t hidden = 0xfeefee;
    struct Point {
        uint32_t document = 0, offset = 0, line = 0, column = 0, end_line = 0, end_column = 0;
        bool operator==(const Point& rhs) const {
            return document == rhs.document && offset == rhs.offset && line == rhs.line && column == rhs.column &&
                   end_line == rhs.end_line && end_column == rhs.end_column;
        }
    };
    struct Import {
        uint32_t kind = 0, alias = 0, assembly = 0, target = 0;
        bool has_namespace() const { return kind == 1 || kind == 2 || kind == 4 || kind == 7 || kind == 8; }
    };
    struct State {
        uint32_t reader = 0, start = 0, end = 0, pos = 0;
        uint32_t previous_line = 0xffffffffu, previous_column = 0;
        Point point;
        Import item;
    };
    std::vector<State> states_;
    uint32_t save(const State& state) {
        if (states_.size() >= limit / sizeof(State)) exhausted();
        states_.push_back(state);
        return static_cast<uint32_t>(states_.size());
    }
    State get(uint64_t id) const {
        if (id > states_.size()) bad_image();
        return id ? states_[static_cast<size_t>(id - 1)] : State{};
    }
    template<class View> struct Cursor {
        const View& view;
        State& s;
        uint32_t compressed() {
            uint32_t value = 0;
            if (!view.unpack(s.pos, s.end, value)) bad_image();
            return value;
        }
        int32_t delta() {
            const auto start = s.pos;
            const auto raw = compressed();
            const auto bytes = s.pos - start;
            const auto adjusted = static_cast<int32_t>(raw >> 1);
            if (!(raw & 1)) return adjusted;
            return adjusted - (bytes == 1 ? 64 : bytes == 2 ? 8192 : 268435456);
        }
        uint32_t row() {
            const auto index = compressed();
            if (index > 0xffffffu) bad_image();
            return index;
        }
        uint32_t document() {
            const auto id = row();
            if (!id) bad_image();
            return id;
        }
        uint32_t type() {
            const auto coded = compressed();
            const auto tag = coded & 3;
            const auto rid = coded >> 2;
            if (tag == 3 || rid > 0xffffffu) return 0;
            return ((tag == 0 ? 2u : tag == 1 ? 1u : 27u) << 24) | rid;
        }
        void next_import() {
            Import item;
            item.kind = view.byte(s.pos++);
            switch (item.kind) {
            case 1: item.target = compressed(); break;
            case 2: item.assembly = row(); item.target = compressed(); break;
            case 3: item.target = type(); break;
            case 4: case 7: item.alias = compressed(); item.target = compressed(); break;
            case 5: item.alias = compressed(); break;
            case 6: item.alias = compressed(); item.assembly = row(); break;
            case 8: item.alias = compressed(); item.assembly = row(); item.target = compressed(); break;
            case 9: item.alias = compressed(); item.target = type(); break;
            default: bad_image();
            }
            s.item = item;
        }
        static uint32_t add(uint32_t base, int32_t difference, uint32_t maximum) {
            const auto result = int64_t{base} + difference;
            if (result < 0 || result > maximum) bad_image();
            return static_cast<uint32_t>(result);
        }
        void next_point() {
            Point p;
            p.document = s.point.document;
            if (s.pos == s.start) {
                compressed();  // StandAloneSig row
                if (!p.document) p.document = document();
                p.offset = compressed();
            } else {
                uint32_t advance = compressed();
                while (!advance) {
                    p.document = document();
                    advance = compressed();
                }
                p.offset = add(s.point.offset, static_cast<int32_t>(advance), INT32_MAX);
            }
            const auto lines = compressed();
            const auto columns = lines ? delta() : static_cast<int32_t>(compressed());
            if (!lines && !columns) {
                p.line = p.end_line = hidden;
            } else {
                if (s.previous_line == 0xffffffffu) {
                    p.line = compressed();
                    p.column = compressed();
                    if (p.column > 65535) bad_image();
                } else {
                    p.line = add(s.previous_line, delta(), hidden - 1);
                    p.column = add(s.previous_column, delta(), 65535);
                }
                s.previous_line = p.line;
                s.previous_column = p.column;
                p.end_line = add(p.line, static_cast<int32_t>(lines), hidden - 1);
                p.end_column = add(p.column, columns, 65535);
            }
            s.point = p;
        }
    };
public:
    template<class View, class Root>
    Number invoke(const std::vector<Root>& roots, const Call& call, uint64_t& self, const Number* input, FrameBlocks& blocks) {
        namespace tt = table_types;
        using tt::Op;
        const auto op = static_cast<Op>(call.id);
        const auto result = call.signature.result.kind;
        if (op == Op::DebugBlob) {
            const auto id = low(self);
            if (!id) throw StorageError{6, "System.NullReferenceException"};
            if (id > roots.size()) bad_image();
            const auto& root = roots[id - 1];
            const View view(root, blocks);
            const TableData<Root> data{root, blocks};
            const auto is_points = call.signature.result == tt::points;
            const auto offset = data.cell(is_points ? 49 : 53, high(self), 1);
            State state;
            state.reader = id;
            if (offset) {
                const auto part = view.blob(offset, false);
                state.pos = state.start = part.start;
                state.end = part.start + part.length;
            }
            if (is_points) {
                state.point.document = data.cell(49, high(self), 0);
                state.point.offset = 0xffffffffu;
                state.point.line = state.point.end_line = hidden;
            }
            return {result, save(state)};
        }
        if (op == Op::DebugIterate || op == Op::DebugCurrent) return {result, self};
        auto state = get(self);
        const auto& p = state.point;
        const auto& item = state.item;
        switch (op) {
        case Op::DebugMove: {
            if (state.pos == state.end) return {result, 0};
            if (!state.reader || state.reader > roots.size() || state.pos > state.end) bad_image();
            const View view(roots[state.reader - 1], blocks);
            Cursor<View> cursor{view, state};
            if (call.owner == tt::point_iterator) cursor.next_point();
            else cursor.next_import();
            self = save(state);
            return {result, 1};
        }
        case Op::DebugReset:
            state.pos = state.start;
            state.point = {};
            state.item = {};
            state.previous_line = 0xffffffffu;
            state.previous_column = 0;
            self = save(state);
            return {};
        case Op::DebugEqual: return {result, p == get(input[0].bits).point};
        case Op::PointDocument: return {result, p.document};
        case Op::PointOffset: return {result, p.offset};
        case Op::PointStartLine: return {result, p.line};
        case Op::PointEndLine: return {result, p.end_line};
        case Op::PointStartColumn: return {result, p.column};
        case Op::PointEndColumn: return {result, p.end_column};
        case Op::PointHidden: return {result, p.line == hidden};
        case Op::ImportKind: return {result, item.kind};
        case Op::ImportAlias: return {result, item.alias};
        case Op::ImportAssembly: return {result, item.assembly};
        case Op::ImportNamespace: case Op::ImportType:
            if ((op == Op::ImportNamespace) != item.has_namespace())
                throw StorageError{6, "System.InvalidCastException"};
            return {result, item.target};
        default: throw StorageError{3, "invalid portable debug operation"};
        }
    }
};

}  // namespace novaclr::vm::typed::symbols
#endif
