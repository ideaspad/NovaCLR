    // Each reader holds arena IDs, not references into the reallocating arena.
    // A TextReader is consumed on first Read. Navigation then uses the same
    // bounded tree as XElement.Parse. This is not a streaming parser.
    class Cursor {
        enum Index : size_t {
            Source, Options, RootId, Current, Node, Level, Mode, Attr, AttrValue, Names,
            Base, FromTree, Dtd, Normal, SpacePolicy, NamespaceAware, EntityMode, ReaderFlags,
            PartOffset, ActiveRead, BitBuffer, BitCount, Padding, OuterReader
        };
        enum State : Id { Initial, Interactive, Error, Eof, Closed };
        enum NodeKind : Id {
            None = 0, Element = 1, Attribute = 2, Characters = 3, CData = 4,
            Instruction = 7, Comment = 8, Whitespace = 13, Significant = 14, EndElement = 15, DeclarationNode = 17
        };
        Tree& t_;
        XmlInput io_;
        Id id_;

        Record& self() { return t_.arena_.values_[id_ - 1]; }
        Id get(Index index) { return static_cast<Id>(self().fields[index]); }
        void set(Index index, Id value) { self().fields[index] = value; }
        bool dom_reader() { return get(FromTree) && get(RootId) && at(get(RootId), DomKind); }
        bool legacy() { return self().owner == xml_settings::XmlTextReader; }
        uint64_t option(size_t index) { return t_.arena_.get(get(Options), xml_settings::Reader).fields[index]; }
        Id quotas() {
            const auto& sources = t_.arena_.sources_;
            return id_ && id_ <= sources.size() ? sources[id_ - 1].quotas : 0;
        }
        Id name_table() {
            const auto table = get(Names);
            const auto quota = quotas();
            if (!quota) return table;
            auto& metadata = t_.arena_.get(table, xml_settings::NameTable).fields;
            if (metadata[22]) return table;
            const auto limit = t_.arena_.get(quota, xml_settings::Quotas).fields[4];
            if (limit < xml_uri.size() + xmlns_uri.size() + 3 + 5 + 26) malformed();
            metadata[22] = limit;
            const auto add = [&](Text item) { t_.arena_.atom(table, t_.str(item), true, t_.strings_); };
            add(u"xml");
            add(u"xmlns");
            add(xml_uri);
            add(xmlns_uri);
            for (char16_t ch = u'a'; ch <= u'z'; ++ch) add(Text(&ch, 1));
            return table;
        }
        Id atom(Text input) {
            return t_.arena_.atom(name_table(), t_.str(input), true, t_.strings_);
        }
        Id intern(Id input) { return t_.arena_.atom(name_table(), input, true, t_.strings_); }
        Id empty() { return t_.str(u""); }
        Text read(Id id) const { return t_.read(id); }
        Id at(Id id, Slot slot) const { return t_.at(id, slot); }
        Id node() { return get(Attr) ? (get(AttrValue) ? Characters : Attribute) : get(Node); }
        Id current() { return get(Attr) ? get(Attr) : get(Current); }
        Id level() { return get(Level) + (get(Attr) ? (get(AttrValue) ? 2 : 1) : 0); }
        bool is_empty() {
            return node() == Element && !at(current(), Head) && !at(current(), ExplicitEnd);
        }
        [[noreturn]] static void wrong_state() { throw StorageError{6, "System.InvalidOperationException"}; }
        [[noreturn]] static void outside() { throw StorageError{6, "System.ArgumentOutOfRangeException"}; }
        static bool characters(Id type) {
            return type == Characters || type == CData || type == Whitespace || type == Significant;
        }
        bool has_value() {
            const Id type = node();
            return characters(type) || type == Comment || type == Instruction || type == Attribute ||
                   type == DeclarationNode;
        }
        Id value() {
            if (!has_value()) return empty();
            const auto id = at(current(), Content);
            if (get(ActiveRead) == xml_cursor::CharChunk)
                return t_.str(read(id).substr(get(PartOffset)));
            return id;
        }
        bool to_base() {
            if (!get(Attr)) return false;
            set(Attr, 0);
            set(AttrValue, 0);
            return true;
        }
        bool finish(State state) {
            to_base();
            set(Mode, state);
            set(Level, 0);
            set(Current, 0);
            set(Node, None);
            return false;
        }
        Id scope_element() {
            const Id id = get(Current);
            if (!id) return 0;
            return t_.kind(id) == xml_settings::XElement ? id : at(id, Owner);
        }
        Id inherited(Text key) {
            for (Id parent = scope_element(); parent; parent = at(parent, Owner)) {
                for (Id field = at(parent, FirstField); field; field = at(field, NextLink)) {
                    const auto label = at(field, Label);
                    if (t_.uri_of(label) == xml_uri && t_.local_name(label) == key) return at(field, Content);
                }
            }
            return empty();
        }
        Id space_mode() {
            const auto mode = read(inherited(u"space"));
            return mode == u"preserve" ? 2 : mode == u"default" ? 1 : 0;
        }
        Text prefix(Id id) {
            if ((!get(FromTree) || at(id, DomKind)) && at(id, LexicalPrefix))
                return read(at(id, LexicalPrefix));
            return t_.prefix_text(id, at(id, Label));
        }
        Text uri(Id id) {
            const auto label = at(id, Label);
            if (t_.kind(id) == xml_settings::XAttribute && t_.declaration(label)) return xmlns_uri;
            return t_.uri_of(label);
        }
        Id qualified(Id id) {
            const auto p = prefix(id);
            const auto local = t_.local_name(at(id, Label));
            if (p.empty()) return atom(local);
            std::u16string out;
            write_name(out, p, local);
            return atom(out);
        }
        bool matches(Id id, Id name_id, Id uri_id, size_t count) {
            if (!count) return true;
            if (!name_id) return false;
            if (count == 1) return read(qualified(id)) == read(name_id);
            return t_.local_name(at(id, Label)) == read(name_id) &&
                   uri(id) == (uri_id ? read(uri_id) : Text{});
        }
        Id name_part(Id op) {
            const auto type = node();
            const auto id = current();
            if (type == DeclarationNode && (op == xml_cursor::LocalName || op == xml_cursor::Qualified))
                return atom(u"xml");
            if (type == Instruction && (op == xml_cursor::LocalName || op == xml_cursor::Qualified))
                return intern(at(id, Label));
            if (type != Element && type != EndElement && type != Attribute) return empty();
            if (op == xml_cursor::Qualified) return qualified(id);
            if (op == xml_cursor::Namespace) return atom(uri(id));
            if (op == xml_cursor::Prefix) return atom(prefix(id));
            return intern(at(at(id, Label), Content));
        }
        bool visible(Id field) {
            if (!(get(ReaderFlags) & 1u)) return true;
            const auto key = at(field, Label);
            if (!t_.declaration(key)) return true;
            const auto element = at(field, Owner);
            if (element == get(RootId)) return true;
            for (Id p = at(element, Owner); p; p = at(p, Owner)) {
                const auto ancestor = t_.find(p, key, true);
                if (ancestor) return read(at(ancestor, Content)) != read(at(field, Content));
            }
            return true;
        }
        Id first_attr() {
            if (get(Node) != Element && get(Node) != DeclarationNode) return 0;
            Id field = at(get(Current), FirstField);
            while (field && !visible(field)) field = at(field, NextLink);
            return field;
        }
        Id next_attr(Id id) {
            if (!id) return first_attr();
            do { id = at(id, NextLink); } while (id && !visible(id));
            return id;
        }
        Id attribute(Id op, Id a, Id b, size_t count) {
            const bool by_index = op == xml_cursor::AttributeByIndex || op == xml_cursor::ToIndex;
            if (!by_index) required(a);
            Id index = 0;
            for (Id i = first_attr(); i; i = next_attr(i)) {
                if (by_index ? index == a : matches(i, a, b, count)) return i;
                ++index;
            }
            if (by_index) outside();
            return 0;
        }
        bool select(Id field) {
            if (!field) return false;
            reset_part();
            set(Attr, field);
            set(AttrValue, 0);
            return true;
        }
        Id load() {
            if (get(FromTree) || get(OuterReader)) return get(RootId);
            if (!get(NamespaceAware) || option(6) != 2 || option(12)) unsupported_tree();
            const Id source = io_.readers.invoke(get(Source), io_record::End, t_.strings_, io_.chars, 0, 0, 0);
            const auto input = read(source);
            if (option(11) && input.size() > option(11)) malformed();
            const auto quota = quotas();
            const auto bytes = quota ? t_.arena_.get(quota, xml_settings::Quotas).fields[3] : 0;
            return t_.parse(input, 1, true, !get(Dtd), static_cast<size_t>(bytes));
        }
        bool visit(Id id, Id depth, bool end = false) {
            using namespace xml_settings;
            if (depth > max_depth) exhausted();
            if (id_ <= t_.arena_.sources_.size()) {
                const auto quota = t_.arena_.sources_[id_ - 1].quotas;
                if (quota && t_.kind(id) == XElement && depth >= t_.arena_.get(quota, Quotas).fields[0])
                    malformed();
            }
            set(Current, id);
            set(Level, depth);
            switch (t_.kind(id)) {
            case XElement:
                set(Node, end ? EndElement : Element);
                // Text dictionary readers materialize the name table only on name access.
                if (!end && !quotas()) {
                    intern(at(at(id, Label), Content));
                    for (auto i = at(id, FirstField); i; i = at(i, NextLink))
                        intern(at(at(i, Label), Content));
                }
                break;
            case XText: {
                const auto input = read(at(id, Content));
                Id type = Characters;
                if ((!get(FromTree) || (at(id, Owner) && t_.kind(at(id, Owner)) == XDocument)) &&
                    std::all_of(input.begin(), input.end(), whitespace))
                    type = space_mode() == 2 ? Significant : Whitespace;
                set(Node, type);
                break;
            }
            case XCData: set(Node, CData); break;
            case XComment: set(Node, Comment); break;
            case XDeclaration: set(Node, DeclarationNode); break;
            case XProcessingInstruction: set(Node, Instruction); break;
            default: unsupported_tree();
            }
            return true;
        }
        bool step(bool skip) {
            to_base();
            if (get(Mode) == Initial) {
                const auto root = load();
                set(RootId, root);
                set(Mode, Interactive);
                if (!get(FromTree) && at(root, DeclarationId)) return visit(at(root, DeclarationId), 0);
                const auto first = t_.kind(root) == xml_settings::XDocument ? at(root, Head) : root;
                return first ? visit(first, 0) : finish(Eof);
            }
            if (get(Mode) != Interactive) return false;
            if (get(Node) == DeclarationNode) {
                const auto first = at(get(RootId), Head);
                return first ? visit(first, 0) : finish(Eof);
            }
            const Id id = current(), depth = level();
            if (!skip && node() == Element && !is_empty()) {
                const auto first = at(id, Head);
                return first ? visit(first, depth + 1) : visit(id, depth, true);
            }
            if (id == get(RootId)) return finish(Eof);
            const auto sibling = at(id, NextLink);
            if (sibling) return visit(sibling, depth);
            return depth ? visit(at(id, Owner), depth - 1, true) : finish(Eof);
        }
        // A subtree shares the parent's document, but exposes a local depth.
        // Source stores the depth offset instead of a TextReader in this mode.
        void sync_outer(bool closing) {
            if (!get(OuterReader)) return;
            Id id = id_, item = get(Current), type = get(Node), depth = get(Level);
            if (closing) {
                item = get(RootId);
                type = at(item, Head) || at(item, ExplicitEnd) ? EndElement : Element;
                depth = 0;
            }
            while (true) {
                auto& child = t_.arena_.values_[id - 1].fields;
                const auto parent = static_cast<Id>(child[OuterReader]);
                if (!parent) break;
                if (parent >= id) throw StorageError{3, "invalid XML reader ancestry"};
                depth += static_cast<Id>(child[Source]);
                auto& outer = t_.arena_.values_[parent - 1].fields;
                if (outer[Mode] != Interactive) break;
                outer[Current] = item;
                outer[Node] = type;
                outer[Level] = depth;
                outer[Attr] = outer[AttrValue] = 0;
                id = parent;
            }
        }
        Id subtree() {
            if (node() != Element) wrong_state();
            Record child{xml_settings::XmlReader};
            child.fields[Source] = level();
            child.fields[OuterReader] = id_;
            child.fields[RootId] = current();
            for (const auto i : {Options, Names, Base, FromTree, Dtd, Normal, SpacePolicy,
                                 NamespaceAware, EntityMode, ReaderFlags}) child.fields[i] = get(i);
            return t_.arena_.add(child);
        }
        bool advance(bool skip = false) {
            try {
                while (step(skip)) {
                    skip = false;
                    if (node() == Comment && option(3)) continue;
                    if (node() == Instruction && option(4)) continue;
                    if (node() == Whitespace && (option(5) || get(SpacePolicy))) continue;
                    if (node() == Significant && get(SpacePolicy) == 2) continue;
                    sync_outer(false);
                    return true;
                }
                return false;
            } catch (const StorageError& error) {
                if (error.status == 6) finish(Error);
                throw;
            }
        }
        Id content() {
            to_base();
            while (node() == None || node() == DeclarationNode || node() == Comment || node() == Instruction ||
                   node() == Whitespace || node() == Significant)
                if (!advance()) break;
            return node();
        }
        bool search(Id op, Id a, Id b, size_t count) {
            if (read(required(a)).empty()) invalid();
            if (count == 2) required(b);
            if (op == xml_cursor::Following) {
                while (advance()) if (node() == Element && matches(current(), a, b, count)) return true;
                return false;
            }
            to_base();
            const auto start_depth = level();
            if (op == xml_cursor::Descendant) {
                const bool initial = get(Mode) == Initial;
                if (!initial && (node() != Element || is_empty())) return false;
                while (advance() && (initial || level() > start_depth))
                    if (node() == Element && matches(current(), a, b, count)) return true;
                return false;
            }
            while (advance(true) && level() >= start_depth && node() != EndElement)
                if (node() == Element && matches(current(), a, b, count)) return true;
            return false;
        }
        Id text_content(bool skip_markup) {
            std::u16string out;
            while (characters(node()) || (skip_markup && (node() == Comment || node() == Instruction))) {
                if (characters(node())) append(out, read(value()));
                if (!advance()) break;
            }
            return t_.str(out);
        }
        Id string_value() {
            if (get(Mode) != Interactive) return empty();
            to_base();
            if (node() == Element && (is_empty() || !advance())) return empty();
            return text_content(false);
        }
        Id content_value() {
            if (node() == Attribute) return value();
            if (node() == None || node() == Element) wrong_state();
            if (get(AttrValue)) return value();
            return text_content(true);
        }
        Id element_value(Id a, Id b, size_t count, bool classic) {
            if (classic) content();
            if (node() != Element || !matches(current(), a, b, count)) {
                if (classic || count) malformed();
                wrong_state();
            }
            const bool short_tag = is_empty();
            advance();
            if (short_tag) return empty();
            const auto result = text_content(!classic);
            if (node() != EndElement) malformed();
            advance();
            return result;
        }
        uint64_t number(Id op, Id a, Id b, size_t count) {
            const bool element = op >= xml_cursor::NumericElement;
            const auto tag = op - (element ? xml_cursor::NumericElement : xml_cursor::Numeric);
            bool advance_after = false;
            if (element) {
                if (node() != Element || !matches(current(), a, b, count)) {
                    if (count) malformed();
                    wrong_state();
                }
                advance_after = !is_empty();
                advance();
            }
            const Id input = !element ? content_value() : advance_after ? text_content(true) : empty();
            if (advance_after && node() != EndElement) malformed();
            Call conversion{};
            conversion.id = xml_value_base + (tag << 8) + text;
            const ConvertArgument arg{{Kind::String, input}, 0, 0};
            try {
                const auto result = convert_value(conversion, &arg, t_.strings_, io_.bytes, io_.chars,
                                                  io_.storage, io_.decimals).bits;
                if (advance_after) advance();
                return result;
            } catch (const StorageError& error) {
                if (error.status == 6 && (!element || !read(input).empty())) malformed();
                throw;
            }
        }
        void reset_part() {
            set(PartOffset, 0);
            set(ActiveRead, 0);
            set(BitBuffer, 0);
            set(BitCount, 0);
            set(Padding, 0);
        }
        void bounds(Id buffer, Id index, Id count, bool chars) {
            required(buffer);
            const Id length = chars ? io_.chars.size(buffer) : io_.bytes.size(buffer);
            if (index > length || count > length - index) outside();
        }
        Id character_chunk(Id buffer, Id index, Id count) {
            if (legacy() || get(FromTree)) throw StorageError{6, "System.NotSupportedException"};
            if (!has_value()) wrong_state();
            bounds(buffer, index, count, true);
            if (get(ActiveRead) && get(ActiveRead) != xml_cursor::CharChunk) wrong_state();
            set(ActiveRead, xml_cursor::CharChunk);
            const auto input = read(at(current(), Content)).substr(get(PartOffset));
            auto length = std::min(count, static_cast<Id>(input.size()));
            if (length && length < input.size() && pair(input[length - 1], input[length])) {
                if (length == 1) malformed();
                --length;
            }
            if (length) io_.chars.copy(buffer, index, input.substr(0, length));
            set(PartOffset, get(PartOffset) + length);
            return length;
        }
        static Id binary_digit(char16_t unit, bool hex) {
            if (hex) {
                if (unit >= u'0' && unit <= u'9') return unit - u'0';
                if (unit >= u'A' && unit <= u'F') return unit - u'A' + 10;
                if (unit >= u'a' && unit <= u'f') return unit - u'a' + 10;
            } else {
                if (unit >= u'A' && unit <= u'Z') return unit - u'A';
                if (unit >= u'a' && unit <= u'z') return unit - u'a' + 26;
                if (unit >= u'0' && unit <= u'9') return unit - u'0' + 52;
                if (unit == u'+') return 62;
                if (unit == u'/') return 63;
            }
            malformed();
        }
        // Incremental XML content decoders retain at most one partial output
        // byte. A full destination leaves the reader on the contributing node.
        Id binary_chunk(Id op, Id buffer, Id index, Id count) {
            if (get(FromTree) && !dom_reader()) throw StorageError{6, "System.NotSupportedException"};
            bounds(buffer, index, count, false);
            if (!count || get(Mode) != Interactive) return 0;
            const bool element = op == xml_cursor::ElementBase64 || op == xml_cursor::ElementBinHex;
            const bool hex = op == xml_cursor::ContentBinHex || op == xml_cursor::ElementBinHex;
            if (get(ActiveRead) && get(ActiveRead) != op) wrong_state();
            if (!get(ActiveRead)) {
                if (element) {
                    if (node() != Element) wrong_state();
                    const bool short_tag = is_empty();
                    advance();
                    if (short_tag) return 0;
                } else if (node() == Element) wrong_state();
                set(ActiveRead, op);
            }
            Id used = 0;
            while (get(Mode) == Interactive) {
                if (node() == Comment || node() == Instruction) {
                    advance();
                    continue;
                }
                if (node() != Attribute && !characters(node())) break;
                const auto input = read(at(current(), Content));
                for (Id i = get(PartOffset); i < input.size(); ++i) {
                    const auto unit = input[i];
                    set(PartOffset, i + 1);
                    if (whitespace(unit)) continue;
                    if (!hex && unit == u'=') {
                        set(Padding, get(Padding) + 1);
                        if (get(Padding) > 2) malformed();
                        continue;
                    }
                    if (get(Padding)) malformed();
                    const Id width = hex ? 4 : 6;
                    const auto bits = get(BitCount) + width;
                    const auto value_bits = (get(BitBuffer) << width) | binary_digit(unit, hex);
                    if (bits < 8) {
                        set(BitCount, bits);
                        set(BitBuffer, value_bits);
                    } else {
                        const auto rest = bits - 8;
                        io_.bytes.write(buffer, index + used, static_cast<uint8_t>(value_bits >> rest));
                        set(BitCount, rest);
                        set(BitBuffer, value_bits & ((1u << rest) - 1));
                        if (++used == count) return used;
                    }
                }
                if (get(Attr)) break;
                set(PartOffset, 0);
                advance();
            }
            if (element && node() != EndElement) malformed();
            if (hex ? get(BitCount) != 0 : get(BitCount) != 2u * get(Padding)) malformed();
            if (!used) {
                reset_part();
                if (element) advance();
            }
            return used;
        }
        Id markup(bool outer) {
            std::u16string out;
            if (node() == Attribute) {
                if (outer) {
                    append(out, read(qualified(current())));
                    append(out, u"=\"");
                }
                escaped(out, read(value()), true);
                if (outer) append(out, u"\"");
            } else if (node() == Element) {
                if (outer) t_.render(out, current(), {}, false, 0);
                else for (auto i = at(current(), Head); i; i = at(i, NextLink))
                    t_.render(out, i, {}, false, 0);
                advance(true);
            } else if (get(Mode) == Interactive) advance();
            return t_.str(out);
        }
        Id open(const Call& call, Id receiver, Id a, Id b, Id c) {
            using namespace xml_settings;
            const bool from_tree = call.id == xml_cursor::FromNode;
            const bool text_source = call.id == xml_cursor::Ctor;
            Id source = 0, table = 0, base = empty();
            auto settings = t_.arena_.defaults(Reader, t_.strings_);
            if (from_tree) {
                if (!xml_tree::node(t_.kind(receiver))) throw StorageError{3, "invalid reader source"};
                if (a & ~1u) unsupported_tree();
            } else if (text_source) {
                const bool named = call.signature.parameters.front().kind == Kind::String;
                source = named ? b : a;
                base = named && a ? a : empty();
                table = named ? c : b;
                if (table) t_.arena_.get(table, NameTable);
                settings.fields[2] = 1;
                settings.fields[7] = 2;
            } else {
                source = required(a);
                if (b) settings = t_.arena_.get(b, Reader);
                if (c) base = c;
                table = static_cast<Id>(settings.fields[14]);
            }
            if (from_tree && at(receiver, DomKind)) table = at(at(receiver, DomDocumentId), DomTable);
            if (!table) table = t_.make(NameTable);
            settings.fields[23] = !from_tree;
            const Id options = t_.arena_.add(settings);
            Record state{text_source ? XmlTextReader : XmlReader};
            state.fields[Options] = options;
            state.fields[RootId] = from_tree ? receiver : 0;
            state.fields[Source] = source;
            state.fields[FromTree] = from_tree;
            state.fields[ReaderFlags] = from_tree ? a : 0;
            state.fields[Names] = table;
            state.fields[Base] = base;
            state.fields[Dtd] = settings.fields[7];
            state.fields[NamespaceAware] = 1;
            state.fields[EntityMode] = 2;
            return t_.arena_.add(state);
        }
    public:
        Cursor(Tree& tree, XmlInput input, Id id) : t_(tree), io_(input), id_(id) {}
        Id read_dom_node(Id doc) {
            if (!id_ || id_ > t_.arena_.values_.size() ||
                (self().owner != xml_settings::XmlReader && self().owner != xml_settings::XmlTextReader))
                throw StorageError{3, "invalid XML reader handle"};
            if (get(Mode) == Initial && !advance()) return 0;
            if (get(Mode) != Interactive) return 0;
            if (node() == EndElement) {
                advance();
                return 0;
            }
            if (node() == DeclarationNode || option(3) || option(4) || option(5)) unsupported_tree();
            const Id item = current();
            const Id copy = at(item, DomKind) ? t_.dom_clone(item, doc, true) : t_.duplicate(item);
            if (!at(item, DomKind)) t_.dom_adopt(copy, doc);
            if (node() != Attribute) advance(true);
            return copy;
        }
        // A document consumes a fresh reader to EOF. The document's private
        // tree can then discard comments and instructions hidden by the reader.
        Id snapshot(Id& table, Id& base, Id& ignored) {
            if (!id_ || id_ > t_.arena_.values_.size() ||
                (self().owner != xml_settings::XmlReader && self().owner != xml_settings::XmlTextReader))
                throw StorageError{3, "invalid XML reader handle"};
            if (get(Mode) != Initial || get(OuterReader) || get(FromTree)) unsupported_tree();
            ignored = (option(3) ? 1u : 0u) | (option(4) ? 2u : 0u) |
                      ((option(5) || get(SpacePolicy)) ? 4u : 0u) | (get(SpacePolicy) == 2 ? 8u : 0u);
            table = get(Names);
            base = get(Base);
            while (advance()) {}
            return get(RootId);
        }
        uint64_t invoke(const Call& call, Id a, Id b, Id c) {
            const Id op = call.id;
            if (op == xml_cursor::Ctor || op == xml_cursor::Open || op == xml_cursor::FromNode)
                return open(call, id_, a, b, c);
            if (!id_) throw StorageError{6, "System.NullReferenceException"};
            if (id_ > t_.arena_.values_.size() ||
                (self().owner != call.owner.token && !xml_settings_assignable(call.owner.token, self().owner)))
                throw StorageError{3, "invalid XML reader handle"};
            const auto count = call.signature.parameters.size();
            switch (op) {
            case xml_cursor::Subtree: return subtree();
            case xml_cursor::Read:
                reset_part();
                return advance();
            case xml_cursor::ResolveNow:
                if (!get(FromTree)) wrong_state();
                return 0;
            case xml_cursor::CharChunk: return character_chunk(a, b, c);
            case xml_cursor::ContentBase64: case xml_cursor::ContentBinHex:
            case xml_cursor::ElementBase64: case xml_cursor::ElementBinHex:
                return binary_chunk(op, a, b, c);
            case xml_cursor::Finish:
                if (get(OuterReader)) {
                    if (get(Mode) != Closed) sync_outer(true);
                } else if (get(Mode) != Closed && get(Source) && option(2)) {
                    io_.readers.invoke(get(Source), io_record::Close, t_.strings_, io_.chars, 0, 0, 0);
                    const auto& sources = t_.arena_.sources_;
                    if (id_ <= sources.size() && sources[id_ - 1].stream)
                        io_.streams.invoke(io_.bytes, sources[id_ - 1].stream, io_record::StreamOp::Close, 0, 0, 0);
                }
                finish(Closed);
                return 0;
            case xml_cursor::Skip:
                if (get(Mode) == Interactive) advance(true);
                return 0;
            case xml_cursor::MoveToContent: return content();
            case xml_cursor::ReadString: return string_value();
            case xml_cursor::LookupNamespace: {
                if (!a) return 0;
                if (get(Mode) != Interactive && (get(FromTree) || legacy())) return 0;
                const auto ns = t_.lookup(scope_element(), read(a));
                return ns ? at(ns, Content) : 0;
            }
            case xml_cursor::AttributeByName: case xml_cursor::AttributeByIndex: {
                const auto field = attribute(op, a, b, count);
                return field ? at(field, Content) : 0;
            }
            case xml_cursor::ToAttribute: case xml_cursor::ToIndex: return select(attribute(op, a, b, count));
            case xml_cursor::ToFirst: return select(first_attr());
            case xml_cursor::ToNext: return select(next_attr(get(Attr)));
            case xml_cursor::ToElement: return to_base();
            case xml_cursor::ReadValue:
                if (!get(Attr) || get(AttrValue)) return 0;
                set(AttrValue, 1);
                return 1;
            case xml_cursor::Start: case xml_cursor::AtStart: {
                const bool matched = content() == Element && matches(current(), a, b, count);
                if (op == xml_cursor::AtStart) return matched;
                if (!matched) malformed();
                advance();
                return 0;
            }
            case xml_cursor::End:
                if (content() != EndElement) malformed();
                advance();
                return 0;
            case xml_cursor::ContentText: return content_value();
            case xml_cursor::ElementText: case xml_cursor::ElementString:
                return element_value(a, b, count, op == xml_cursor::ElementString);
            case xml_cursor::Descendant: case xml_cursor::Following: case xml_cursor::Sibling:
                return search(op, a, b, count);
            case xml_cursor::Outer: case xml_cursor::Inner: return markup(op == xml_cursor::Outer);
            case xml_cursor::AttributeCount: {
                Id total = 0;
                for (auto i = first_attr(); i; i = next_attr(i)) ++total;
                return total;
            }
            case xml_cursor::HasAttributes: return first_attr() != 0;
            case xml_cursor::HasValue: return has_value();
            case xml_cursor::BaseUri: return get(Base);
            case xml_cursor::Depth: return level();
            case xml_cursor::AtEnd: return get(Mode) == Eof;
            case xml_cursor::IsDefault: return 0;
            case xml_cursor::IsEmpty: return is_empty();
            case xml_cursor::Qualified: case xml_cursor::LocalName:
            case xml_cursor::Namespace: case xml_cursor::Prefix: return name_part(op);
            case xml_cursor::Value: return value();
            case xml_cursor::Quote:
                if (get(Attr) && !get(FromTree) && at(get(Attr), QuoteMark)) return at(get(Attr), QuoteMark);
                return u'"';
            case xml_cursor::Space: return space_mode();
            case xml_cursor::Lang: return inherited(u"lang");
            case xml_cursor::NodeType: return node();
            case xml_cursor::State: return get(Mode);
            case xml_cursor::Table: return name_table();
            case xml_cursor::Settings: {
                if (legacy() || dom_reader()) return 0;
                auto copy = t_.arena_.get(get(Options), xml_settings::Reader);
                // The public snapshot excludes the reader's ownership of the input.
                copy.fields[2] = 0;
                return t_.arena_.add(copy);
            }
            case xml_cursor::Binary: case xml_cursor::Resolve: return !get(FromTree) || dom_reader();
            case xml_cursor::ValueChunk: return !get(FromTree) && !legacy();
            case xml_cursor::ReadDtd: return get(Dtd);
            case xml_cursor::WriteDtd:
                if (a > 2) outside();
                set(Dtd, a);
                return 0;
            case xml_cursor::Prohibit: return !get(Dtd);
            case xml_cursor::SetProhibit: set(Dtd, a ? 0 : 2); return 0;
            case xml_cursor::ReadNormalization: return get(Normal);
            case xml_cursor::WriteNormalization: set(Normal, a & 255); return 0;
            case xml_cursor::ReadWhitespace: return get(SpacePolicy);
            case xml_cursor::WriteWhitespace:
                if (a > 2) outside();
                set(SpacePolicy, a);
                return 0;
            case xml_cursor::Namespaces: return get(NamespaceAware);
            case xml_cursor::SetNamespaces:
                if (get(Mode) != Initial) wrong_state();
                set(NamespaceAware, a & 255);
                return 0;
            case xml_cursor::ReadEntity: return get(EntityMode);
            case xml_cursor::WriteEntity:
                if (a != 1 && a != 2) throw StorageError{6, "System.Xml.XmlException"};
                set(EntityMode, a);
                return 0;
            default:
                if (op >= xml_cursor::Numeric) return number(op, a, b, count);
                throw StorageError{3, "invalid XML reader operation"};
            }
        }
    };

    uint64_t reader(const Call& call, Id receiver, Id a, Id b, Id c, XmlInput input) {
        receiver = arena_.unwrap(receiver, xml_settings::DictionaryReader);
        const auto result = Cursor(*this, input, receiver).invoke(call, a, b, c);
        if (receiver && receiver <= arena_.sources_.size()) {
            const auto quota = arena_.sources_[receiver - 1].quotas;
            if (quota && (call.id == xml_cursor::ReadString || call.id == xml_cursor::ContentText ||
                          call.id == xml_cursor::ElementText || call.id == xml_cursor::ElementString) &&
                read(static_cast<Id>(result)).size() > arena_.get(quota, xml_settings::Quotas).fields[1])
                malformed();
        }
        return result;
    }
