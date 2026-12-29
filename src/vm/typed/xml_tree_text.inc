    // Compact in-memory XML. Formatting is local to element-only content.
    // There is no DTD, external entity, file or network resolver.
#if defined(_WIN32)
    static constexpr Text line_end = u"\r\n";
#else
    static constexpr Text line_end = u"\n";
#endif
    static void indent(std::u16string& out, unsigned depth) {
        append(out, line_end);
        for (unsigned i = 0; i < depth; ++i) append(out, u"  ");
    }
    static void escaped(std::u16string& out, Text input, bool attribute) {
        check(CheckChars, input);
        for (size_t i = 0; i < input.size(); ++i) {
            const auto c = input[i];
            if (c == u'&') append(out, u"&amp;");
            else if (c == u'<') append(out, u"&lt;");
            else if (c == u'>') append(out, u"&gt;");
            else if (attribute && c == u'"') append(out, u"&quot;");
            else if (attribute && c == u'\t') append(out, u"&#x9;");
            else if (attribute && c == u'\n') append(out, u"&#xA;");
            else if (attribute && c == u'\r') append(out, u"&#xD;");
            else if (c == u'\r' || c == u'\n') {
                if (c == u'\r' && i + 1 < input.size() && input[i + 1] == u'\n') ++i;
                append(out, line_end);
            } else append(out, input.substr(i, 1));
        }
    }
    void render_leaf(std::u16string& out, Id id) const {
        using namespace xml_settings;
        const auto tag = kind(id);
        const auto value = read(at(id, Content));
        if (tag == XText) {
            escaped(out, value, false);
            return;
        }
        check(CheckChars, value);
        if (tag == XComment) append(out, u"<!--");
        else if (tag == XCData) append(out, u"<![CDATA[");
        else if (tag == XProcessingInstruction) {
            append(out, u"<?");
            append(out, read(at(id, Label)));
            if (!value.empty()) append(out, u" ");
        } else unsupported_tree();
        for (size_t i = 0; i < value.size(); ++i) {
            const auto c = value[i];
            if (tag == XComment && c == u'-' && i && value[i - 1] == u'-') append(out, u" ");
            if (tag == XProcessingInstruction && c == u'>' && i && value[i - 1] == u'?') append(out, u" ");
            if (tag == XCData && c == u'>' && i >= 2 && value.substr(i - 2, 2) == u"]]")
                append(out, u"]]><![CDATA[");
            if (c == u'\r' || c == u'\n') {
                if (c == u'\r' && i + 1 < value.size() && value[i + 1] == u'\n') ++i;
                append(out, line_end);
            } else append(out, value.substr(i, 1));
        }
        if (tag == XComment && !value.empty() && value.back() == u'-') append(out, u" ");
        append(out, tag == XComment ? u"-->" : tag == XCData ? u"]]>" : u"?>");
    }
    static void write_name(std::u16string& out, Text prefix, Text local) {
        if (!prefix.empty()) {
            append(out, prefix);
            append(out, u":");
        }
        append(out, local);
    }
    Text prefix_text(Id id, Id label) {
        if (uri_of(label).empty()) return {};
        const auto prefix = prefix_for(id, at(label, Label));
        return prefix ? read(prefix) : Text{};
    }
    void render(std::u16string& out, Id id, Text inherited, bool pretty, unsigned depth) {
        using namespace xml_settings;
        if (depth > max_depth) exhausted();
        const bool element = kind(id) == XElement;
        if (!element && kind(id) != XDocument) {
            render_leaf(out, id);
            return;
        }
        const Id label = at(id, Label);
        Text prefix;
        if (element) {
            prefix = prefix_text(id, label);
            append(out, u"<");
            write_name(out, prefix, local_name(label));
            bool declared = false;
            for (Id i = at(id, FirstField); i; i = at(i, NextLink)) {
                const Id key = at(i, Label);
                const auto value = read(at(i, Content));
                const auto attr_prefix = prefix_text(id, key);
                if (attr_prefix.empty() && !uri_of(key).empty()) unsupported_tree();
                append(out, u" ");
                write_name(out, attr_prefix, local_name(key));
                append(out, u"=\"");
                escaped(out, value, true);
                append(out, u"\"");
                if (declaration(key) && uri_of(key).empty()) {
                    inherited = value;
                    declared = true;
                }
            }
            if (prefix.empty() && inherited != uri_of(label)) {
                if (declared) throw StorageError{6, "System.Xml.XmlException"};
                inherited = uri_of(label);
                append(out, u" xmlns=\"");
                escaped(out, inherited, true);
                append(out, u"\"");
            }
            if (!at(id, Head) && !at(id, ExplicitEnd)) {
                append(out, u" />");
                return;
            }
            append(out, u">");
        }
        bool formatted = pretty;
        for (Id i = at(id, Head); i; i = at(i, NextLink))
            if (kind(i) == XText || kind(i) == XCData) formatted = false;
        for (Id i = at(id, Head); i; i = at(i, NextLink)) {
            if (formatted && (element || at(i, Prev))) indent(out, depth + (element ? 1 : 0));
            render(out, i, inherited, formatted, depth + (element ? 1 : 0));
        }
        if (element) {
            if (formatted && at(id, Head)) indent(out, depth);
            append(out, u"</");
            write_name(out, prefix, local_name(label));
            append(out, u">");
        }
    }
    Id serialize(Id id, Id options) {
        if (options & ~1u) unsupported_tree();
        std::u16string out;
        render(out, id, {}, (options & 1u) == 0, 0);
        return str(out);
    }
    // Parser consumes a single in-memory UTF-16 document. No entity is
    // resolved externally. More capable readers are separate projections.
    class ReaderState {
        Tree& tree_;
        Text input_;
        bool preserve_;
        bool reject_dtd_;
        size_t attribute_bytes_;
        size_t pos_ = 0;

        bool take(Text token) {
            if (input_.substr(pos_, token.size()) != token) return false;
            pos_ += token.size();
            return true;
        }
        char16_t peek() const { return pos_ < input_.size() ? input_[pos_] : 0; }
        bool skip_space() {
            const auto start = pos_;
            while (whitespace(peek())) ++pos_;
            return pos_ != start;
        }
        static void validate(Text value) {
            if (value.empty()) malformed();
            for (size_t i = 0; i < value.size(); ++i)
                if (name_class(value[i]) < (i ? 1 : 2)) malformed();
        }
        Text token() {
            const auto start = pos_;
            while (name_class(peek()) || peek() == u':') ++pos_;
            auto value = input_.substr(start, pos_ - start);
            const auto split = value.find(u':');
            validate(value.substr(0, split));
            if (split != Text::npos) validate(value.substr(split + 1));
            return value;
        }
        Text through(Text terminator) {
            const auto end = input_.find(terminator, pos_);
            if (end == Text::npos) malformed();
            const auto value = input_.substr(pos_, end - pos_);
            pos_ = end + terminator.size();
            return value;
        }
        void reference(std::u16string& out) {
            if (take(u"amp;")) out += u'&';
            else if (take(u"lt;")) out += u'<';
            else if (take(u"gt;")) out += u'>';
            else if (take(u"quot;")) out += u'"';
            else if (take(u"apos;")) out += u'\'';
            else if (take(u"#")) {
                const uint32_t base = take(u"x") ? 16 : 10;
                uint32_t point = 0;
                while (!take(u";")) {
                    const auto c = peek();
                    uint32_t digit = 16;
                    if (c >= u'0' && c <= u'9') digit = c - u'0';
                    if (c >= u'a' && c <= u'f') digit = c - u'a' + 10;
                    if (c >= u'A' && c <= u'F') digit = c - u'A' + 10;
                    if (digit >= base || point > (0x10ffffu - digit) / base) malformed();
                    point = point * base + digit;
                    ++pos_;
                }
                if (point <= 0xffff) {
                    if (!xml_char(static_cast<char16_t>(point))) malformed();
                    out += static_cast<char16_t>(point);
                } else {
                    point -= 0x10000;
                    out += static_cast<char16_t>(0xd800 + (point >> 10));
                    out += static_cast<char16_t>(0xdc00 + (point & 1023));
                }
            } else malformed();
        }
        std::u16string characters(char16_t delimiter) {
            const bool attribute = delimiter != u'<';
            std::u16string out;
            while (peek() && peek() != delimiter) {
                if (take(u"&")) {
                    reference(out);
                } else {
                    if (peek() == u'<' || (!attribute && take(u"]]>"))) malformed();
                    const auto c = input_[pos_++];
                    out += attribute && whitespace(c) ? u' ' : c;
                }
            }
            return out;
        }
        bool special(Id parent) {
            using namespace xml_settings;
            if (take(u"<!--")) {
                const Text body = through(u"-->");
                if (body.find(u"--") != Text::npos || (!body.empty() && body.back() == u'-')) malformed();
                tree_.attach(parent, tree_.make(XComment, tree_.str(body)));
            } else if (take(u"<?")) {
                const Text target = token();
                if (target.find(u':') != Text::npos) malformed();
                const Id key = tree_.str(target);
                const bool separated = skip_space();
                const Text body = through(u"?>");
                if (!separated && !body.empty()) malformed();
                tree_.validate_target(key);
                tree_.attach(parent, tree_.make(XProcessingInstruction, tree_.str(body), key));
            } else if (take(u"<!DOCTYPE")) {
                if (reject_dtd_) malformed();
                unsupported_tree();
            } else return false;
            return true;
        }
        Id resolve(Id element, Text raw, bool field) {
            const auto split = raw.find(u':');
            if (split == Text::npos)
                return tree_.name(raw, field ? tree_.space(u"") : tree_.lookup(element, u""));
            const auto prefix = raw.substr(0, split);
            if (prefix == u"xmlns") malformed();
            const auto ns = tree_.lookup(element, prefix);
            if (!ns) malformed();
            return tree_.name(raw.substr(split + 1), ns);
        }
        void declaration(Id doc) {
            using namespace xml_settings;
            pos_ += 5;
            skip_space();
            const auto start = pos_;
            Id decl = tree_.make(XDeclaration);
            unsigned stage = 0;
            while (true) {
                if (take(u"?>")) break;
                const auto key = token();
                Slot slot;
                if (!stage && key == u"version") { slot = VersionId; stage = 1; }
                else if (stage == 1 && key == u"encoding") { slot = EncodingId; stage = 2; }
                else if ((stage == 1 || stage == 2) && key == u"standalone") { slot = StandaloneId; stage = 3; }
                else malformed();
                skip_space();
                if (!take(u"=")) malformed();
                skip_space();
                const auto quote = peek();
                if (quote != u'"' && quote != 39) malformed();
                const auto begin = ++pos_;
                while (peek() && peek() != quote) ++pos_;
                if (!peek()) malformed();
                const auto value = input_.substr(begin, pos_ - begin);
                ++pos_;
                if (slot == VersionId && value != u"1.0") malformed();
                if (slot == StandaloneId && value != u"yes" && value != u"no") malformed();
                if (slot == EncodingId) {
                    if (value.empty()) malformed();
                    for (size_t i = 0; i < value.size(); ++i) {
                        const auto unit = value[i];
                        if ((unit >= u'a' && unit <= u'z') || (unit >= u'A' && unit <= u'Z')) continue;
                        if (i && ((unit >= u'0' && unit <= u'9') || unit == u'-' || unit == u'.' || unit == u'_'))
                            continue;
                        malformed();
                    }
                }
                const auto word = tree_.str(value);
                tree_.put(decl, slot, word);
                const auto attr = tree_.make(XAttribute, word, tree_.name(key, tree_.space(u"")));
                tree_.put(attr, QuoteMark, quote);
                tree_.attach(decl, attr);
                if (!skip_space() && peek() != u'?') malformed();
            }
            if (!stage) malformed();
            tree_.put(decl, Content, tree_.str(input_.substr(start, pos_ - start - 2)));
            tree_.put(doc, DeclarationId, decl);
        }
        struct FieldValue { Text raw; Id word; };
        void attributes(Id element) {
            using namespace xml_settings;
            std::vector<FieldValue> items;
            while (skip_space() && peek() != u'/' && peek() != u'>') {
                if (items.size() >= 4096) exhausted();
                const auto first = pos_;
                const auto raw = token();
                skip_space();
                if (!take(u"=")) malformed();
                skip_space();
                const auto quote = peek();
                if (quote != u'"' && quote != u'\'') malformed();
                ++pos_;
                const auto data = characters(quote);
                if (peek() != quote) malformed();
                ++pos_;
                if (attribute_bytes_) {
                    size_t bytes = 0;
                    for (size_t i = first; i < pos_; ++i) {
                        const auto ch = input_[i];
                        bytes += ch < 0x80 ? 1 : ch < 0x800 || (ch >= 0xd800 && ch <= 0xdfff) ? 2 : 3;
                    }
                    if (bytes > attribute_bytes_) malformed();
                }
                Id key = 0;
                if (raw == u"xmlns") key = tree_.name(raw, tree_.space(u""));
                if (raw.substr(0, 6) == u"xmlns:")
                    key = tree_.name(raw.substr(6), tree_.space(xmlns_uri));
                const auto value = tree_.str(data);
                if (key) {
                    try { tree_.validate_field(key, value); }
                    catch (const StorageError& error) {
                        if (error.status != 6) throw;
                        malformed();
                    }
                }
                const auto word = tree_.make(XAttribute, value, key);
                tree_.put(word, QuoteMark, quote);
                const auto colon = raw.find(u':');
                tree_.put(word, LexicalPrefix, tree_.str(colon == Text::npos ? Text{} : raw.substr(0, colon)));
                tree_.attach(element, word);
                items.push_back({raw, word});
            }
            // All declarations on the tag are in scope, including those
            // lexically following an attribute that uses their prefix.
            for (const auto& item : items) {
                Id key = tree_.at(item.word, Label);
                if (!key) {
                    key = resolve(element, item.raw, true);
                    tree_.put(item.word, Label, key);
                }
                if (tree_.find(element, key, true) != item.word) malformed();
            }
        }
        Id element(Id parent, unsigned depth) {
            using namespace xml_settings;
            if (depth > max_depth) exhausted();
            if (!take(u"<")) malformed();
            const auto raw = token();
            const auto id = tree_.make(XElement);
            tree_.attach(parent, id);
            attributes(id);
            const auto key = resolve(id, raw, false);
            tree_.put(id, Label, key);
            const auto colon = raw.find(u':');
            tree_.put(id, LexicalPrefix, tree_.str(colon == Text::npos ? Text{} : raw.substr(0, colon)));
            if (take(u"/>")) return id;
            if (!take(u">")) malformed();
            while (!take(u"</")) {
                if (!peek()) malformed();
                if (special(id)) continue;
                if (take(u"<![CDATA[")) {
                    tree_.attach(id, tree_.make(XCData, tree_.str(through(u"]]>"))));
                } else if (peek() == u'<') {
                    element(id, depth + 1);
                } else {
                    const auto value = characters(u'<');
                    if (preserve_ || !std::all_of(value.begin(), value.end(), whitespace))
                        tree_.insert_text(id, tree_.str(value), false);
                }
            }
            if (token() != raw) malformed();
            skip_space();
            if (!take(u">")) malformed();
            if (!tree_.at(id, Head)) tree_.put(id, ExplicitEnd, 1);
            return id;
        }

    public:
        ReaderState(Tree& tree, Text input, bool preserve, bool reject_dtd, size_t attribute_bytes)
            : tree_(tree), input_(input), preserve_(preserve), reject_dtd_(reject_dtd),
              attribute_bytes_(attribute_bytes) {}
        Id parse_document(bool document) {
            const auto doc = tree_.make(xml_settings::XDocument);
            Id root = 0;
            if (input_.substr(0, 5) == u"<?xml" && input_.size() > 5 && whitespace(input_[5]))
                declaration(doc);
            while (peek()) {
                const auto start = pos_;
                if (skip_space()) {
                    if (preserve_ && document)
                        tree_.insert_text(doc, tree_.str(input_.substr(start, pos_ - start)), false);
                } else if (!special(doc)) {
                    if (root) malformed();
                    root = element(doc, 1);
                }
            }
            if (!root) malformed();
            if (document) return doc;
            tree_.detach(root);
            return root;
        }
    };

    Id parse(Text value, Id options, bool document, bool reject_dtd = false, size_t attribute_bytes = 0) {
        if (options & ~1u) unsupported_tree();
        if (value.size() > max_text) exhausted();
        check(CheckChars, value);
        std::u16string normalized;
        if (value.find(u'\r') != Text::npos) {
            for (size_t i = 0; i < value.size(); ++i) {
                if (value[i] == u'\r') {
                    normalized += u'\n';
                    if (i + 1 < value.size() && value[i + 1] == u'\n') ++i;
                } else normalized += value[i];
            }
            value = normalized;
        }
        const auto checkpoint = arena_.values_.size();
        try {
            return ReaderState(*this, value, (options & 1u) != 0, reject_dtd, attribute_bytes).parse_document(document);
        } catch (...) {
            arena_.values_.resize(checkpoint);
            throw;
        }
    }
