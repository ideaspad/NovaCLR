// Included in novaclr::vm by managed_calls.cpp. Closed Tuple<T...>
// signatures have already been checked in the caller by bind_tuple.
namespace {
namespace tuple_read {

using pair_binding::Pattern;
using pair_binding::require;
using Graph = typed::LinkedTupleRead;
using typed::Kind;
using typed::Type;
constexpr uint32_t mask = 0xffffffu;

struct Binder : pair_binding::Definitions {
    Graph& graph;
    const metadata::AssemblyCatalog& catalog;

    uint32_t tuple(uint32_t length) const {
        require(length && length <= typed::tuple_limit, "invalid tuple length");
        const auto n = typed::physical_arity(static_cast<uint8_t>(length));
        const auto name = std::string("System.Tuple`") + static_cast<char>('0' + n);
        const auto owner = catalog.resolve(core_identity, name);
        const auto rid = owner.type_rid;
        const auto token = 0x02000000u | rid;
        const auto base = catalog.resolve(core_identity, "System.Object");
        const auto end = rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, rid + 1, 4);
        require(owner.module == core.index && base.module == core.index &&
                tables.get(2, rid, 0) == 0x102001 && tables.get(2, rid, 3) == (base.type_rid << 2) &&
                end == tables.get(2, rid, 4) + n &&
                core.signatures().type_arity(token) == n,
                "invalid reference tuple definition");
        return token;
    }

    void tuple_member(uint32_t token, const Pattern& owner, const std::string& name, const Pattern& shape) const {
        const auto rid = token & mask;
        require(token >> 24 == 10 && rid && rid <= tables.count(10), "invalid tuple member token");
        const auto parent = tables.get(10, rid, 0);
        require((parent & 7u) == 4 && spec(parent >> 3, owner) &&
                tables.string(tables.get(10, rid, 1)) == name &&
                match(tables.blob(tables.get(10, rid, 2)), shape), "invalid tuple member reference");
    }

    // In Deconstruct the parent is a class instantiated with method
    // variables. A nested Rest starts at the next group of seven MVARs.
    Pattern receiver(uint32_t length, uint32_t offset) const {
        Pattern result;
        while (length) {
            const auto n = typed::physical_arity(static_cast<uint8_t>(length));
            result.insert(result.end(), {0x15, 0x12, tuple(length), n});
            for (uint32_t i = 0; i < n && i < 7; ++i) {
                result.insert(result.end(), {0x1e, offset++});
                --length;
            }
        }
        return result;
    }

    void decode(typed::Function& fn, const Method& m, uint32_t peak) {
        require(m.il_size && m.il_size <= 1024 && !m.has_sections && !m.local_count && !m.local_signature &&
                m.max_stack >= peak && m.max_stack <= 8 && !core.needs_init(m), "invalid tuple read body");
        fn.origin = &core.image;
        fn.method = &m;
        fn.owner = core.view().owners.at(m.token);
        typed::decode(core.view(), fn);
        for (const auto& ins : fn.code)
            require(!ins.constraint && !ins.tail && !ins.read_only && !ins.is_volatile && !ins.alignment,
                    "invalid tuple read prefix");
        graph.bytes += m.il_size;
    }

    size_t getter(uint32_t length, uint32_t index, uint32_t operand = 0, uint32_t offset = 0) {
        const auto owner = tuple(length);
        const auto n = typed::physical_arity(static_cast<uint8_t>(length));
        require(index < n, "invalid tuple property index");
        const auto suffix = index == 7 ? std::string("Rest") :
            std::string("Item") + static_cast<char>('1' + index);
        const auto name = "get_" + suffix;
        const Pattern sig{0x20, 0, 0x13, index};
        if (operand) tuple_member(operand, receiver(length, offset), name, sig);
        for (size_t i = 0; i < graph.getters.size(); ++i)
            if (graph.getters[i].length == length && graph.getters[i].field == index) return i;
        graph.getters.emplace_back();
        auto& access = graph.getters.back();
        access.length = length;
        auto& fn = access.body;
        fn.declaring_arguments.assign(n, Type{Kind::I32});
        if (n == 8) fn.declaring_arguments.back() = {Kind::Tuple, length - 7};
        fn.signature = {fn.declaring_arguments.at(index), {}, true};
        decode(fn, method(owner, name, sig, 0x886), 1);
        require(fn.code.size() == 3 && fn.code[0].op == 2 && fn.code[1].op == 0x7b &&
                fn.code[2].op == 0x2a, "unsupported tuple getter IL");

        // The field MemberRef on Tuple<!0,...> must resolve to a private
        // readonly FieldDef with the same VAR, even for equal-width slots.
        Pattern parent{0x15, 0x12, owner, n};
        for (uint32_t i = 0; i < n; ++i) parent.insert(parent.end(), {0x13, i});
        const Pattern type{6, 0x13, index};
        const auto field_name = "m_" + suffix;
        tuple_member(fn.code[1].operand, parent, field_name, type);
        const auto rid = field(owner, field_name, type, 0x21);
        const auto first = tables.get(2, owner & mask, 4);
        require(rid == first + index && core.view().owners.at(0x04000000u | rid) == owner,
                "invalid tuple field layout");
        access.field = rid - first;
        return graph.getters.size() - 1;
    }

#include "vm/typed/linked_tuple_factory_bind.inc"

    void deconstruct(uint32_t owner, uint32_t n) {
        Pattern sig{0x10, n, n + 1, 1};
        const auto tuple_type = receiver(n, 0);
        sig.insert(sig.end(), tuple_type.begin(), tuple_type.end());
        for (uint32_t i = 0; i < n; ++i) sig.insert(sig.end(), {0x10, 0x1e, i});
        auto& fn = graph.unpack;
        fn.method_arguments.assign(n, Type{Kind::I32});
        fn.signature.parameters.assign(n + 1, Type{Kind::ByRef});
        fn.signature.parameters.front() = {Kind::Tuple, n};
        decode(fn, method(owner, "Deconstruct", sig, 0x96), 2);
        graph.targets.resize(fn.code.size());

        // Every out argument must be written once using its exact MVAR.
        // Keep the decoded order because callers can alias two outputs.
        uint32_t written = 0;
        size_t pc = 0;
        const auto next = [&]() -> const typed::Instruction& {
            require(pc < fn.code.size(), "incomplete tuple deconstruction");
            return fn.code[pc++];
        };
        for (uint32_t pos = 0; pos < n; ++pos) {
            const auto& dst = next();
            require(((dst.op >= 3 && dst.op <= 5) || dst.op == 0x0e) && dst.operand && dst.operand <= n &&
                    !(written & (1u << dst.operand)) && next().op == 2, "invalid tuple output address");
            written |= 1u << dst.operand;
            const auto slot = dst.operand - 1;
            for (uint32_t off = 0; off <= slot; off += 7) {
                const auto& call = next();
                require(call.op == 0x6f && call.operand, "expected tuple property call");
                graph.targets.at(pc - 1) = getter(n - off, std::min(slot - off, 7u), call.operand, off);
            }
            const auto& store = next();
            require(store.op == 0x81 && store.operand >> 24 == 27 && spec(store.operand & mask, {0x1e, slot}),
                    "invalid tuple output type");
        }
        require(next().op == 0x2a && pc == fn.code.size(), "invalid tuple return");
    }
};
}  // namespace tuple_read
}  // namespace

const typed::LinkedTupleRead* ManagedCalls::tuple_read(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto found = index_->tuple_reads.find({&source, member});
    return found == index_->tuple_reads.end() ? nullptr : found->second.get();
}

size_t ManagedCalls::bind_tuple_read(const typed::Module& source, uint32_t member, const typed::Call& call) {
    using pair_binding::require;
    const bool unpack = call.builtin == typed::Builtin::TupleDeconstruct;
    const bool factory = typed::LinkedTupleRead::construction(call);
    require(typed::LinkedTupleRead::candidate(call) && call.method >> 24 == 10 &&
            member >> 24 == (unpack || factory ? 43u : 10u), "invalid tuple access member");
    if (unpack || factory) {
        const auto rid = member & tuple_read::mask;
        require(rid && rid <= source.tables.count(43) &&
                source.tables.get(43, rid, 0) == (((call.method & tuple_read::mask) << 1) | 1u),
                "invalid tuple MethodSpec member");
    } else require(member == call.method, "invalid tuple getter member");
    if (const auto* prior = tuple_read(source.image, member)) {
        require(prior->matches(call), "invalid cached tuple access");
        return prior->bytes;
    }
    const auto path = metadata::read_linked_generic_ref(source.pe, source.tables, member);
    const auto assembly = metadata::read_assembly_ref(source.pe, source.tables, path.assembly_ref);
    require(assembly == runtime_identity || assembly == core_identity, "invalid tuple assembly");
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    if (!loaded("System.Private.CoreLib") || (assembly == runtime_identity && !loaded("System.Runtime"))) return 0;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto target = index_->catalog.resolve(from.index, path.assembly_ref, path.type);
    const auto& core = *index_->modules.at(target.module);
    require(core.identity == core_identity && !core.module_init && &core.image != &source.image &&
            (!index_->private_scope || index_->registered_framework.count(&core.image)),
            "invalid tuple implementation image");
    const auto closed = unpack || factory
        ? metadata::close_method_hierarchy(from.pe, from.tables, member, core.pe, core.tables, {}, {}, index_->catalog)
        : metadata::close_instance_hierarchy(from.pe, from.tables, member, core.pe, core.tables, {}, {}, index_->catalog);
    const auto owner = 0x02000000u | target.type_rid;
    require(closed.origin.token == member && closed.origin.mvid == source.image.mvid &&
            closed.target_mvid == core.image.mvid && closed.target_assembly == core.image.assembly_identity &&
            closed.referenced_module == target.module && closed.declaring_module == target.module &&
            closed.hierarchy.size() == 1 && closed.declaring_type == owner, "invalid tuple method closure");
    auto graph = std::make_unique<typed::LinkedTupleRead>();
    graph->member = call.method;
    tuple_read::Binder binder{{core, core.tables, 0, 0}, *graph, index_->catalog};
    if (factory) {
        require(closed.declaring_arguments.empty() && closed.arguments.size() == call.signature.result.token &&
                std::all_of(closed.arguments.begin(), closed.arguments.end(), [](const auto& arg) {
                    return arg.kind == metadata::ElementType::I4 && arg.children.empty();
                }), "invalid tuple factory arguments");
        binder.factory(owner, call);
    } else if (unpack) {
        require(path.type == "System.TupleExtensions" && core.tables.get(2, target.type_rid, 0) == 0x100181 &&
                call.id && call.id <= typed::tuple_limit &&
                closed.declaring_arguments.empty() && closed.arguments.size() == call.id &&
                std::all_of(closed.arguments.begin(), closed.arguments.end(), [](const auto& arg) {
                    return arg.kind == metadata::ElementType::I4 && arg.children.empty();
                }), "invalid tuple deconstruction arguments");
        binder.deconstruct(owner, call.id);
    } else {
        const auto length = call.owner.token;
        require(closed.arguments.empty() && owner == binder.tuple(length) &&
                closed.declaring_arguments.size() == typed::physical_arity(static_cast<uint8_t>(length)),
                "invalid tuple property arguments");
        for (size_t i = 0; i < closed.declaring_arguments.size(); ++i) {
            const auto& arg = closed.declaring_arguments[i];
            require(i == 7 ? arg.kind == metadata::ElementType::GenericInst :
                    arg.kind == metadata::ElementType::I4 && arg.children.empty(),
                    "invalid tuple element type");
        }
        binder.getter(length, call.id);
    }
    require(graph->matches(call) && graph->entry().method->token == closed.method_token,
            "wrong tuple read definition");
    const auto bytes = graph->bytes;
    index_->tuple_reads.emplace(std::make_pair(&source.image, member), std::move(graph));
    return bytes;
}
