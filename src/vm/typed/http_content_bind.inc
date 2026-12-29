// This binder handles only detached messages and byte-backed data. No
// transports are constructed. HttpContent.CopyTo accepts a null context.
namespace http_body {
using namespace network_option;
using http_record::record;
enum class Op : uint32_t { Create, Headers, GetContent, SetContent, Dispose, Read, Copy, Add };

bool bind(const BindingRequest& request, uint32_t owner, Call& result) {
    if (!http_content(owner) && owner != Request && owner != Reply) return false;
    auto shape = request.shape;
    const auto name = request.name;
    constexpr Type body = record(Content), encoding{Kind::Encoding}, media = record(Media);
    constexpr Type array{Kind::ByteArray}, cancel{Kind::CancelToken};
    const auto bind_call = [&](Op op, Type type, std::initializer_list<Type> args) {
        result = {{type, args, true}, record(owner), request.token,
                  op == Op::Create ? Builtin::IPAddressCtor : Builtin::Uri,
                  content_operation_base | static_cast<uint32_t>(op)};
        return true;
    };
    const auto reference = [&](uint32_t type) {
        uint32_t token = 0;
        return shape.take({0x12}) && shape.type_ref(token) &&
               network_option::identity(request.module, token & 0xffffffu) == type;
    };
    if (name == "Dispose")
        return shape.end({0x20, 0, 1}) && bind_call(Op::Dispose, {}, {});
    if (owner == Request || owner == Reply) {
        if (name == "get_Content")
            return shape.take({0x20, 0}) && reference(Content) && shape.end() &&
                   bind_call(Op::GetContent, body, {});
        return name == "set_Content" && shape.take({0x20, 1, 1}) && reference(Content) &&
               shape.end() && bind_call(Op::SetContent, {}, {body});
    }
    if (name == ".ctor") {
        if (owner == BytesBody) {
            if (shape.end({0x20, 1, 1, 29, 5})) return bind_call(Op::Create, {}, {array});
            return shape.end({0x20, 3, 1, 29, 5, 8, 8}) && bind_call(Op::Create, {}, {array, integer, integer});
        }
        if (owner == MemoryBody)
            return shape.take({0x20, 1, 1, 0x15, 0x11}) && shape.runtime("ReadOnlyMemory`1") &&
                   shape.end({1, 5}) && bind_call(Op::Create, {}, {{Kind::ReadOnlyByteMemory}});
        if (owner == TextBody) {
            if (shape.end({0x20, 1, 1, 14})) return bind_call(Op::Create, {}, {text});
            if (shape.take({0x20, 2, 1, 14, 0x12})) {
                if (shape.runtime("Encoding", "System.Text") && shape.end())
                    return bind_call(Op::Create, {}, {text, encoding});
                uint32_t token = 0;
                return shape.type_ref(token) && shape.end() &&
                       network_option::identity(request.module, token & 0xffffffu) == Media &&
                       bind_call(Op::Create, {}, {text, media});
            }
            if (!shape.take({0x20, 3, 1, 14, 0x12}) || !shape.runtime("Encoding", "System.Text")) return false;
            if (shape.end({14})) return bind_call(Op::Create, {}, {text, encoding, text});
            return reference(Media) && shape.end() && bind_call(Op::Create, {}, {text, encoding, media});
        }
        if (owner == Multipart || owner == FormData) {
            if (shape.end({0x20, 0, 1})) return bind_call(Op::Create, {}, {});
            if (shape.end({0x20, 1, 1, 14})) return bind_call(Op::Create, {}, {text});
            return owner == Multipart && shape.end({0x20, 2, 1, 14, 14}) && bind_call(Op::Create, {}, {text, text});
        }
        return false;
    }
    if (name == "Add" && (owner == Multipart || owner == FormData)) {
        if (shape.take({0x20, 1, 1}))
            return reference(Content) && shape.end() && bind_call(Op::Add, {}, {body});
        if (owner != FormData) return false;
        if (shape.take({0x20, 2, 1}))
            return reference(Content) && shape.end({14}) && bind_call(Op::Add, {}, {body, text});
        return shape.take({0x20, 3, 1}) && reference(Content) && shape.end({14, 14}) &&
               bind_call(Op::Add, {}, {body, text, text});
    }
    if (owner != Content) return false;
    if (name == "get_Headers")
        return shape.take({0x20, 0}) && reference(ContentHeaders) && shape.end() &&
               bind_call(Op::Headers, record(ContentHeaders), {});
    if (name == "ReadAsStream") {
        const bool plain = shape.take({0x20, 0});
        if ((!plain && !shape.take({0x20, 1})) || !shape.take({0x12}) ||
            !shape.runtime("Stream", "System.IO")) return false;
        if (plain) return shape.end() && bind_call(Op::Read, io_record::stream_type, {});
        return shape.take({0x11}) && shape.runtime("CancellationToken", "System.Threading") &&
               shape.end() && bind_call(Op::Read, io_record::stream_type, {cancel});
    }
    return name == "CopyTo" && shape.take({0x20, 3, 1, 0x12}) && shape.runtime("Stream", "System.IO") &&
           reference(TransportContext) && shape.take({0x11}) &&
           shape.runtime("CancellationToken", "System.Threading") && shape.end() &&
           bind_call(Op::Copy, {}, {io_record::stream_type, record(TransportContext), cancel});
}
}  // namespace http_body
