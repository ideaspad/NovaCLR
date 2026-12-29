const typed::LinkedValueArray* ManagedCalls::value_array(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto found = index_->value_array_sites.find({&source, member});
    return found == index_->value_array_sites.end() ? nullptr : found->second;
}

size_t ManagedCalls::bind_value_array(const typed::Module& source, uint32_t member, const typed::Call& call) {
    const bool reliable = typed::constrained_array_copy(call);
    const bool instance_copy = typed::array_copy_to(call);
    const bool copy = call.builtin == typed::Builtin::ArrayCopy || reliable;
    const char* transfer = instance_copy ? "CopyTo" : reliable ? "ConstrainedCopy" : copy ? "Copy" : "Clear";
    const auto* query = typed::array_dimension_method(call);
    if (sizeof(uintptr_t) != 8 || (!query && !copy && !instance_copy && call.builtin != typed::Builtin::ArrayClear)) return 0;
    if (const auto* entry = value_array(source.image, member)) return entry->bytes();
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) ||
        ref.type != "System.Array" || ref.name != (query ? query : transfer) ||
        call.method != member || call.signature.instance != (query || instance_copy) ||
        &source.pe.bytes() != &source.image.bytes)
        throw ParseError{3, 0, "invalid value array source"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") ||
        (ref.assembly == runtime_identity && !index.catalog.has_simple_name("System.Runtime"))) return 0;
    if (!index.by_image.count(&source.image)) throw ParseError{3, 0, "unregistered value array source"};
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init)
        throw ParseError{4, 0, "invalid value array dependency"};
    const auto resolved = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                              core.signatures(), index.catalog);
    if (resolved.referenced_module != target.module || resolved.declaring_module != target.module ||
        resolved.hierarchy.size() != 1 || resolved.declaring_type != (0x02000000u | target.type_rid) ||
        resolved.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid value array declaration"};
    const auto& method = core.image.methods.at((resolved.method_token & 0xffffffu) - 1);
    if (method.token != resolved.method_token || method.type != ref.type || method.name != ref.name ||
        method.parameter_count != call.signature.parameters.size() || core.needs_init(method))
        throw ParseError{5, 0, "unsupported value array entry"};
    auto& graph = index.value_array_entries[&method];
    if (!graph) graph = std::make_unique<typed::LinkedValueArray>(core.view(), method);
    const auto entry = index.value_array_sites.emplace(std::make_pair(&source.image, member), graph.get());
    if (entry.first->second != graph.get()) throw ParseError{4, 0, "conflicting value array entry"};
    return graph->bytes();
}
