#ifndef NOVACLR_PREPARE_CURSOR_PROOF_H
#define NOVACLR_PREPARE_CURSOR_PROOF_H

#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "types/dispatch_map.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace novaclr::prepare {

// A private collection can be published to a single value cursor. The
// capture must store both the exact owner and a scalar copied from it.
// All accesses used below are resolved fields on those two closed types.
class CursorProof {
    using Id = std::uint32_t;
    using Code = il::Code;
    using Body = std::vector<il::Decoded>;
    struct Unproved {};
    static void require(bool condition) {
        if (!condition) throw Unproved{};
    }
    types::InstantiationTable& table_;
    Id owner_, cursor_ = 0, link_ = 0, end_ = 0;
    const std::map<Id, Id>& state_;
    Id fuel_ = 8192;

    Body body(Id id) {
        const auto def = table_.method(id).definition;
        const auto& image = table_.scope().image(def.image);
        const auto method = image.method(def.token);
        require(method.rva && !(method.flags & 0x2400u) && !(method.impl_flags & 0x1027u) &&
                bcl::net10::classify_service(table_.scope(), def) == bcl::net10::Service::Managed);
        const auto raw = image.body(def.token);
        require(!raw.has_eh && raw.il.size <= 512 && raw.il.size <= fuel_);
        fuel_ -= static_cast<Id>(raw.il.size);
        auto code = il::decode(raw.il);
        for (const auto& instruction : code) require(instruction.prefixes.empty());
        return code;
    }

    static bool argument(const il::Decoded& ins, Id n) {
        return ins.code == Code::Ldarg && ins.operand == n;
    }

    static Id target(const Body& code, Id offset) {
        const auto i = std::lower_bound(code.begin(), code.end(), offset,
            [](const auto& item, Id k) { return item.il_offset < k; });
        require(i != code.end() && i->il_offset == offset);
        return static_cast<Id>(i - code.begin());
    }

    Id field(Id id, const il::Decoded& ins) {
        const auto key = table_.bind_field(id, ins.operand);
        require(!(table_.field(key).flags & 0x10));
        return key;
    }

    void capture(Id ctor) {
        const auto& method = table_.method(ctor);
        cursor_ = method.owner;
        require(table_.is_value_type(cursor_) && method.parameters.size() == 1 &&
                method.parameters.front() == owner_ && !(method.flags & 0x10));
        const auto def = table_.type(cursor_).definition;
        require(def.token && (table_.scope().image(def.image).tables().column(def.token, 0) & 0x18u) != 0x10u);
        const auto code = body(ctor);
        std::set<Id> written;
        std::size_t i = 0;
        while (i + 2 < code.size()) {
            require(argument(code[i++], 0));
            const auto& source = code[i++];
            const bool copy = argument(source, 1) && code[i].code == Code::Ldfld;
            const bool clear = source.code == Code::Ldflda;
            const auto original = copy ? field(ctor, code[i++]) : 0;
            require(i < code.size());
            const auto& store = code[i++];
            require(store.code == (clear ? Code::Initobj : Code::Stfld));
            const auto destination = field(ctor, clear ? source : store);
            const auto& member = table_.field(destination);
            require(member.owner == cursor_ && written.insert(destination).second);
            if (copy) {
                require(!saved && state_.count(original) && table_.field(original).owner == owner_ &&
                        member.value == table_.field(original).value && table_.type(member.value).element == 8);
                version = original;
                saved = destination;
            } else if (argument(source, 1)) {
                require(!link_ && member.value == owner_);
                link_ = destination;
            } else {
                require(clear || source.code == Code::LdcI4 || source.code == Code::Ldnull);
            }
        }
        require(i + 1 == code.size() && code[i].code == Code::Ret && link_ && saved);
    }

    // The alternative path may return a shared empty reference cursor.
    // Its index is mutable. Only a readonly limit, initialized without a
    // callback, can justify comparisons across independent acquisitions.
    void singleton(Id storage) {
        const auto& held = table_.field(storage);
        const auto core = table_.scope().core_library();
        require(core && held.definition.image == *core && (held.flags & 0x30) == 0x30);
        const auto init = table_.initializer(held.owner);
        require(init != 0);
        const auto code = body(init);
        require(code.size() == 5 && code[0].code == Code::Ldnull && code[1].code == Code::LdcI4 &&
                !code[1].operand && code[2].code == Code::Newobj && code[3].code == Code::Stsfld &&
                table_.bind_field(init, code[3].operand) == storage && code[4].code == Code::Ret);
        const auto ctor = table_.bind_method(init, code[2].operand);
        cursor_ = table_.method(ctor).owner;
        require(cursor_ == held.value && table_.method(ctor).parameters.size() == 2);
        const auto nested = body(ctor);
        require(nested.size() == 7 && argument(nested[0], 0) && argument(nested[1], 2) &&
                nested[2].code == Code::Call && argument(nested[3], 0) && argument(nested[4], 1) &&
                nested[5].code == Code::Stfld && nested[6].code == Code::Ret);
        const auto parent = table_.bind_method(ctor, nested[2].operand);
        require(table_.method(parent).owner == table_.base_type(cursor_) &&
                table_.method(parent).parameters.size() == 1);
        const auto base = body(parent);
        require(base.size() >= 6 && argument(base[0], 0) && base[1].code == Code::Call &&
                base.back().code == Code::Ret && (base.size() - 3) % 3 == 0);
        const auto root = body(table_.bind_method(parent, base[1].operand));
        require(root.size() == 1 && root.front().code == Code::Ret);
        std::set<Id> written;
        for (std::size_t i = 2; i + 2 < base.size(); i += 3) {
            require(argument(base[i], 0) && base[i+2].code == Code::Stfld);
            const auto member = field(parent, base[i+2]);
            require(written.insert(member).second);
            if (argument(base[i+1], 1)) {
                require(!end_ && (table_.field(member).flags & 0x20) &&
                        table_.type(table_.field(member).value).element == 8);
                end_ = member;
            } else require(base[i+1].code == Code::LdcI4);
        }
        require(end_ && field(ctor, nested[5]) != end_);
    }

    void factory(Id method) {
        const auto code = body(method);
        std::size_t i = 0;
        if (code.size() > 3 && argument(code[0], 0) && code[1].code == Code::Call &&
            (code[2].code == Code::Brfalse || code[2].code == Code::Brtrue)) {
            count = table_.bind_method(method, code[1].operand);
            const auto read = body(count);
            require(read.size() == 3 && argument(read[0], 0) && read[1].code == Code::Ldfld &&
                    read[2].code == Code::Ret && table_.method(count).owner == owner_ &&
                    table_.type(table_.method(count).result).element == 8);
            const auto size_field = field(count, read[1]);
            require(state_.count(size_field) && table_.type(table_.field(size_field).value).element == 8);
            size = state_.at(size_field);
            i = (code[2].code == Code::Brfalse) == (size == 0) ? target(code, code[2].operand) : 3;
        }
        require(i < code.size());
        if (code[i].code == Code::Ldsfld) {
            singleton(table_.bind_field(method, code[i++].operand));
        } else {
            require(i + 1 < code.size() && argument(code[i++], 0));
            const auto& ins = code[i++];
            if (ins.code == Code::Call) {
                const auto inner = table_.bind_method(method, ins.operand);
                const auto make = body(inner);
                require(make.size() == 3 && argument(make[0], 0) && make[1].code == Code::Newobj &&
                        make[2].code == Code::Ret && table_.method(inner).owner == owner_);
                capture(table_.bind_method(inner, make[1].operand));
            } else {
                require(ins.code == Code::Newobj);
                capture(table_.bind_method(method, ins.operand));
            }
            require(i < code.size() && code[i].code == Code::Box &&
                    table_.bind_type(method, code[i++].operand) == cursor_);
        }
        if (i + 1 < code.size() && code[i].code == Code::Stloc &&
            code[i+1].code == Code::Ldloc && code[i].operand == code[i+1].operand) i += 2;
        require(i < code.size() && code[i].code == Code::Ret);
    }

    enum Tag { Unknown, Cursor, Owner, Saved, Version, Zero, Other };
    struct Flow {
        std::vector<Tag> locals, stack;
        std::optional<Id> literal;
        Id pc = 0;
        Tag pop() {
            require(!stack.empty());
            const auto value = stack.back();
            stack.pop_back();
            return value;
        }
        Tag scalar() {
            const auto value = pop();
            require(value != Owner && value != Cursor);
            return value;
        }
    };

    bool consume(Id id) {
        const auto code = body(id);
        const auto n = table_.locals(id).size();
        const auto result = table_.type(table_.method(id).result).element;
        require(n <= 32);
        std::vector<Flow> paths(1);
        paths.back().locals.resize(n);
        bool compared = false, returned = false;
        while (!paths.empty()) {
            auto f = std::move(paths.back());
            paths.pop_back();
            for (;;) {
                require(f.pc < code.size() && fuel_ && f.stack.size() < 32);
                --fuel_;
                const auto& ins = code[f.pc++];
                const auto k = ins.operand;
                if (ins.code == Code::Ret) {
                    if (result != 1) {
                        f.scalar();
                        if (end_) {
                            require(f.literal && (!terminal || *terminal == *f.literal));
                            terminal = f.literal;
                        }
                    }
                    require(f.stack.empty());
                    returned = true;
                    break;
                }
                f.literal.reset();
                if (ins.code >= Code::Br && ins.code <= Code::BltUn) {
                    std::optional<bool> take;
                    if (ins.code == Code::Br) take = true;
                    else if (ins.code == Code::Brtrue || ins.code == Code::Brfalse) {
                        const auto cond = f.scalar();
                        if (cond == Zero) take = ins.code == Code::Brfalse;
                    } else {
                        const auto r = f.scalar(), l = f.scalar();
                        if ((l == Saved && r == Version) || (l == Version && r == Saved)) {
                            if (ins.code == Code::Beq || ins.code == Code::BneUn) {
                                compared = true;
                                take = ins.code == Code::Beq;
                            }
                        } else if (r == Zero && (ins.code == Code::BgeUn || ins.code == Code::BltUn)) {
                            take = ins.code == Code::BgeUn;
                        }
                    }
                    if (take == false) continue;
                    require(k > ins.il_offset);
                    if (!take) {
                        require(paths.size() < 16);
                        paths.push_back(f);
                    }
                    f.pc = target(code, k);
                    continue;
                }
                switch (ins.code) {
                case Code::Nop: break;
                case Code::Ldarg: require(!k); f.stack.push_back(Cursor); break;
                case Code::LdcI4:
                    f.literal = k;
                    f.stack.push_back(k ? Other : Zero);
                    break;
                case Code::Ldnull: f.stack.push_back(Zero); break;
                case Code::Ldloc: require(k < n); f.stack.push_back(f.locals[k]); break;
                case Code::Stloc: require(k < n); f.locals[k] = f.pop(); break;
                case Code::Dup: require(!f.stack.empty()); f.stack.push_back(f.stack.back()); break;
                case Code::Pop: f.pop(); break;
                case Code::Ldlen: f.scalar(); f.stack.push_back(Unknown); break;
                case Code::Add: case Code::Sub: case Code::Mul:
                case Code::Ldelem: case Code::LdelemRef: case Code::LdelemI4:
                    f.scalar(); f.scalar(); f.stack.push_back(Unknown); break;
                case Code::Ldfld: {
                    const auto member = field(id, ins);
                    const auto receiver = f.pop();
                    Tag tag = Unknown;
                    if (member == version) { require(receiver == Owner); tag = Version; }
                    else if (member == saved) { require(receiver == Cursor); tag = Saved; }
                    else if (member == link_) { require(receiver == Cursor); tag = Owner; }
                    else if (member == end_) { require(receiver == Cursor); tag = Zero; }
                    f.stack.push_back(tag);
                    break;
                }
                case Code::Stfld: case Code::Ldflda: {
                    const auto member = field(id, ins);
                    require(member != link_ && member != saved && member != version && member != end_);
                    if (ins.code == Code::Stfld) f.scalar();
                    else require(f.pc < code.size() && code[f.pc++].code == Code::Initobj);
                    require(f.pop() == Cursor);
                    break;
                }
                default: throw Unproved{};
                }
            }
        }
        require(returned);
        return (compared || end_) && result == 2;
    }

public:
    std::optional<Id> terminal;
    Id count = 0, size = 0, version = 0, saved = 0, advance = 0, move = 0;
    CursorProof(types::InstantiationTable& table, Id owner, const std::map<Id, Id>& fields)
        : table_(table), owner_(owner), state_(fields) {}

    bool prove(Id make, const std::set<Id>& uses) {
        try {
            factory(make);
            for (const auto declaration : uses) {
                const auto id = types::resolve_virtual(table_, declaration, cursor_).method;
                const auto& method = table_.method(id);
                require(method.parameters.empty() && !(method.flags & 0x10));
                if (end_ && table_.type(method.result).element != 2) {
                    require(method.definition.image == table_.scope().core_library());
                    continue;
                }
                if (consume(id)) {
                    require(!advance);
                    advance = declaration;
                    move = id;
                }
            }
            return advance != 0;
        } catch (const Unproved&) {
            return false;
        } catch (const Failure& f) {
            if (f.code != Error::Unsupported && f.code != Error::ResolutionFailed) throw;
            return false;
        }
    }

    bool empty() const { return end_ != 0; }
};

}  // namespace novaclr::prepare

#endif
