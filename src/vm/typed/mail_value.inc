namespace {
namespace mail {
Text trim(Text value) {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
    return value;
}
bool ascii(Text value) {
    return std::all_of(value.begin(), value.end(), [](char16_t c) { return c < 128; });
}
[[noreturn]] void invalid() { throw UriFailure{"System.FormatException", {}}; }
Text token(Text& input, char16_t split) {
    bool quote = false;
    for (size_t i = 0; i < input.size(); ++i) {
        if (quote && input[i] == '\\') { ++i; continue; }
        if (input[i] == '"') quote = !quote;
        if (quote || input[i] != split) continue;
        const auto part = trim(input.substr(0, i));
        input.remove_prefix(i + 1);
        if (split == ',' && trim(input).empty()) invalid();
        return part;
    }
    if (quote) invalid();
    const auto part = trim(input);
    input = {};
    return part;
}
Text unquote(Text value) {
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
        return value.substr(1, value.size() - 2);
    return value;
}
bool media(Text value) {
    const auto slash = value.find('/');
    return slash != Text::npos && http_token(value.substr(0, slash)) && http_token(value.substr(slash + 1));
}
}  // namespace mail
}  // namespace

// Mail records describe local values only. Each list is a handle, so aliases
// retain membership independently of vector reallocations or draft edits.
Number UriValues::invoke_mail(const Call& call, uint32_t receiver, const Arguments& args,
                              StringPool& strings, Bytes& bytes, io_record::MemoryStreams& streams) {
    using namespace network_option;
    using Action = mail::Action;
    const auto action = static_cast<Action>(call.id & 255u);
    const auto owner = call.owner.token;
    const auto a = static_cast<uint32_t>(args[0].bits);
    const auto b = static_cast<uint32_t>(args[1].bits);
    const auto c = static_cast<uint32_t>(args[2].bits);
    const auto d = static_cast<uint32_t>(args[3].bits);
    const auto& params = call.signature.parameters;
    const auto str = [&](uint32_t id) -> Text { return id ? strings.text(id) : Text{}; };
    const auto publish_mail = [&](const NetworkOption& item) {
        if (options_.size() >= 8192) throw StorageError{7, "mail record limit"};
        options_.push_back(item);
        return static_cast<uint32_t>(options_.size());
    };
    const auto entry = [&](uint32_t id) -> NetworkOption& {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > options_.size()) throw StorageError{3, "invalid mail record"};
        return options_[id - 1];
    };
    const auto result = [](uint32_t id) { return Number{Kind::IoRecord, id}; };
    const auto require = [](uint32_t id, Text parameter) {
        if (!id) throw UriFailure{"System.ArgumentNullException", parameter};
    };
    const auto mailbox = [&](Text value, Text label) {
        if (value.empty()) throw UriFailure{"System.ArgumentException", u"address"};
        if (value.find_first_of(u"\r\n") != Text::npos) mail::invalid();
        value = mail::trim(value);
        const auto open = value.rfind('<');
        if (open != Text::npos) {
            if (value.back() != '>') mail::invalid();
            if (label.empty()) label = mail::trim(value.substr(0, open));
            value = mail::trim(value.substr(open + 1, value.size() - open - 2));
        }
        const auto at = value.rfind('@');
        if (!at || at == Text::npos || at + 1 == value.size()) mail::invalid();
        const auto user = value.substr(0, at), host = value.substr(at + 1);
        const auto atom = [](Text part) {
            return part.front() != '.' && part.find(u"..") == Text::npos &&
                   part.find_first_of(u"@ \t<>\\\",;:()[]") == Text::npos;
        };
        if (!atom(user) && !(user.size() >= 2 && user.front() == '"' && user.back() == '"')) mail::invalid();
        if (!atom(host) && !(host.size() >= 2 && host.front() == '[' && host.back() == ']')) mail::invalid();
        NetworkOption item{Mailbox, 0, 0, 0};
        item.values[0] = strings.create(value);
        item.values[1] = strings.create(user);
        item.values[2] = strings.create(host);
        item.values[3] = strings.create(mail::unquote(label));
        return publish_mail(item);
    };
    const auto append = [&](uint32_t list, uint32_t input) {
        require(input, u"addresses");
        auto rest = str(input);
        if (rest.empty()) throw UriFailure{"System.ArgumentException", u"addresses"};
        std::vector<uint32_t> parsed;
        while (!rest.empty()) parsed.push_back(mailbox(mail::token(rest, ','), {}));
        if (mail_links_.size() + parsed.size() > 8192) throw StorageError{7, "mail list limit"};
        for (const auto id : parsed) mail_links_.push_back({list, id});
    };
    const auto mime = [&](uint32_t kind, Text input) {
        NetworkOption item{kind, 0, 0, 0};
        auto& values = item.values;
        const auto content = kind == MimeContent;
        const auto primary = mail::token(input, ';');
        if (content ? !mail::media(primary) : !http_token(primary)) mail::invalid();
        values[content ? 2 : 0] = strings.create(primary);
        if (!content) values[3] = values[4] = UINT32_MAX;
        while (!input.empty()) {
            auto pair = mail::token(input, ';');
            std::u16string key(mail::token(pair, '='));
            if (pair.empty() || !http_token(key)) mail::invalid();
            for (auto& ch : key) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char16_t>(ch + 32);
            const auto value = mail::unquote(mail::trim(pair));
            if (content && key == u"charset") values[1] = strings.create(value);
            else if (content && key == u"boundary") values[0] = strings.create(value);
            else if (content && key == u"name") values[3] = strings.create(value);
            else if (!content && key == u"filename") values[2] = strings.create(value);
            else if (!content && key == u"size") {
                uint64_t size = 0;
                if (value.empty()) mail::invalid();
                for (const auto digit : value) {
                    if (digit < '0' || digit > '9' || size > (uint64_t{INT64_MAX} - (digit - '0')) / 10)
                        mail::invalid();
                    size = size * 10 + (digit - '0');
                }
                values[3] = static_cast<uint32_t>(size);
                values[4] = static_cast<uint32_t>(size >> 32);
            } else throw StorageError{5, "unsupported MIME parameter"};
        }
        return publish_mail(item);
    };
    const auto set_message = [&](NetworkOption& item, uint32_t slot, uint32_t id) {
        if (slot && str(id).find_first_of(u"\r\n") != Text::npos)
            throw UriFailure{"System.ArgumentException", {}};
        auto& codec = item.values[slot ? 7 : 6];
        if (!codec && id) {
            if (!mail::ascii(str(id))) codec = shared_utf8_encoding();
            else if (!slot) codec = 1; // Encoding.ASCII
        }
        item.values[slot] = id ? id : strings.create(u"");
    };
    if (action == Action::Add) {
        if (entry(receiver).owner != Mailboxes) throw StorageError{3, "invalid mailbox list"};
        append(receiver, a);
        return {};
    }
    if (action == Action::New || action == Action::FromText) {
        NetworkOption item{owner, 0, 0, 0};
        if (owner == Mailbox) {
            require(a, u"address");
            return result(mailbox(str(a), str(b)));
        }
        if (owner == Mailboxes) return result(publish_mail(item));
        if (owner == MimeContent || owner == MimeDisposition) {
            require(a, owner == MimeContent ? u"contentType" : u"disposition");
            if (str(a).empty() && owner == MimeContent)
                throw UriFailure{"System.ArgumentException", u"contentType"};
            return result(mime(owner, str(a)));
        }
        if (owner == MailDraft) {
            require(a, u"from");
            require(b, u"to");
            item.values[0] = strings.create(u"");
            item.values[4] = UINT32_MAX;
            item.first = publish_mail({MailDraft, 0, 0, 0});
            const auto to = publish_mail({Mailboxes, 0, 0, 0});
            entry(item.first).values[0] = to;
            if (params[0].kind == Kind::String) {
                if (str(a).empty() || str(b).empty())
                    throw UriFailure{"System.ArgumentException", str(a).empty() ? u"from" : u"to"};
                item.values[9] = mailbox(str(a), {});
                append(to, b);
            } else {
                item.values[9] = a;
                if (mail_links_.size() >= 8192) throw StorageError{7, "mail list limit"};
                mail_links_.push_back({to, b});
            }
            if (params.size() == 4) {
                set_message(item, 5, c);
                set_message(item, 0, d);
            }
            return result(publish_mail(item));
        }
        const bool attachment = owner == MailAttachment;
        const bool from_text = action == Action::FromText;
        const bool supplied = params.size() > 1 && params[1].kind == Kind::IoRecord;
        require(a, from_text ? u"content" : u"stream");
        auto& values = item.values;
        if (supplied && b) {
            values[0] = b;
            values[5] = entry(b).values[3];
        } else {
            const auto media = from_text ? (attachment ? d : c) : (attachment ? c : b);
            values[0] = mime(MimeContent, media ? str(media) :
                             from_text ? u"text/plain" : u"application/octet-stream");
            if (attachment && !supplied) {
                values[5] = b;
                entry(values[0]).values[3] = b;
            }
        }
        values[3] = 1; // Base64
        if (from_text) {
            auto codec = attachment ? c : b;
            if (supplied) {
                codec = 0;
                const auto charset = str(entry(values[0]).values[1]);
                if (charset == u"utf-8") codec = shared_utf8_encoding();
                else if (charset == u"us-ascii") codec = 1;
                else if (!charset.empty()) throw StorageError{5, "unsupported MIME character set"};
            }
            if (!codec) codec = mail::ascii(str(a)) ? 1 : shared_utf8_encoding();
            entry(values[0]).values[1] = strings.create(encoding_web_name(codec));
            values[3] = (codec & 7u) >= 3 ? 1 : 0;
            const auto data = encode_string_bytes(codec, str(a), bytes);
            values[2] = streams.create(bytes, true, 1, {data, 0, 0, 0, 0});
        } else values[2] = a;
        if (attachment) values[4] = mime(MimeDisposition, u"attachment");
        return result(publish_mail(item));
    }
    const auto actual = entry(receiver).owner;
    const bool part = actual >= MailAttachment && actual <= MailResource;
    if (owner != actual && !(owner == PartBase && part)) throw StorageError{3, "invalid mail receiver"};
    if (action >= Action::Count && action <= Action::Replace) {
        if (action == Action::Push) {
            if (entry(receiver).local) throw UriFailure{"System.ObjectDisposedException", {}};
            require(a, u"item");
            if (mail_links_.size() >= 8192) throw StorageError{7, "mail list limit"};
            mail_links_.push_back({receiver, a});
            return {};
        }
        if (action == Action::Clear) {
            if (entry(receiver).local) throw UriFailure{"System.ObjectDisposedException", {}};
            mail_links_.erase(std::remove_if(mail_links_.begin(), mail_links_.end(),
                [receiver](MailLink link) { return link.list == receiver; }), mail_links_.end());
            return {};
        }
        uint32_t n = 0;
        for (auto it = mail_links_.begin(); it != mail_links_.end(); ++it) {
            if (it->list != receiver) continue;
            if (n++ != a || action == Action::Count) continue;
            if (action == Action::At) return result(it->item);
            if (entry(receiver).local) throw UriFailure{"System.ObjectDisposedException", {}};
            if (action == Action::Erase) mail_links_.erase(it);
            else {
                require(b, u"item");
                it->item = b;
            }
            return {};
        }
        if (action == Action::Count) return {Kind::I32, n};
        throw UriFailure{"System.ArgumentOutOfRangeException", u"index"};
    }
    if (action == Action::Dispose) {
        // The hierarchy is acyclic: draft -> attachment or view -> linked
        // resource. Disposing shared parts closes each underlying stream once.
        const auto dispose = [&](auto&& self, uint32_t id) -> void {
            if (!id || entry(id).local) return;
            auto& node = entry(id);
            node.local = 1;
            if (node.owner == MailDraft && node.first) {
                self(self, entry(node.first).values[4]);
                self(self, entry(node.first).values[5]);
            } else if (node.owner >= MailAttachments) {
                for (const auto& link : mail_links_) if (link.list == id) self(self, link.item);
            } else if (node.owner >= MailAttachment && node.owner <= MailResource) {
                if (node.owner == MailView) self(self, node.values[8]);
                streams.invoke(bytes, node.values[2], io_record::StreamOp::Close, 0, 0, 0);
            }
        };
        dispose(dispose, receiver);
        return {};
    }

    const auto write = action >= Action::Set;
    const auto index = static_cast<uint32_t>(action) - (write ? 128 : 16);
    if (index >= std::size(mail::properties)) throw StorageError{3, "invalid mail property"};
    const auto& property = mail::properties[index];
    const auto slot = property.slot;
    if (owner == MailDraft && (property.type >= Mailboxes || property.name == "ReplyTo")) {
        auto groups = entry(receiver).first;
        if (!groups) {
            groups = publish_mail({MailDraft, 0, 0, 0});
            entry(receiver).first = groups;
        }
        auto id = entry(groups).values[slot];
        if (!id) {
            id = publish_mail({slot == 3 ? Mailboxes : property.type, 0, 0, 0});
            entry(groups).values[slot] = id;
        }
        if (property.name != "ReplyTo") return result(id);
        if (!write) {
            for (const auto& link : mail_links_) if (link.list == id) return result(link.item);
            return result(0);
        }
        mail_links_.erase(std::remove_if(mail_links_.begin(), mail_links_.end(),
                           [id](MailLink link) { return link.list == id; }), mail_links_.end());
        if (a && mail_links_.size() >= 8192) throw StorageError{7, "mail list limit"};
        if (a) mail_links_.push_back({id, a});
        return {};
    }
    if (owner == MailView && slot == 8 && !entry(receiver).values[8]) {
        const auto id = publish_mail({MailResources, 0, 0, 0});
        entry(receiver).values[8] = id;
    }
    auto& item = entry(receiver);
    auto& value = item.values[slot];
    if (!write) {
        if (!value && owner == MailDraft && slot == 5) value = strings.create(u"");
        if (!value && owner == MimeContent && slot == 2) value = strings.create(u"application/octet-stream");
        if (!value && owner == PartBase && slot == 1)
            value = strings.create(new_guid_text());
        if (owner == PartBase && slot == 2 && item.local)
            throw UriFailure{"System.ObjectDisposedException", {}};
        return {call.signature.result.kind, value};
    }
    if (owner == MailDraft && (slot == 0 || slot == 5)) set_message(item, slot, a);
    else if (owner == MimeContent && slot == 2) {
        require(a, u"value");
        if (str(a).empty()) throw UriFailure{"System.ArgumentException", u"value"};
        if (!mail::media(str(a))) mail::invalid();
        value = a;
    } else if (owner == MimeContent && slot == 3) value = str(a).empty() ? 0 : a;
    else if (owner == MailAttachment && slot == 5) {
        entry(item.values[0]).values[3] = str(a).empty() ? 0 : a;
        value = a;
    } else if (owner == PartBase && slot == 1 && str(a).find_first_of(u"<>") != Text::npos)
        throw UriFailure{"System.ArgumentException", u"value"};
    else if (owner == PartBase && slot == 3 && a > 2)
        throw UriFailure{"System.NotSupportedException", {}};
    else {
        if ((owner == PartBase && !slot) || (owner == MailDraft && slot == 9)) require(a, u"value");
        value = a;
    }
    return {};
}
