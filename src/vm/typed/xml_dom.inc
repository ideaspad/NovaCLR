    // A DOM node shares the LINQ tree links but retains its owner document
    // even while detached. Collections refer to a parent or a bounded selection.
    using DomOp = xml_dom::Op;
    enum DomNodeKind : Id {
        DElement = 1, DAttribute = 2, DCharacters = 3, DCData = 4, DInstruction = 7, DComment = 8,
        DDocument = 9, DFragment = 11, DWhitespace = 13, DSignificant = 14, DDeclarationNode = 17
    };
    [[noreturn]] static void dom_invalid() { throw StorageError{6, "System.InvalidOperationException"}; }
    [[noreturn]] static void dom_bounds() { throw StorageError{6, "System.ArgumentOutOfRangeException"}; }
    Id node_kind(Id id) const { return at(id, DomKind); }
    Id owner_doc(Id id) const { return at(id, DomDocumentId); }
    Text word(Id id) const { return id ? read(id) : Text{}; }
    Id dom_new_document(Id table, Id implementation = 0) {
        using namespace xml_settings;
        if (!table) table = arena_.add({NameTable});
        else arena_.get(table, NameTable);
        if (!implementation) implementation = arena_.add({DomImplementation, {table}});
        const auto doc = make(XDocument);
        put(doc, DomDocumentId, doc);
        put(doc, DomKind, DDocument);
        put(doc, DomTable, table);
        put(doc, DomImpl, implementation);
        return doc;
    }
    Id dom_leaf(Id doc, Id type, Id value, Id label = 0) {
        using namespace xml_settings;
        if (!value) value = str(u"");
        if ((type == DWhitespace || type == DSignificant) && !white(read(value))) invalid();
        const auto tag = type == DComment ? XComment : type == DCData ? XCData :
            type == DFragment ? XDocument : type == DInstruction || type == DDeclarationNode ?
            XProcessingInstruction : XText;
        const auto id = make(tag, value, label);
        put(id, DomDocumentId, doc);
        put(id, DomKind, type);
        return id;
    }
    void update_declaration(Id id, Id version, Id encoding, Id standalone) {
        if (word(version) != u"1.0" || (!word(standalone).empty() && read(standalone) != u"yes" &&
            read(standalone) != u"no")) invalid();
        std::u16string out(u"version=\"1.0\"");
        if (!word(encoding).empty()) {
            append(out, u" encoding=\"");
            append(out, read(encoding));
            append(out, u"\"");
        }
        if (!word(standalone).empty()) {
            append(out, u" standalone=\"");
            append(out, read(standalone));
            append(out, u"\"");
        }
        put(id, Content, str(out));
        put(id, VersionId, version);
        put(id, EncodingId, encoding ? encoding : str(u""));
        put(id, StandaloneId, standalone ? standalone : str(u""));
    }
    Id dom_declaration(Id doc, Id version, Id encoding, Id standalone) {
        const auto id = dom_leaf(doc, DDeclarationNode, 0, str(u"xml"));
        update_declaration(id, version, encoding, standalone);
        return id;
    }
    Text dom_uri(Id id) const {
        if (node_kind(id) != DElement && node_kind(id) != DAttribute) return {};
        const auto key = at(id, Label);
        return node_kind(id) == DAttribute && declaration(key) ? xmlns_uri : uri_of(key);
    }
    Text dom_local(Id id) {
        switch (node_kind(id)) {
        case DDocument: return u"#document";
        case DFragment: return u"#document-fragment";
        case DCharacters: return u"#text";
        case DWhitespace: return u"#whitespace";
        case DSignificant: return u"#significant-whitespace";
        case DCData: return u"#cdata-section";
        case DComment: return u"#comment";
        case DInstruction: case DDeclarationNode: return read(at(id, Label));
        default: return local_name(at(id, Label));
        }
    }
    Id dom_name(Id id, bool qualified) {
        const auto local = dom_local(id);
        const auto prefix = word(at(id, LexicalPrefix));
        if (!qualified || prefix.empty()) return str(local);
        std::u16string result;
        write_name(result, prefix, local);
        return str(result);
    }
    Id new_named(Id doc, Id type, Text prefix, Text local, Text uri) {
        using namespace xml_settings;
        if (local.empty()) invalid();
        if (!prefix.empty()) check(CheckLocal, prefix);
        if (type == DAttribute) {
            if (prefix == u"xml" && uri.empty()) uri = xml_uri;
            if (prefix == u"xmlns" && uri.empty()) uri = xmlns_uri;
            if (prefix.empty() && local == u"xmlns") uri = {};
        }
        const auto label = name(local, space(uri));
        const auto id = make(type == DElement ? XElement : XAttribute, str(u""), label);
        put(id, LexicalPrefix, str(prefix));
        put(id, DomDocumentId, doc);
        put(id, DomKind, type);
        register_name(id, at(doc, DomTable));
        return id;
    }
    Id create_named(Id doc, Id type, Id a, Id b, Id c, size_t count) {
        if (count == 3) return new_named(doc, type, word(a), read(required(b)), word(c));
        Text qname = read(required(a));
        const auto colon = qname.find(u':');
        Text prefix;
        if (colon != Text::npos) {
            prefix = qname.substr(0, colon);
            qname.remove_prefix(colon + 1);
        }
        return new_named(doc, type, prefix, qname, word(b));
    }
    void dom_adopt(Id id, Id doc, unsigned depth = 0) {
        using namespace xml_settings;
        if (depth > max_depth) exhausted();
        put(id, DomDocumentId, doc);
        if (!node_kind(id)) {
            const auto tag = kind(id);
            Id type = tag == XElement ? DElement : tag == XAttribute ? DAttribute : tag == XCData ?
                DCData : tag == XComment ? DComment : tag == XProcessingInstruction ? DInstruction : DCharacters;
            if (type == DCharacters && white(word(at(id, Content))) &&
                (!at(id, Owner) || node_kind(at(id, Owner)) != DAttribute))
                type = preserve_space(id) ? DSignificant : DWhitespace;
            put(id, DomKind, type);
            if (type == DElement && at(id, Head)) put(id, ExplicitEnd, 1);
        }
        if (node_kind(id) == DElement || node_kind(id) == DAttribute) register_name(id, at(doc, DomTable));
        if (node_kind(id) == DAttribute && !at(id, Head)) {
            attach(id, dom_leaf(doc, DCharacters, at(id, Content)));
            return;
        }
        for (Id i = at(id, FirstField); i; i = at(i, NextLink)) dom_adopt(i, doc, depth + 1);
        for (Id i = at(id, Head); i; i = at(i, NextLink)) dom_adopt(i, doc, depth + 1);
    }
    Id dom_clone(Id id, Id doc, bool deep, unsigned depth = 0) {
        if (depth > max_depth) exhausted();
        const auto type = node_kind(id);
        Id copy;
        if (type == DDocument) {
            copy = dom_new_document(at(id, DomTable), at(id, DomImpl));
            doc = copy;
        } else copy = make(kind(id), at(id, Content), at(id, Label));
        put(copy, DomDocumentId, doc);
        put(copy, DomKind, type);
        for (auto slot : {VersionId, EncodingId, StandaloneId, LexicalPrefix, QuoteMark, DomFlags})
            put(copy, slot, at(id, slot));
        if (type == DElement || type == DAttribute) register_name(copy, at(doc, DomTable));
        for (Id i = at(id, FirstField); i; i = at(i, NextLink)) attach(copy, dom_clone(i, doc, true, depth + 1));
        if (deep || type == DAttribute) {
            for (Id i = at(id, Head); i; i = at(i, NextLink)) attach(copy, dom_clone(i, doc, true, depth + 1));
        }
        put(copy, ExplicitEnd, at(id, ExplicitEnd) || at(id, Head));
        return copy;
    }
    void sync_field(Id id) {
        if (!id || node_kind(id) != DAttribute) return;
        std::u16string value;
        for (Id i = at(id, Head); i; i = at(i, NextLink)) append(value, word(at(i, Content)));
        put(id, Content, str(value));
    }
    void dom_text(Id id, Id value) {
        const auto type = node_kind(id);
        if (!value) value = str(u"");
        if (type == DElement || type == DAttribute || type == DFragment) {
            clear(id, false);
            attach(id, dom_leaf(owner_doc(id), DCharacters, value));
            if (type == DAttribute) put(id, Content, value);
            put(id, ExplicitEnd, 1);
            return;
        }
        if (type == DDocument) dom_invalid();
        if ((type == DWhitespace || type == DSignificant) && !white(read(value))) invalid();
        put(id, Content, value);
        sync_field(at(id, Owner));
    }
    Id dom_find(Id id, bool attr, Id name_id, Id uri, bool expanded_name) {
        const auto target = word(name_id);
        for (Id i = at(id, attr ? FirstField : Head); i; i = at(i, NextLink)) {
            if (!attr && node_kind(i) != DElement) continue;
            if (expanded_name ? (dom_local(i) == target && dom_uri(i) == word(uri)) :
                (read(dom_name(i, true)) == target)) return i;
        }
        return 0;
    }
    void dom_load(Id doc, Id source) {
        const auto loaded = parse(read(required(source)), 1, true, true);
        dom_load_tree(doc, loaded, 0);
    }
    void dom_load_tree(Id doc, Id loaded, Id ignored) {
        for (Id i = at(loaded, Head); i;) {
            Id next = at(i, Head);
            if (!next) {
                Id ancestor = i;
                while (ancestor != loaded && !at(ancestor, NextLink)) ancestor = at(ancestor, Owner);
                if (ancestor != loaded) next = at(ancestor, NextLink);
            }
            bool omit = (kind(i) == xml_settings::XComment && (ignored & 1)) ||
                        (kind(i) == xml_settings::XProcessingInstruction && (ignored & 2));
            if (kind(i) == xml_settings::XText && white(word(at(i, Content)))) {
                omit = preserve_space(i) ? (ignored & 8) != 0 : !at(doc, DomFlags) || (ignored & 4);
            }
            if (omit) {
                put(at(i, Owner), ExplicitEnd, 1);
                detach(i);
            }
            i = next;
        }
        clear(doc, false);
        if (const auto decl = at(loaded, DeclarationId))
            attach(doc, dom_declaration(doc, at(decl, VersionId), at(decl, EncodingId), at(decl, StandaloneId)));
        while (const Id i = at(loaded, Head)) {
            detach(i);
            attach(doc, i);
            dom_adopt(i, doc);
        }
    }
    void dom_inner(Id parent, Id value, Id context = 0) {
        const auto doc = owner_doc(parent);
        const auto type = node_kind(parent);
        if (type == DDocument) return dom_load(parent, value);
        if (type != DElement && type != DFragment && type != DAttribute) dom_invalid();
        std::u16string wrapped(u"<wrapper");
        // A fragment inherits namespace declarations, including shadowing.
        std::vector<Text> seen;
        for (Id i = context ? context : parent; i; i = at(i, Owner)) {
            for (Id j = at(i, FirstField); j; j = at(j, NextLink)) {
                if (!declaration(at(j, Label))) continue;
                const auto prefix = dom_local(j);
                if (std::find(seen.begin(), seen.end(), prefix) != seen.end()) continue;
                seen.push_back(prefix);
                append(wrapped, u" ");
                append(wrapped, read(dom_name(j, true)));
                append(wrapped, u"=\"");
                escaped(wrapped, word(at(j, Content)), true);
                append(wrapped, u"\"");
            }
        }
        append(wrapped, u">");
        append(wrapped, word(value));
        append(wrapped, u"</wrapper>");
        clear(parent, false);
        const auto loaded = parse(wrapped, 1, false, true);
        unsigned depth = 0;
        for (Id ancestor = parent; ancestor; ancestor = at(ancestor, Owner)) ++depth;
        ensure_depth(loaded, depth);
        if (type == DAttribute) {
            for (Id i = at(loaded, Head); i; i = at(i, NextLink))
                if (kind(i) != xml_settings::XText) malformed();
            return dom_text(parent, content_of(loaded));
        }
        while (const Id i = at(loaded, Head)) {
            detach(i);
            attach(parent, i);
            dom_adopt(i, doc);
        }
        if (at(parent, Head)) put(parent, ExplicitEnd, 1);
    }
    Id dom_xml(Id id, bool outer, XmlInput input) {
        const auto type = node_kind(id);
        if (type == DAttribute) {
            std::u16string result;
            if (outer) {
                append(result, read(dom_name(id, true)));
                append(result, u"=\"");
            }
            escaped(result, word(at(id, Content)), true);
            if (outer) append(result, u"\"");
            return str(result);
        }
        if (type != DElement && type != DDocument && type != DFragment)
            return outer ? serialize(id, 1) : str(u"");
        if (!outer && !at(id, Head)) return str(u"");
        return emit_xpath(id, 0, outer, input, false);
    }
    Id document_element(Id id) {
        for (Id i = at(id, Head); i; i = at(i, NextLink)) if (node_kind(i) == DElement) return i;
        return 0;
    }
    void ensure_depth(Id id, unsigned depth) {
        if (depth > max_depth) exhausted();
        for (Id i = at(id, Head); i; i = at(i, NextLink)) ensure_depth(i, depth + 1);
    }
    void dom_link(Id parent, Id child, Id before) {
        if (before == child) return;
        if (at(child, Owner)) detach(child);
        if (!before) attach(parent, child);
        else {
            const auto prev = at(before, Prev);
            put(child, Owner, parent);
            put(child, Prev, prev);
            put(child, NextLink, before);
            put(before, Prev, child);
            if (prev) put(prev, NextLink, child);
            else put(parent, node_kind(child) == DAttribute ? FirstField : Head, child);
        }
        if (node_kind(child) != DAttribute) put(parent, ExplicitEnd, 1);
    }
    Id dom_change(DomOp op, Id parent, Id child, Id ref) {
        required(child);
        const auto type = node_kind(parent);
        if (type != DDocument && type != DElement && type != DFragment && type != DAttribute) dom_invalid();
        if (op == DomOp::RemoveChild) {
            if (at(child, Owner) != parent || node_kind(child) == DAttribute) invalid();
            detach(child);
            sync_field(parent);
            return child;
        }
        if (ref && (at(ref, Owner) != parent || node_kind(ref) == DAttribute)) invalid();
        if (owner_doc(parent) != owner_doc(child)) invalid();
        if (ref == child) return child;
        unsigned depth = 0;
        for (Id ancestor = parent; ancestor; ancestor = at(ancestor, Owner)) {
            if (ancestor == child) invalid();
            if (++depth > max_depth) exhausted();
        }
        ensure_depth(child, depth);
        const auto child_type = node_kind(child);
        Id before = 0;
        if (op == DomOp::PrependChild) before = at(parent, Head);
        if (op == DomOp::InsertBefore || op == DomOp::ReplaceChild) before = ref;
        if (op == DomOp::InsertAfter) before = ref ? at(ref, NextLink) : at(parent, Head);
        if (child_type == DFragment) {
            const auto first = at(child, Head);
            while (const auto i = at(child, Head)) dom_change(DomOp::InsertBefore, parent, i, before);
            if (op != DomOp::ReplaceChild) return first;
            return dom_change(DomOp::RemoveChild, parent, required(ref), 0);
        }
        if (child_type == DAttribute || child_type == DDocument ||
            (type == DAttribute && child_type != DCharacters) ||
            (type != DDocument && child_type == DDeclarationNode)) dom_invalid();
        if (type == DDocument) {
            if (child_type == DCharacters || child_type == DCData) dom_invalid();
            if (child_type == DElement) {
                const auto root = document_element(parent);
                if (root && root != child && !(op == DomOp::ReplaceChild && root == ref)) dom_invalid();
            }
            if (child_type == DDeclarationNode && before != at(parent, Head)) dom_invalid();
        }
        if (op == DomOp::ReplaceChild) {
            before = at(required(ref), NextLink);
            detach(ref);
        }
        const auto old_owner = at(child, Owner);
        dom_link(parent, child, before);
        sync_field(old_owner);
        sync_field(parent);
        return op == DomOp::ReplaceChild ? ref : child;
    }
    void dom_normalize(Id parent, unsigned depth = 0) {
        if (depth > max_depth) exhausted();
        for (Id id = at(parent, Head); id; id = at(id, NextLink)) {
            if (node_kind(id) == DElement) dom_normalize(id, depth + 1);
            if (kind(id) != xml_settings::XText) continue;
            std::u16string value(word(at(id, Content)));
            while (at(id, NextLink) && kind(at(id, NextLink)) == xml_settings::XText) {
                const auto next = at(id, NextLink);
                append(value, word(at(next, Content)));
                if (node_kind(next) == DCharacters) put(id, DomKind, DCharacters);
                detach(next);
            }
            put(id, Content, str(value));
        }
        sync_field(parent);
    }
    Id dom_character(DomOp op, Id id, Id a, Id b, Id c) {
        const auto content = word(at(id, Content));
        if (op == DomOp::GetLength) return static_cast<Id>(content.size());
        if (op == DomOp::AppendData) {
            b = a;
            a = static_cast<Id>(content.size());
        }
        if (a > content.size()) dom_bounds();
        const auto tail = content.substr(a);
        if (op == DomOp::SplitText) {
            const auto copy = dom_leaf(owner_doc(id), DCharacters, str(tail));
            put(id, Content, str(content.substr(0, a)));
            if (at(id, Owner)) dom_change(DomOp::InsertAfter, at(id, Owner), copy, id);
            return copy;
        }
        const bool insert = op == DomOp::InsertData || op == DomOp::AppendData;
        if (!insert && b > INT32_MAX) dom_bounds();
        const auto count = insert ? size_t{0} : std::min<size_t>(tail.size(), b);
        if (op == DomOp::Substring) return str(tail.substr(0, count));
        std::u16string value(content.substr(0, a));
        if (op != DomOp::DeleteData) append(value, word(insert ? b : c));
        append(value, tail.substr(count));
        dom_text(id, str(value));
        return 0;
    }
    Id dom_list(Id id, Id collection) {
        const auto slot = collection == xml_settings::DomNodeList ? DomList : DomAttrs;
        if (!at(id, slot)) put(id, slot, arena_.add({collection, {id}}));
        return at(id, slot);
    }
    Id dom_select(Id id, Id path, Id manager, bool single) {
        auto nodes = query(id, read(required(path)), manager);
        if (single) return nodes.empty() ? 0 : nodes.front();
        if (nodes.size() > arena_.selection_budget_) exhausted();
        arena_.selection_budget_ -= nodes.size();
        arena_.selections_.push_back(std::move(nodes));
        return arena_.add({xml_settings::DomNodeList, {id, 3, arena_.selections_.size()}});
    }
    Id dom_list_item(Id collection, Id index, bool count) {
        const auto cells = arena_.get(collection, xml_settings::DomNodeList).fields;
        const auto parent = static_cast<Id>(cells[0]);
        const auto mode = cells[1];
        if (mode == 3) {
            const auto& selected = arena_.selections_[static_cast<size_t>(cells[2] - 1)];
            if (count) return static_cast<Id>(selected.size());
            return index < selected.size() ? selected[index] : 0;
        }
        const auto local = word(static_cast<Id>(cells[2]));
        const auto uri = word(static_cast<Id>(cells[3]));
        Id size = 0;
        for (Id i = at(parent, Head); i; i = mode ? after(i, parent) : at(i, NextLink)) {
            visit_path();
            if (mode) {
                if (node_kind(i) != DElement) continue;
                if (local != u"*" && (mode == 2 ? dom_local(i) : read(dom_name(i, true))) != local) continue;
                if (mode == 2 && uri != u"*" && uri != dom_uri(i)) continue;
            }
            if (!count && size == index) return i;
            ++size;
        }
        return count ? size : 0;
    }
    Id dom_set_field(Id element, Id field_id, DomOp op, Id ref) {
        required(field_id);
        if (node_kind(field_id) != DAttribute || owner_doc(element) != owner_doc(field_id)) invalid();
        const auto owner = at(field_id, Owner);
        if (owner && owner != element) dom_invalid();
        if (ref && at(ref, Owner) != element) invalid();
        const auto existing = find(element, at(field_id, Label), true);
        const bool replace = op == DomOp::SetAttributeNode || op == DomOp::SetNamedItem;
        if (existing == field_id && replace) return field_id;
        Id before = 0;
        if (op == DomOp::Prepend) before = at(element, FirstField);
        if (op == DomOp::InsertBefore) before = ref;
        if (op == DomOp::InsertAfter) before = ref ? at(ref, NextLink) : at(element, FirstField);
        if (existing && existing != field_id) {
            if (replace || before == existing) before = at(existing, NextLink);
            detach(existing);
        }
        dom_link(element, field_id, before);
        return replace && existing ? existing : field_id;
    }
    Id dom_attributes(const Call& call, Id element, Id a, Id b, Id c) {
        using Op = DomOp;
        const auto op = static_cast<Op>(call.id);
        const auto count = call.signature.parameters.size();
        const auto first = count ? call.signature.parameters[0].kind : Kind::Void;
        if (op == Op::RemoveAll || op == Op::RemoveAllAttributes) {
            clear(element, true);
            return 0;
        }
        if (op == Op::Append || op == Op::Prepend || op == Op::InsertBefore || op == Op::InsertAfter ||
            op == Op::SetNamedItem || (op == Op::SetAttributeNode && count == 1))
            return dom_set_field(element, a, op, b);
        if (op == Op::GetCount || first == Kind::I32) {
            Id index = 0;
            for (Id i = at(element, FirstField); i; i = at(i, NextLink), ++index) {
                if (op == Op::GetCount || index != a) continue;
                if (op == Op::RemoveAt || op == Op::RemoveAttributeAt) detach(i);
                return i;
            }
            if (op == Op::GetCount) return index;
            if (op == Op::GetItemOf) throw StorageError{6, "System.IndexOutOfRangeException"};
            return 0;
        }
        if (op == Op::Remove || (op == Op::RemoveAttributeNode && count == 1)) {
            if (!a || at(a, Owner) != element) return 0;
            detach(a);
            return a;
        }
        const bool expanded_name = op == Op::SetAttribute ? count == 3 : count == 2;
        Id attr = dom_find(element, true, a, b, expanded_name);
        switch (op) {
        case Op::GetAttribute: return attr ? at(attr, Content) : str(u"");
        case Op::HasAttribute: return attr != 0;
        case Op::GetAttributeNode: case Op::GetNamedItem: case Op::GetItemOf: return attr;
        case Op::RemoveAttribute: case Op::RemoveAttributeNode: case Op::RemoveNamedItem:
            if (attr) detach(attr);
            return op == Op::RemoveAttribute ? 0 : attr;
        case Op::SetAttribute: case Op::SetAttributeNode:
            if (!attr) {
                attr = create_named(owner_doc(element), DAttribute, a, expanded_name ? b : 0, 0, 2);
                attach(element, attr);
            }
            if (op == Op::SetAttributeNode) return attr;
            dom_text(attr, expanded_name ? c : b);
            return expanded_name ? c : 0;
        default: throw StorageError{3, "invalid DOM attribute operation"};
        }
    }
    Id dom_create_node(Id doc, Id a, Id b, Id c, Id d, const Call& call) {
        if (call.signature.parameters.front().kind == Kind::String) {
            const auto label = read(required(a));
            static constexpr Text names_by_type[] = {
                u"", u"element", u"attribute", u"text", u"cdatasection", u"", u"",
                u"processinginstruction", u"comment", u"document", u"", u"documentfragment",
                u"", u"whitespace", u"significantwhitespace"
            };
            a = 0;
            for (Id i = 1; i < std::size(names_by_type); ++i) {
                const auto keyword = names_by_type[i];
                if (keyword.empty() || keyword.size() != label.size()) continue;
                size_t j = 0;
                for (; j < label.size(); ++j) {
                    auto unit = label[j];
                    if (unit >= u'A' && unit <= u'Z') unit = static_cast<char16_t>(unit + 32);
                    if (unit != keyword[j]) break;
                }
                if (j == label.size()) { a = i; break; }
            }
        }
        switch (a) {
        case DElement: case DAttribute:
            return create_named(doc, a, b, c, d, call.signature.parameters.size() - 1);
        case DDocument: return dom_new_document(at(doc, DomTable), at(doc, DomImpl));
        case DInstruction: return dom_leaf(doc, a, 0, call.signature.parameters.size() == 4 ? c : b);
        case DCharacters: case DCData: case DComment: case DFragment: case DWhitespace: case DSignificant:
            return dom_leaf(doc, a, 0);
        default: invalid();
        }
    }
    Id dom(const Call& call, Id id, Id a, Id b, Id c, Id d, XmlInput input) {
        using namespace xml_settings;
        using Op = DomOp;
        const auto owner = call.owner.token;
        const auto op = static_cast<Op>(call.id);
        const auto count = call.signature.parameters.size();
        if (op == Op::Ctor && owner == DomNodeReader) {
            Call source{};
            source.id = xml_cursor::FromNode;
            source.owner = {Kind::XmlSettings, XNode};
            return static_cast<Id>(reader(source, required(a), 0, 0, 0, input));
        }
        if (op == Op::Ctor) {
            if (count) required(a);
            if (owner == DomImplementation)
                return arena_.add({DomImplementation, {a ? a : arena_.add({NameTable})}});
            return dom_new_document(a);
        }
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (op == Op::CreateDocument) {
            const auto table = static_cast<Id>(arena_.get(id, DomImplementation).fields[0]);
            return dom_new_document(table, id);
        }
        if (op == Op::HasFeature || op == Op::Supports) {
            const auto feature = word(a);
            return feature.size() == 3 && (feature[0] == u'x' || feature[0] == u'X') &&
                (feature[1] == u'm' || feature[1] == u'M') && (feature[2] == u'l' || feature[2] == u'L') &&
                (!b || read(b) == u"1.0" || read(b) == u"2.0");
        }
        if (owner == DomNodeList) return dom_list_item(id, a, op == Op::GetCount);
        if (owner == DomNamedNodeMap || owner == DomAttributeCollection) {
            const auto element = static_cast<Id>(arena_.get(id, DomAttributeCollection).fields[0]);
            return dom_attributes(call, element, a, b, c);
        }
        const auto type = node_kind(id);
        const auto doc = owner_doc(id);
        if (!type || !doc) throw StorageError{3, "invalid DOM node handle"};
        switch (op) {
        case Op::CreateNode: return dom_create_node(doc, a, b, c, d, call);
        case Op::LoadReader: {
            Id table = 0, base = 0, ignored = 0;
            const auto loaded = Cursor(*this, input, required(a)).snapshot(table, base, ignored);
            dom_load_tree(doc, loaded, ignored);
            return 0;
        }
        case Op::ReadNode: return Cursor(*this, input, required(a)).read_dom_node(doc);
        case Op::Save:
            if (!document_element(doc)) dom_invalid();
            return emit_xpath(id, required(a), true, input, false);
        case Op::Navigator: {
            auto cursor = position(id, at(doc, DomTable));
            cursor.fields[Linq] = 2;
            return arena_.add(cursor);
        }
        case Op::Write: case Op::WriteContents:
            return emit_xpath(id, required(a), op == Op::Write, input, false);
        case Op::GetName: case Op::GetLocalName: return dom_name(id, op == Op::GetName);
        case Op::GetNamespaceURI: return str(dom_uri(id));
        case Op::GetPrefix: return str(word(at(id, LexicalPrefix)));
        case Op::SetPrefix:
            if (type != DElement && type != DAttribute) invalid();
            if (!word(a).empty()) check(CheckLocal, read(a));
            put(id, LexicalPrefix, a ? a : str(u""));
            return 0;
        case Op::GetBaseURI: return str(u"");
        case Op::GetNodeType: return type;
        case Op::GetImplementation: return at(doc, DomImpl);
        case Op::GetNameTable: return at(doc, DomTable);
        case Op::GetIsReadOnly: return 0;
        case Op::GetSpecified: return 1;
        case Op::GetIsEmpty: return !at(id, Head) && !at(id, ExplicitEnd);
        case Op::SetIsEmpty:
            if (a) clear(id, false);
            put(id, ExplicitEnd, !a);
            return 0;
        case Op::GetPreserveWhitespace: return at(doc, DomFlags);
        case Op::SetPreserveWhitespace: put(doc, DomFlags, a); return 0;
        case Op::GetDocumentElement: return document_element(doc);
        case Op::GetOwnerDocument: return type == DDocument ? 0 : doc;
        case Op::GetOwnerElement: return at(id, Owner);
        case Op::GetParentNode: return type == DAttribute ? 0 : at(id, Owner);
        case Op::GetFirstChild: return at(id, Head);
        case Op::GetLastChild: return at(id, Tail);
        case Op::GetNextSibling: return type == DAttribute ? 0 : at(id, NextLink);
        case Op::GetPreviousSibling: return type == DAttribute ? 0 : at(id, Prev);
        case Op::GetPreviousText:
            return is_text(id) && is_text(at(id, Prev)) ? at(id, Prev) : 0;
        case Op::GetHasChildNodes: return at(id, Head) != 0;
        case Op::GetHasAttributes: return at(id, FirstField) != 0;
        case Op::GetChildNodes: return dom_list(id, DomNodeList);
        case Op::GetAttributes: return type == DElement ? dom_list(id, DomAttributeCollection) : 0;
        case Op::GetValue: case Op::GetData:
            return type == DElement || type == DDocument || type == DFragment ? 0 : at(id, Content);
        case Op::GetInnerText:
            if (type == DElement || type == DDocument || type == DFragment) return path_value(id);
            return at(id, Content);
        case Op::SetValue:
            if (type == DElement || type == DDocument || type == DFragment) dom_invalid();
            [[fallthrough]];
        case Op::SetData: case Op::SetInnerText: dom_text(id, a); return 0;
        case Op::GetInnerXml: case Op::GetOuterXml: return dom_xml(id, op == Op::GetOuterXml, input);
        case Op::SetInnerXml: dom_inner(id, a); return 0;
        case Op::GetItem: return dom_find(id, false, a, b, count == 2);
        case Op::GetNamespaceOfPrefix: {
            const auto ns = lookup(id, word(a));
            return ns ? at(ns, Content) : str(u"");
        }
        case Op::GetPrefixOfNamespace: {
            const auto prefix = prefix_for(id, space(word(a)));
            return prefix ? prefix : str(u"");
        }
        case Op::GetElementsByTagName: return arena_.add({DomNodeList, {id, count, a, b}});
        case Op::SelectNodes: case Op::SelectSingleNode:
            return dom_select(id, a, b, op == Op::SelectSingleNode);
        case Op::CreateDocumentFragment: return dom_leaf(doc, DFragment, 0);
        case Op::CreateElement: case Op::CreateAttribute:
            return create_named(doc, op == Op::CreateElement ? DElement : DAttribute, a, b, c, count);
        case Op::CreateTextNode: return dom_leaf(doc, DCharacters, a);
        case Op::CreateCDataSection: return dom_leaf(doc, DCData, a);
        case Op::CreateComment: return dom_leaf(doc, DComment, a);
        case Op::CreateWhitespace: return dom_leaf(doc, DWhitespace, a);
        case Op::CreateSignificantWhitespace: return dom_leaf(doc, DSignificant, a);
        case Op::CreateProcessingInstruction: return dom_leaf(doc, DInstruction, b, required(a));
        case Op::CreateXmlDeclaration: return dom_declaration(doc, a, b, c);
        case Op::GetTarget: return at(id, Label);
        case Op::GetVersion: return at(id, VersionId);
        case Op::GetEncoding: return at(id, EncodingId);
        case Op::GetStandalone: return at(id, StandaloneId);
        case Op::SetEncoding: case Op::SetStandalone:
            update_declaration(id, at(id, VersionId), op == Op::SetEncoding ? a : at(id, EncodingId),
                               op == Op::SetStandalone ? a : at(id, StandaloneId));
            return 0;
        case Op::Load:
            a = input.readers.invoke(required(a), io_record::End, strings_, input.chars, 0, 0, 0);
            [[fallthrough]];
        case Op::LoadXml: dom_load(doc, a); return 0;
        case Op::ImportNode:
            if (node_kind(required(a)) == DDocument) dom_invalid();
            return dom_clone(a, doc, b != 0);
        case Op::Clone: case Op::CloneNode: return dom_clone(id, doc, op == Op::Clone || a);
        case Op::RemoveAll: {
            const auto expanded_end = at(id, ExplicitEnd) || at(id, Head);
            clear(id, true);
            clear(id, false);
            put(id, ExplicitEnd, expanded_end);
            sync_field(id);
            return 0;
        }
        case Op::Normalize: dom_normalize(id); return 0;
        case Op::AppendChild: case Op::PrependChild: case Op::InsertBefore:
        case Op::InsertAfter: case Op::ReplaceChild: case Op::RemoveChild:
            return dom_change(op, id, a, b);
        case Op::AppendData: case Op::DeleteData: case Op::InsertData: case Op::ReplaceData:
        case Op::Substring: case Op::SplitText: case Op::GetLength:
            return dom_character(op, id, a, b, c);
        default: return dom_attributes(call, id, a, b, c);
        }
    }
    // Edits belong to the underlying XmlDocument. Read-only XPathDocument
    // and LINQ navigators never enter the DOM mutation path.
    void edit_xpath(Record& state, PathOp op, Id a, Id b, Id c, Id d) {
        using Op = PathOp;
        if (field(state, Linq) != 2) throw StorageError{6, "System.NotSupportedException"};
        if (field(state, OnNamespace)) dom_invalid();
        const auto node = field(state, Here);
        const auto doc = owner_doc(node);
        const auto type = node_kind(node);
        if (op == Op::SetValue) {
            dom_text(node, required(a));
            return;
        }
        if (op == Op::SetInner) return dom_inner(node, a);
        const auto parent = at(node, Owner);
        if (op == Op::DeleteSelf) {
            if (!parent) dom_invalid();
            detach(node);
            move_position(state, parent);
            return;
        }
        if (op == Op::CreateAttribute) {
            if (type != DElement) dom_invalid();
            const auto attr = create_named(doc, DAttribute, a, b, c, 3);
            if (find(node, at(attr, Label), true)) malformed();
            dom_text(attr, d);
            attach(node, attr);
            return;
        }
        const bool child = op == Op::AppendXml || op == Op::PrependXml ||
                           op == Op::AppendElement || op == Op::PrependElement;
        const auto container = child ? node : parent;
        if (!container || (!child && type == DAttribute)) dom_invalid();
        Id value = 0;
        if (op == Op::AppendElement || op == Op::PrependElement || op == Op::BeforeElement ||
            op == Op::AfterElement) {
            value = create_named(doc, DElement, a, b, c, 3);
            if (!word(d).empty()) dom_text(value, d);
        } else {
            value = dom_leaf(doc, DFragment, 0);
            dom_inner(value, required(a), container);
        }
        if (child) {
            const bool append_last = op == Op::AppendXml || op == Op::AppendElement;
            dom_change(append_last ? DomOp::AppendChild : DomOp::PrependChild, container, value, 0);
        } else if (op == Op::ReplaceXml) {
            const auto first = at(value, Head);
            if (!first) dom_invalid();
            dom_change(DomOp::ReplaceChild, container, value, node);
            move_position(state, first);
        } else {
            const bool before = op == Op::BeforeXml || op == Op::BeforeElement;
            dom_change(before ? DomOp::InsertBefore : DomOp::InsertAfter, container, value, node);
        }
    }
