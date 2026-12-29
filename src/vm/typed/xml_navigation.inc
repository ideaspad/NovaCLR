    // XPath positions are independent of reader cursors. A namespace position
    // retains its owner element, even when its binding was inherited.
    using PathOp = xml_navigation::Op;
    using Nodes = std::vector<Id>;
    enum PathField : size_t { Here, Table, BaseLocation, OnNamespace, NsName, NsUri, Origin, Linq,
                              Sequence, Offset, Active };
    static Id field(const Record& record, PathField slot) {
        return static_cast<Id>(record.fields[slot]);
    }
    [[noreturn]] static void bad_path() { throw StorageError{6, "System.Xml.XPath.XPathException"}; }
    void visit_path() {
        if (!arena_.query_budget_) exhausted();
        --arena_.query_budget_;
    }
    static bool white(Text value) {
        for (const auto ch : value)
            if (ch != u' ' && ch != u'\r' && ch != u'\n' && ch != u'\t') return false;
        return true;
    }
    Id document_of(Id id) {
        while (at(id, Owner)) id = at(id, Owner);
        return id;
    }
    Record position(Id node, Id table = 0, Id base = 0, bool linq = false) {
        if (!table) table = arena_.add({xml_settings::NameTable});
        return {xml_settings::XPathNavigator, {node, table, base, 0, 0, 0, document_of(node), linq}};
    }
    static bool move_position(Record& state, Id node) {
        if (!node) return false;
        state.fields[Here] = node;
        state.fields[OnNamespace] = 0;
        return true;
    }
    static Id namespace_node(Record& state, Id prefix, Id uri) {
        state.fields[OnNamespace] = 1;
        state.fields[NsName] = prefix;
        state.fields[NsUri] = uri;
        return 1;
    }
    static bool same_node(const Record& left, const Record& right) {
        return field(left, Here) == field(right, Here) &&
               field(left, OnNamespace) == field(right, OnNamespace);
    }
    bool is_text(Id id) const {
        return id && (kind(id) == xml_settings::XText || kind(id) == xml_settings::XCData);
    }
    bool preserve_space(Id node) {
        for (Id parent = at(node, Owner); parent; parent = at(parent, Owner)) {
            const auto attr = path_attr(parent, u"space", xml_uri);
            if (attr) return read(at(attr, Content)) == u"preserve";
        }
        return false;
    }
    void register_name(Id node, Id table) {
        const auto label = at(node, Label);
        arena_.atom(table, at(label, Content), true, strings_);
        arena_.atom(table, at(at(label, Label), Content), true, strings_);
        if (const auto prefix = at(node, LexicalPrefix)) arena_.atom(table, prefix, true, strings_);
    }
    void normalize_path_document(Id document, Id table, bool preserve, Id ignored) {
        using namespace xml_settings;
        if (ignored & 3) {
            for (Id item = at(document, Head); item;) {
                const auto next = after(item, document);
                if (((ignored & 1) && kind(item) == XComment) ||
                    ((ignored & 2) && kind(item) == XProcessingInstruction)) detach(item);
                item = next;
            }
        }
        // Text and CDATA form one logical XPath text node. This tree is private
        // to XPathDocument. Never modify a tree supplied by LINQ to XML.
        for (Id node = at(document, Head); node;) {
            const auto next = after(node, document);
            if (kind(node) == XElement) {
                register_name(node, table);
                // XPath separates the attribute and namespace axes. Its XML
                // projection emits ordinary attributes before namespace nodes.
                Nodes declarations;
                for (Id i = at(node, FirstField); i; i = at(i, NextLink)) {
                    register_name(i, table);
                    if (declaration(at(i, Label))) declarations.push_back(i);
                }
                for (auto i : declarations) {
                    detach(i);
                    attach(node, i);
                }
            } else if (is_text(node)) {
                bool has_cdata = kind(node) == XCData;
                if (at(node, NextLink) != next && is_text(at(node, NextLink))) {
                    std::u16string value(read(at(node, Content)));
                    while (is_text(at(node, NextLink))) {
                        const auto part = at(node, NextLink);
                        has_cdata = has_cdata || kind(part) == XCData;
                        append(value, read(at(part, Content)));
                        detach(part);
                    }
                    put(node, Content, str(value));
                }
                if (has_cdata) entry(node).owner = XText;
                if (white(read(at(node, Content)))) {
                    if (has_cdata) put(node, XPathTextKind, 4);
                    else if (preserve_space(node)) {
                        if (ignored & 8) detach(node);
                        else put(node, XPathTextKind, 5);
                    } else if (!preserve || (ignored & 4) || at(node, Owner) == document) detach(node);
                }
            }
            node = next;
        }
    }
    Id path_type(Id id) {
        using namespace xml_settings;
        switch (kind(id)) {
        case XDocument: return 0;
        case XElement: return 1;
        case XAttribute: return 2;
        case XText:
            if (at(id, XPathTextKind)) return at(id, XPathTextKind);
            return white(read(at(id, Content))) ? 6 : 4;
        case XCData: return 4;
        case XProcessingInstruction: return 7;
        case XComment: return 8;
        default: unsupported_tree();
        }
    }
    Id path_value(Id id) {
        if (kind(id) == xml_settings::XDocument) {
            std::u16string joined;
            collect(id, joined, 0);
            return str(joined);
        }
        if (!is_text(id)) return content_of(id);
        std::u16string joined;
        for (; is_text(id); id = at(id, NextLink)) append(joined, read(at(id, Content)));
        return str(joined);
    }
    Id sibling(Id node) {
        if (!is_text(node)) return at(node, NextLink);
        do { node = at(node, NextLink); } while (is_text(node));
        return node;
    }
    Id after(Id node, Id boundary) {
        if (kind(node) == xml_settings::XAttribute) node = at(node, Owner);
        else if (at(node, Head)) return at(node, Head);
        while (node && node != boundary) {
            if (const auto next = sibling(node)) return next;
            node = at(node, Owner);
        }
        return 0;
    }
    Id attribute_node(Id first) {
        while (first && declaration(at(first, Label))) first = at(first, NextLink);
        return first;
    }
    Id path_attr(Id node, Text local, Text uri) {
        if (kind(node) != xml_settings::XElement) return 0;
        for (Id i = attribute_node(at(node, FirstField)); i; i = attribute_node(at(i, NextLink))) {
            const auto label = at(i, Label);
            if (local_name(label) == local && uri_of(label) == uri) return i;
        }
        return 0;
    }
    Id lang(Id node) {
        for (; node; node = at(node, Owner))
            if (const auto attr = path_attr(node, u"lang", xml_uri)) return at(attr, Content);
        return str(u"");
    }
    Id path_order(Id node, Id other) {
        if (node == other) return 2;
        if (document_of(node) != document_of(other)) return 3;
        const auto owner = kind(other) == xml_settings::XAttribute ? at(other, Owner) : other;
        if (kind(node) == xml_settings::XAttribute) {
            if (at(node, Owner) == owner) {
                for (Id i = at(node, NextLink); i; i = at(i, NextLink)) if (i == other) return 0;
                return 1;
            }
            node = at(node, Owner);
        }
        for (; node; node = after(node, 0)) {
            visit_path();
            if (node == owner) return 0;
        }
        return 1;
    }
    bool namespace_axis(Record& state, PathOp op, Id scope) {
        const Id node = field(state, Here);
        const bool next = op == PathOp::NextNamespace;
        if (next != bool(field(state, OnNamespace)) || kind(node) != xml_settings::XElement) return false;
        bool found = !next;
        std::vector<Text> seen;
        for (Id i = node; i; i = at(i, Owner)) {
            for (Id j = at(i, LastField); j; j = at(j, Prev)) {
                const auto key = at(j, Label);
                if (!declaration(key)) continue;
                const auto prefix = uri_of(key).empty() ? Text{} : local_name(key);
                if (std::find(seen.begin(), seen.end(), prefix) != seen.end()) continue;
                seen.push_back(prefix);
                if (read(at(j, Content)).empty() || (prefix == u"xml" && scope == 1)) continue;
                if (found) return namespace_node(state, str(prefix), at(j, Content)) != 0;
                if (read(field(state, NsName)) == prefix) found = true;
            }
            if (scope == 2) break;
        }
        if (scope || !found || std::find(seen.begin(), seen.end(), u"xml") != seen.end() ||
            (next && read(field(state, NsName)) == u"xml")) return false;
        return namespace_node(state, str(u"xml"), str(xml_uri)) != 0;
    }
    Id namespace_action(Record& state, PathOp op, Id arg) {
        auto node = field(state, Here);
        const auto value = read(required(arg));
        if (op == PathOp::Namespace &&
            (field(state, OnNamespace) || kind(node) != xml_settings::XElement || value == u"xmlns")) return 0;
        if (op == PathOp::LookupPrefix) {
            if (read(at(lookup(node, {}), Content)) == value) return str(u"");
            return prefix_for(node, space(value));
        }
        const auto ns = lookup(node, value);
        if (op == PathOp::Namespace)
            return ns && !read(at(ns, Content)).empty() ? namespace_node(state, arg, at(ns, Content)) : 0;
        return ns ? at(ns, Content) : op == PathOp::NamespaceText ? str(u"") : 0;
    }
    Id path_name(const Record& state, PathOp op) {
        using namespace xml_settings;
        const Id node = field(state, Here);
        Id result = 0;
        if (field(state, OnNamespace)) {
            if (op == PathOp::Name || op == PathOp::LocalName) result = field(state, NsName);
        } else if (kind(node) == XProcessingInstruction) {
            if (op == PathOp::Name || op == PathOp::LocalName) result = at(node, Label);
        } else if (kind(node) == XElement || kind(node) == XAttribute) {
            const auto key = at(node, Label);
            const auto ns = at(key, Label);
            Id prefix = at(node, LexicalPrefix);
            if (!prefix && !uri_of(key).empty()) prefix = prefix_for(node, ns);
            if (op == PathOp::NamespaceUri) result = at(ns, Content);
            else if (op == PathOp::Prefix) result = prefix;
            else if (op == PathOp::Name && prefix && !read(prefix).empty()) {
                std::u16string qualified(read(prefix));
                append(qualified, u":");
                append(qualified, local_name(key));
                result = str(qualified);
            } else result = at(key, Content);
        }
        return arena_.atom(field(state, Table), result ? result : str(u""), true, strings_);
    }
    Id iterator(Record state, Nodes nodes) {
        if (nodes.size() > arena_.selection_budget_) exhausted();
        arena_.selection_budget_ -= nodes.size();
        arena_.selections_.push_back(std::move(nodes));
        state.owner = xml_settings::XPathNodeIterator;
        state.fields[Sequence] = arena_.selections_.size();
        state.fields[Offset] = state.fields[Active] = 0;
        return arena_.add(state);
    }
    Id iterate(Id receiver, PathOp op) {
        using namespace xml_settings;
        auto state = arena_.get(receiver, XPathNodeIterator);
        const auto& selection = arena_.selections_[field(state, Sequence) - 1];
        const auto index = field(state, Offset);
        if (op == PathOp::Copy) {
            const auto active = field(state, Active);
            if (active) state.fields[Active] = arena_.add(arena_.get(active, XPathNavigator));
            return arena_.add(state);
        }
        if (op == PathOp::Position) return index;
        if (op == PathOp::CurrentItem) return field(state, Active);
        if (op == PathOp::Length) return static_cast<Id>(selection.size());
        if (index >= selection.size()) return 0;
        auto cursor = state;
        cursor.owner = XPathNavigator;
        move_position(cursor, selection[index]);
        if (field(state, Active)) arena_.get(field(state, Active), XPathNavigator) = cursor;
        else state.fields[Active] = arena_.add(cursor);
        state.fields[Offset] = index + 1;
        arena_.get(receiver, XPathNodeIterator) = state;
        return 1;
    }
    Id axis(Record& state, PathOp op, Id a, Id b, Id c) {
        const bool named = op == PathOp::ChildName || op == PathOp::NextName || op == PathOp::FollowingName ||
            op == PathOp::AncestorsName || op == PathOp::ChildrenName || op == PathOp::DescendantsName;
        const bool following = op == PathOp::FollowingType || op == PathOp::FollowingName;
        const bool ancestors = op == PathOp::AncestorsType || op == PathOp::AncestorsName;
        const bool descendants = op == PathOp::DescendantsType || op == PathOp::DescendantsName;
        const bool children = op == PathOp::ChildrenType || op == PathOp::ChildrenName;
        const bool multiple = ancestors || descendants || children;
        const bool self = (named ? c : b) != 0;
        const Id node = field(state, Here);
        const Id limit = following ? (named ? c : b) : 0;
        const Id end = limit ? field(arena_.get(limit, xml_settings::XPathNavigator), Here) : 0;
        const bool attribute = path_type(node) == 2 || field(state, OnNamespace);
        Id i = 0;
        if (ancestors) i = self ? node : field(state, OnNamespace) ? node : at(node, Owner);
        else if (descendants) i = self ? node : attribute ? 0 : at(node, Head);
        else if (following) i = attribute ? after(field(state, OnNamespace) ? node : at(node, Owner), 0) : after(node, 0);
        else if (!attribute) i = op == PathOp::NextType || op == PathOp::NextName ? sibling(node) : at(node, Head);
        Nodes nodes;
        for (; i && i != end;) {
            visit_path();
            const auto type = path_type(i);
            const auto key = at(i, Label);
            if (named ? (type == 1 && local_name(key) == read(required(a)) && uri_of(key) == read(required(b))) :
                (type == a || a == 9 || (a == 4 && (type == 5 || type == 6)))) {
                if (!multiple) return move_position(state, i);
                nodes.push_back(i);
            }
            if (ancestors) i = at(i, Owner);
            else if (descendants) i = attribute ? 0 : after(i, node);
            else if (following) i = after(i, 0);
            else i = sibling(i);
        }
        return multiple ? iterator(state, std::move(nodes)) : 0;
    }

    // Only location paths with simple node tests and predicates are evaluated.
    // No extension functions, variables, document loaders or host callbacks.
    struct Predicate {
        Text test, expected;
        size_t index = 0;
        bool attribute = false, last = false, compare = false;
    };
    struct Step {
        enum Axis { Child, Attribute, Parent, Self, Descendant };
        Axis axis = Child;
        bool deep = false;
        Text test;
        std::vector<Predicate> predicates;
    };
    static Text clean(Text word) {
        while (!word.empty() && white(word.substr(0, 1))) word.remove_prefix(1);
        while (!word.empty() && white(word.substr(word.size() - 1))) word.remove_suffix(1);
        return word;
    }
    static void check_test(Text test) {
        if (test == u"*" || test == u"text()" || test == u"node()" || test == u"comment()" ||
            test == u"processing-instruction()") return;
        if (test.empty()) bad_path();
        bool first = true, colon = false;
        for (size_t i = 0; i < test.size(); ++i) {
            const auto ch = test[i];
            if (ch == u':') {
                if (first || colon) bad_path();
                first = colon = true;
                continue;
            }
            if (ch == u'*' && first && colon && i + 1 == test.size()) return;
            if (name_class(ch) < (first ? 2 : 1)) bad_path();
            first = false;
        }
        if (first) bad_path();
    }
    static Predicate parse_predicate(Text word) {
        if (word.empty()) bad_path();
        Predicate result;
        if (word.substr(0, 10) == u"position()") {
            word = clean(word.substr(10));
            if (word.empty() || word.front() != u'=') bad_path();
            word = clean(word.substr(1));
            if (word.empty()) bad_path();
        }
        if (word == u"last()") {
            result.last = true;
            return result;
        }
        if (word.front() >= u'0' && word.front() <= u'9') {
            for (auto ch : word) {
                if (ch < u'0' || ch > u'9') bad_path();
                if (result.index <= 4096) result.index = result.index * 10 + (ch - u'0');
            }
            return result;
        }
        const auto equals = word.find(u'=');
        result.test = clean(word.substr(0, equals));
        if (equals != Text::npos) {
            const auto value = clean(word.substr(equals + 1));
            if (value.size() < 2 || (value.front() != u'\'' && value.front() != u'"') ||
                value.find(value.front(), 1) != value.size() - 1) bad_path();
            result.compare = true;
            result.expected = value.substr(1, value.size() - 2);
        }
        if (!result.test.empty() && result.test.front() == u'@') {
            result.attribute = true;
            result.test.remove_prefix(1);
        }
        if (result.test != u"." || result.attribute) check_test(result.test);
        return result;
    }
    static std::vector<Step> parse_path(Text input) {
        input = clean(input);
        if (input.empty()) bad_path();
        if (input.size() > 4096) exhausted();
        if (input == u"/") return {};
        std::vector<Step> steps;
        while (!input.empty()) {
            Step step;
            if (input.front() == u'/') {
                input.remove_prefix(1);
                if (!input.empty() && input.front() == u'/') {
                    step.deep = true;
                    input.remove_prefix(1);
                }
            }
            const auto end = input.find_first_of(u"/[");
            step.test = clean(input.substr(0, end));
            input = end == Text::npos ? Text{} : input.substr(end);
            if (step.test == u"." || step.test == u"..") {
                step.axis = step.test == u"." ? Step::Self : Step::Parent;
                step.test = u"node()";
            } else {
                const auto sep = step.test.find(u"::");
                if (sep != Text::npos) {
                    const auto axis_name = clean(step.test.substr(0, sep));
                    step.test = clean(step.test.substr(sep + 2));
                    if (axis_name == u"attribute") step.axis = Step::Attribute;
                    else if (axis_name == u"self") step.axis = Step::Self;
                    else if (axis_name == u"parent") step.axis = Step::Parent;
                    else if (axis_name == u"descendant") step.axis = Step::Descendant;
                    else if (axis_name != u"child") bad_path();
                } else if (!step.test.empty() && step.test.front() == u'@') {
                    step.axis = Step::Attribute;
                    step.test = clean(step.test.substr(1));
                }
                check_test(step.test);
            }
            while (!input.empty() && input.front() == u'[') {
                size_t bracket = 1;
                for (; bracket < input.size() && input[bracket] != u']'; ++bracket) {
                    if (input[bracket] != u'\'' && input[bracket] != u'"') continue;
                    bracket = input.find(input[bracket], bracket + 1);
                    if (bracket == Text::npos) bad_path();
                }
                if (bracket == input.size()) bad_path();
                if (step.predicates.size() >= max_depth) exhausted();
                step.predicates.push_back(parse_predicate(clean(input.substr(1, bracket - 1))));
                input = clean(input.substr(bracket + 1));
            }
            if (!input.empty() && input.front() != u'/') bad_path();
            if (steps.size() >= max_depth) exhausted();
            steps.push_back(std::move(step));
        }
        return steps;
    }
    Text resolve_uri(Text& test, Id manager) {
        const auto separator = test.find(u':');
        if (separator == Text::npos) return {};
        const auto prefix = test.substr(0, separator);
        test.remove_prefix(separator + 1);
        if (prefix == u"xml") return xml_uri;
        if (!manager) bad_path();
        if (manager <= arena_.values_.size() && arena_.values_[manager - 1].owner == xml_settings::XPathNavigator) {
            const auto node = field(arena_.get(manager, xml_settings::XPathNavigator), Here);
            if (const auto ns = lookup(node, prefix)) return read(at(ns, Content));
            bad_path();
        }
        arena_.get(manager, xml_settings::XmlNamespaceManager);
        for (auto it = arena_.declarations_.rbegin(); it != arena_.declarations_.rend(); ++it)
            if (it->manager == manager && it->uri && read(it->prefix) == prefix) return read(it->uri);
        bad_path();
    }
    bool path_test(Id node, Text test, Text uri, bool any_space) {
        const Id type = path_type(node);
        if (test == u"node()") return true;
        if (test == u"text()") return type >= 4 && type <= 6;
        if (test == u"comment()") return type == 8;
        if (test == u"processing-instruction()") return type == 7;
        if (type != 1 && type != 2) return false;
        const auto key = at(node, Label);
        return (test == u"*" || test == local_name(key)) && (any_space || uri == uri_of(key));
    }
    void filter(Nodes& nodes, Predicate predicate, Id manager) {
        if (predicate.test.empty()) {
            const size_t index = predicate.last ? nodes.size() : predicate.index;
            if (!index || index > nodes.size()) nodes.clear();
            else nodes.assign(1, Id(nodes[index - 1]));
            return;
        }
        const bool any = predicate.test == u"*";
        const auto uri = resolve_uri(predicate.test, manager);
        nodes.erase(std::remove_if(nodes.begin(), nodes.end(), [&](Id node) {
            visit_path();
            if (predicate.test == u".")
                return predicate.compare && read(path_value(node)) != predicate.expected;
            const auto attr = predicate.attribute;
            Id i = attr ? attribute_node(at(node, FirstField)) : at(node, Head);
            for (; i; i = attr ? attribute_node(at(i, NextLink)) : sibling(i)) {
                visit_path();
                if (path_test(i, predicate.test, uri, any) &&
                    (!predicate.compare || read(path_value(i)) == predicate.expected)) return false;
            }
            return true;
        }), nodes.end());
    }
    void document_order(Nodes& items, Id start) {
        if (items.size() < 2) return;
        // Descendant shorthand applies the step separately to every parent.
        // Its combined result must still have document order, including attrs.
        std::vector<Id> order(arena_.values_.size() + 1);
        Id rank = 0;
        for (auto id = document_of(start); id; id = after(id, 0)) {
            visit_path();
            order[id] = ++rank;
            for (Id attr = at(id, FirstField); attr; attr = at(attr, NextLink))
                order[attr] = ++rank;
        }
        std::sort(items.begin(), items.end(), [&](Id a, Id b) { return order[a] < order[b]; });
    }
    Nodes query(Id start, Text path, Id manager, bool match = false) {
        path = clean(path);
        auto steps = parse_path(path);
        const bool absolute = path.front() == u'/';
        if (match && !absolute) steps.front().deep = true;
        Nodes result{absolute || match ? document_of(start) : start};
        for (auto& step : steps) {
            const bool any = step.test == u"*";
            const auto uri = resolve_uri(step.test, manager);
            Nodes selected;
            std::vector<bool> seen(arena_.values_.size() + 1);
            for (auto root : result) {
                for (Id item = root; item; item = step.deep ? after(item, root) : 0) {
                    visit_path();
                    Nodes group;
                    if (step.axis == Step::Parent || step.axis == Step::Self) {
                        const auto i = step.axis == Step::Parent ? at(item, Owner) : item;
                        if (i && path_test(i, step.test, uri, any)) group.push_back(i);
                    } else if (step.axis == Step::Descendant) {
                        for (Id i = at(item, Head); i; i = after(i, item)) {
                            visit_path();
                            if (path_test(i, step.test, uri, any)) group.push_back(i);
                        }
                    } else {
                        const bool attr = step.axis == Step::Attribute;
                        Id i = attr ? attribute_node(at(item, FirstField)) : at(item, Head);
                        for (; i; i = attr ? attribute_node(at(i, NextLink)) : sibling(i)) {
                            visit_path();
                            if (path_test(i, step.test, uri, any)) group.push_back(i);
                        }
                    }
                    for (auto pred : step.predicates) filter(group, pred, manager);
                    for (auto node : group) {
                        if (!seen[node]) selected.push_back(node);
                        seen[node] = true;
                    }
                }
            }
            if (step.deep || step.axis == Step::Parent) document_order(selected, start);
            result = std::move(selected);
        }
        return result;
    }
    Id emit_xpath(Id node, Id target, bool outer, XmlInput input, bool pretty = true);
    Id node_xml(const Record& state, bool outer, XmlInput input) {
        const auto node = field(state, Here);
        if (field(state, OnNamespace)) {
            if (!outer) return field(state, NsUri);
            std::u16string out(u"xmlns");
            const auto prefix = read(field(state, NsName));
            if (!prefix.empty()) {
                append(out, u":");
                append(out, prefix);
            }
            append(out, u"=\"");
            append(out, read(field(state, NsUri)));
            append(out, u"\"");
            return str(out);
        }
        if (outer && kind(node) == xml_settings::XAttribute) {
            std::u16string out(read(path_name(state, PathOp::Name)));
            append(out, u"=\"");
            append(out, read(path_value(node)));
            append(out, u"\"");
            return str(out);
        }
        if (kind(node) == xml_settings::XAttribute) return path_value(node);
        if (!outer && !at(node, Head)) return str(u"");
        return emit_xpath(node, 0, outer, input);
    }
    uint64_t run_position(Record& state, PathOp op, Id a, Id b, Id c, XmlInput input) {
        using namespace xml_settings;
        using Op = PathOp;
        const auto id = field(state, Here);
        const bool ns = field(state, OnNamespace) != 0;
        const auto type = ns ? 3 : path_type(id);
        switch (op) {
        case Op::Copy: case Op::NewCursor: return arena_.add(state);
        case Op::IsNode: return 1;
        case Op::CanEdit: return field(state, Linq) == 2;
        case Op::NodeKind: return type;
        case Op::HasChildren: return !ns && at(id, Head);
        case Op::HasAttributes: return !ns && attribute_node(at(id, FirstField));
        case Op::IsEmpty: return type == 1 && !at(id, Head) && !at(id, ExplicitEnd);
        case Op::BaseUri: return field(state, BaseLocation) ? field(state, BaseLocation) : str(u"");
        case Op::Language: return lang(id);
        case Op::NameTableRef: return field(state, Table);
        case Op::Value: return ns ? field(state, NsUri) : path_value(id);
        case Op::Boolean: case Op::Integer: case Op::Long: case Op::Double: {
            const auto tag = op == Op::Integer ? 8u : op == Op::Long ? 10u : op == Op::Double ? 13u : 2u;
            Call conversion{};
            conversion.id = xml_value_base + (tag << 8) + text;
            const ConvertArgument arg{{Kind::String, ns ? field(state, NsUri) : path_value(id)}, 0, 0};
            return convert_value(conversion, &arg, strings_, input.bytes, input.chars,
                                 input.storage, input.decimals).bits;
        }
        case Op::Name: case Op::LocalName: case Op::Prefix: case Op::NamespaceUri: return path_name(state, op);
        case Op::LookupPrefix: case Op::LookupUri: case Op::NamespaceText: case Op::Namespace:
            return namespace_action(state, op, a);
        case Op::FirstNamespace: case Op::NextNamespace: return namespace_axis(state, op, a);
        case Op::Outer: case Op::Inner: return node_xml(state, op == Op::Outer, input);
        case Op::WriteSubtree:
            if (type > 1) throw StorageError{6, "System.InvalidOperationException"};
            return emit_xpath(id, required(a), true, input);
        case Op::Subtree: {
            if (type > 1) throw StorageError{6, "System.InvalidOperationException"};
            Call call{};
            call.id = xml_cursor::FromNode;
            call.owner = {Kind::XmlSettings, XNode};
            return reader(call, id, 0, 0, 0, input);
        }
        case Op::Parent: return move_position(state, ns ? id : at(id, Owner));
        case Op::Root: move_position(state, document_of(id)); return 0;
        case Op::Child: return !ns && move_position(state, at(id, Head));
        case Op::First:
            return type != 2 && !ns && at(id, Owner) && move_position(state, at(at(id, Owner), Head));
        case Op::Next: return !ns && type != 2 && move_position(state, sibling(id));
        case Op::Previous: {
            if (ns || type == 2) return 0;
            Id prev = at(id, Prev);
            while (is_text(prev) && is_text(at(prev, Prev))) prev = at(prev, Prev);
            return move_position(state, prev);
        }
        case Op::AttributeText: case Op::Attribute: {
            const auto attr = ns ? 0 : path_attr(id, read(required(a)), read(required(b)));
            if (op == Op::Attribute) return move_position(state, attr);
            return attr ? at(attr, Content) : str(u"");
        }
        case Op::FirstField: return !ns && move_position(state, attribute_node(at(id, FirstField)));
        case Op::NextField: return type == 2 && move_position(state, attribute_node(at(id, NextLink)));
        case Op::FindId: return 0; // No DTD/schema-declared ID attributes in the memory parser.
        case Op::Move: case Op::Compare: case Op::Same: case Op::Descendant: {
            if (!a) return op == Op::Compare ? 3 : 0;
            const auto other = arena_.get(a, XPathNavigator);
            if (op == Op::Move) {
                if (field(state, Linq) != field(other, Linq)) return 0;
                state = other;
                return 1;
            }
            if (op == Op::Same)
                return same_node(state, other) && (!ns || read(field(state, NsName)) == read(field(other, NsName)));
            if (op == Op::Compare) {
                if (field(other, Here) != id) return path_order(id, field(other, Here));
                if (!same_node(state, other)) return ns ? 1 : 0;
                if (ns && read(field(state, NsName)) != read(field(other, NsName))) return 3;
                return 2;
            }
            if (ns) return 0;
            Id item = field(other, Here);
            if (!field(other, OnNamespace)) item = at(item, Owner);
            for (; item; item = at(item, Owner)) if (id == item) return 1;
            return 0;
        }
        case Op::ChildType: case Op::ChildName: case Op::NextType: case Op::NextName:
        case Op::FollowingType: case Op::FollowingName: case Op::AncestorsType: case Op::AncestorsName:
        case Op::ChildrenType: case Op::ChildrenName: case Op::DescendantsType: case Op::DescendantsName:
            return axis(state, op, a, b, c);
        case Op::Single: case Op::SingleCompiled: case Op::Select: case Op::SelectCompiled:
        case Op::Match: case Op::MatchCompiled: {
            if (op == Op::SingleCompiled || op == Op::SelectCompiled || op == Op::MatchCompiled) {
                const auto expression = arena_.get(required(a), XPathExpression);
                a = field(expression, Here);
                b = field(expression, Table);
            }
            const bool match = op == Op::Match || op == Op::MatchCompiled;
            auto nodes = query(id, read(required(a)), b, match);
            if (match) return std::find(nodes.begin(), nodes.end(), id) != nodes.end();
            if (op == Op::Select || op == Op::SelectCompiled) return iterator(state, std::move(nodes));
            if (nodes.empty()) return 0;
            auto single = state;
            move_position(single, nodes.front());
            return arena_.add(single);
        }
        default: throw StorageError{3, "invalid XPath navigator operation"};
        }
    }
    uint64_t navigate(const Call& call, Id receiver, Id a, Id b, Id c, Id d, XmlInput input) {
        using namespace xml_settings;
        using Op = PathOp;
        const auto op = static_cast<Op>(call.id);
        const auto owner = call.owner.token;
        if (op == Op::Construct) {
            required(a);
            Id document = 0, table = 0, base = 0, ignored = 0;
            if (call.signature.parameters[0].kind == Kind::XmlSettings) {
                document = Cursor(*this, input, a).snapshot(table, base, ignored);
                if (b > 2) invalid();
            } else {
                const auto value = input.readers.invoke(a, io_record::End, strings_, input.chars, 0, 0, 0);
                document = parse(read(value), 1, true, true);
            }
            if (!table) table = arena_.add({NameTable});
            normalize_path_document(document, table, b == 2, ignored);
            auto result = position(document, table, base);
            result.owner = XPathDocument;
            return arena_.add(result);
        }
        if (op == Op::FromNode || op == Op::WrapNode) {
            auto result = position(required(a), b, 0, true);
            if (op == Op::WrapNode) result.owner = XPathDocument;
            return arena_.add(result);
        }
        if (op == Op::SelectElement) {
            const auto items = query(required(a), read(required(b)), c);
            if (items.empty()) return 0;
            if (kind(items.front()) != XElement) throw StorageError{6, "System.InvalidOperationException"};
            return items.front();
        }
        if (op == Op::Compile) {
            parse_path(read(required(a)));
            return arena_.add({XPathExpression, {a, b}});
        }
        if (owner == XPathExpression) {
            auto& expression = arena_.get(receiver, XPathExpression);
            if (op == Op::Copy) return arena_.add(expression);
            if (op == Op::Source) return field(expression, Here);
            if (op == Op::Result) return 3; // XPathResultType.NodeSet
            expression.fields[Table] = a;
            return 0;
        }
        if (owner == XPathNodeIterator) return iterate(receiver, op);
        if (op == Op::NewCursor) {
            if (!receiver) throw StorageError{6, "System.NullReferenceException"};
            if (receiver > arena_.values_.size()) throw StorageError{3, "invalid XPath document"};
            auto document = arena_.values_[receiver - 1];
            if (document.owner != XPathDocument && document.owner != XPathNavigator)
                throw StorageError{3, "invalid XPath source"};
            document.owner = XPathNavigator;
            return arena_.add(document);
        }
        if (owner == IXmlNamespaceResolver && receiver && receiver <= arena_.values_.size() &&
            arena_.values_[receiver - 1].owner == XmlNamespaceManager) {
            auto lookup_call = call;
            lookup_call.id = op == Op::LookupPrefix ? ManagerPrefix : ManagerLookup;
            return arena_.namespace_operation(lookup_call, receiver, a, 0, strings_);
        }
        auto state = arena_.get(receiver, XPathNavigator);
        if (op >= Op::SetValue) {
            edit_xpath(state, op, a, b, c, d);
            arena_.get(receiver, XPathNavigator) = state;
            return 0;
        }
        const auto result = run_position(state, op, a, b, c, input);
        arena_.get(receiver, XPathNavigator) = state;
        return result;
    }
