namespace mail {
using namespace network_option;
enum class Action : uint32_t { New, FromText, Add, Dispose, Count, At, Push, Clear, Erase, Replace, Get = 16, Set = 128 };
constexpr uint32_t encoding = 1, transfer = 2;
constexpr Type record(uint32_t owner) { return {Kind::IoRecord, owner}; }
struct Property {
    uint32_t owner;
    std::string_view name;
    uint32_t slot;
    uint32_t type = 0;
    bool readonly = false;
};
constexpr Property properties[] = {
    {Mailbox, "Address", 0, 0, true}, {Mailbox, "User", 1, 0, true},
    {Mailbox, "Host", 2, 0, true}, {Mailbox, "DisplayName", 3, 0, true},
    {MailDraft, "Subject", 5}, {MailDraft, "Body", 0}, {MailDraft, "BodyEncoding", 6, encoding},
    {MailDraft, "SubjectEncoding", 7, encoding}, {MailDraft, "HeadersEncoding", 8, encoding},
    {MailDraft, "From", 9, Mailbox}, {MailDraft, "Sender", 10, Mailbox},
    {MailDraft, "To", 0, Mailboxes, true}, {MailDraft, "CC", 1, Mailboxes, true},
    {MailDraft, "Bcc", 2, Mailboxes, true}, {MailDraft, "ReplyToList", 3, Mailboxes, true},
    {MailDraft, "ReplyTo", 3, Mailbox}, {MailDraft, "Attachments", 4, MailAttachments, true},
    {MailDraft, "AlternateViews", 5, MailViews, true},
    {MimeContent, "MediaType", 2}, {MimeContent, "Name", 3},
    {PartBase, "ContentType", 0, MimeContent}, {PartBase, "ContentId", 1},
    {PartBase, "ContentStream", 2, 3, true}, {PartBase, "TransferEncoding", 3, transfer},
    {MailAttachment, "ContentDisposition", 4, MimeDisposition, true},
    {MailAttachment, "Name", 5}, {MailAttachment, "NameEncoding", 6, encoding},
    {MailResource, "ContentLink", 7, 4}, {MailView, "BaseUri", 7, 4},
    {MailView, "LinkedResources", 8, MailResources, true}
};
static_assert(std::size(properties) < 112);
bool collection(const BindingRequest& request, Call& result) {
    const auto& tables = request.module.tables;
    const auto row = request.parent >> 3;
    if ((request.parent & 7u) != 4 || !row || row > tables.count(27)) return false;
    Shape parent(request.module, tables.blob(tables.get(27, row, 0)));
    uint32_t token = 0;
    if (!parent.take({0x15, 0x12}) || !parent.runtime("Collection`1", "System.Collections.ObjectModel") ||
        !parent.take({1, 0x12}) || !parent.type_ref(token) || !parent.end()) return false;
    const auto type = network_option::identity(request.module, token & 0xffffffu);
    const auto owner = type == Mailbox ? Mailboxes : type == MailAttachment ? MailAttachments :
                       type == MailView ? MailViews : type == MailResource ? MailResources : 0u;
    if (!owner) return false;
    const auto name = request.name;
    auto shape = request.shape;
    const auto accept = [&](Action action, Type output, std::initializer_list<Type> params) {
        result = {{output, params, true}, record(owner), request.token, Builtin::Uri,
                  mail_operation_base | static_cast<uint32_t>(action)};
        return true;
    };
    if (name == "get_Count") return shape.end({32, 0, 8}) && accept(Action::Count, integer, {});
    if (name == "get_Item") return shape.end({32, 1, 19, 0, 8}) && accept(Action::At, record(type), {integer});
    if (name == "Add") return shape.end({32, 1, 1, 19, 0}) && accept(Action::Push, {}, {record(type)});
    if (name == "Clear") return shape.end({32, 0, 1}) && accept(Action::Clear, {}, {});
    if (name == "RemoveAt") return shape.end({32, 1, 1, 8}) && accept(Action::Erase, {}, {integer});
    if (name == "set_Item")
        return shape.end({32, 2, 1, 8, 19, 0}) && accept(Action::Replace, {}, {integer, record(type)});
    return false;
}

bool bind(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) == 4) return collection(request, result);
    if ((request.parent & 7u) != 1) return false;
    const auto owner = network_option::identity(request.module, request.parent >> 3);
    if (owner < MimeContent || (owner > MailDraft && owner < Mailbox) || owner > MailResources)
        return false;
    auto shape = request.shape;
    const auto name = request.name;
    constexpr Type address = record(Mailbox), content = record(MimeContent), codec{Kind::Encoding};
    const auto accept = [&](Action action, Type output, std::initializer_list<Type> params) {
        result = {{output, params, action != Action::FromText}, record(owner), request.token,
                  action == Action::New ? Builtin::IPAddressCtor : Builtin::Uri,
                  mail_operation_base | static_cast<uint32_t>(action)};
        return true;
    };
    const auto reference = [&](uint32_t type) {
        uint32_t token = 0;
        return shape.take({0x12}) && shape.type_ref(token) &&
               network_option::identity(request.module, token & 0xffffffu) == type;
    };
    const auto is_encoding = [&]() { return shape.take({0x12}) && shape.runtime("Encoding", "System.Text"); };
    if (name == ".ctor") {
        if (owner == Mailbox) {
            if (shape.end({0x20, 1, 1, 14})) return accept(Action::New, {}, {text});
            if (shape.end({0x20, 2, 1, 14, 14})) return accept(Action::New, {}, {text, text});
            return shape.take({0x20, 3, 1, 14, 14}) && is_encoding() && shape.end() &&
                   accept(Action::New, {}, {text, text, codec});
        }
        if (owner == MailDraft) {
            if (shape.end({0x20, 2, 1, 14, 14})) return accept(Action::New, {}, {text, text});
            if (shape.end({0x20, 4, 1, 14, 14, 14, 14}))
                return accept(Action::New, {}, {text, text, text, text});
            return shape.take({0x20, 2, 1}) && reference(Mailbox) && reference(Mailbox) && shape.end() &&
                   accept(Action::New, {}, {address, address});
        }
        if (owner == Mailboxes) return shape.end({0x20, 0, 1}) && accept(Action::New, {}, {});
        if (owner == MimeContent || owner == MimeDisposition)
            return shape.end({0x20, 1, 1, 14}) && accept(Action::New, {}, {text});
        if (owner < MailAttachment || owner > MailResource) return false;
        const bool single = shape.take({0x20, 1, 1});
        const bool pair = !single && shape.take({0x20, 2, 1});
        if (!single && !pair && !shape.take({0x20, 3, 1})) return false;
        if (!shape.take({0x12}) || !shape.runtime("Stream", "System.IO")) return false;
        constexpr auto stream = io_record::stream_type;
        if (single) return owner != MailAttachment && shape.end() && accept(Action::New, {}, {stream});
        if (!pair) return owner == MailAttachment && shape.end({14, 14}) &&
                          accept(Action::New, {}, {stream, text, text});
        if (shape.end({14})) return accept(Action::New, {}, {stream, text});
        return reference(MimeContent) && shape.end() && accept(Action::New, {}, {stream, content});
    }
    if ((owner == MailAttachment && name == "CreateAttachmentFromString") ||
        (owner == MailView && name == "CreateAlternateViewFromString") ||
        (owner == MailResource && name == "CreateLinkedResourceFromString")) {
        const bool attachment = owner == MailAttachment;
        const auto output = record(owner);
        if (shape.take({0, 2})) {
            if (!reference(owner) || !shape.take({14})) return false;
            if (attachment && shape.end({14})) return accept(Action::FromText, output, {text, text});
            return reference(MimeContent) && shape.end() && accept(Action::FromText, output, {text, content});
        }
        if (!attachment && shape.take({0, 1}))
            return reference(owner) && shape.end({14}) && accept(Action::FromText, output, {text});
        if (!shape.take({0, static_cast<uint8_t>(attachment ? 4 : 3)}) || !reference(owner) ||
            !shape.take({14}) || (attachment && !shape.take({14})) || !is_encoding() || !shape.end({14}))
            return false;
        if (attachment) return accept(Action::FromText, output, {text, text, codec, text});
        return accept(Action::FromText, output, {text, codec, text});
    }
    if (name == "Add" && owner == Mailboxes)
        return shape.end({0x20, 1, 1, 14}) && accept(Action::Add, {}, {text});
    if (name == "Dispose" && (owner == MailDraft || owner == PartBase || owner >= MailAttachments))
        return shape.end({0x20, 0, 1}) && accept(Action::Dispose, {}, {});
    const bool write = name.substr(0, 4) == "set_";
    if (write ? !shape.take({0x20, 1, 1}) : name.substr(0, 4) != "get_" || !shape.take({0x20, 0}))
        return false;
    for (uint32_t i = 0; i < std::size(properties); ++i) {
        const auto& prop = properties[i];
        if (prop.owner != owner || prop.name != name.substr(4) || (write && prop.readonly)) continue;
        auto type = text;
        if (!prop.type) {
            if (!shape.take({14})) return false;
        } else if (prop.type == encoding) {
            if (!is_encoding()) return false;
            type = codec;
        } else if (prop.type == transfer) {
            uint32_t token = 0;
            if (!shape.take({0x11}) || !shape.type_ref(token) ||
                !assembly_type_ref(request.module, token & 0xffffffu, "TransferEncoding",
                                   "System.Net.Mime", exception_catalog::Scope::NetMail)) return false;
            type = integer;
        } else if (prop.type == 3) {
            if (!shape.take({0x12}) || !shape.runtime("Stream", "System.IO")) return false;
            type = io_record::stream_type;
        } else if (prop.type == 4) {
            if (!shape.take({0x12}) || !shape.runtime("Uri")) return false;
            type = uri;
        } else {
            if (!reference(prop.type)) return false;
            type = record(prop.type);
        }
        if (!shape.end()) return false;
        if (write) return accept(static_cast<Action>(128 + i), {}, {type});
        return accept(static_cast<Action>(16 + i), type, {});
    }
    return false;
}
}  // namespace mail
