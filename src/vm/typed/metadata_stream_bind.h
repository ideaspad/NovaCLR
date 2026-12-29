#ifndef NOVACLR_VM_TYPED_METADATA_STREAM_BIND_H
#define NOVACLR_VM_TYPED_METADATA_STREAM_BIND_H

#include "vm/typed/symbol_bind.h"

namespace novaclr::vm::typed::symbols {

enum class StreamOp : uint32_t {
    Create = static_cast<uint32_t>(Op::Create),
    Length = 0x200, Options, Version, KindOf, IsAssembly, Module, Name, Mvid, Generation, GenerationId, BaseGenerationId,
    String, UserString, NameBlob, Guid, BlobBytes, BlobReader, StringReader,
    HeapOffset, HeapSize, Rows, Next, Resolve, Token, Row, Offset,
    Assembly, AssemblyName, Culture, PublicKey, Flags, Algorithm, Comparer, Equals, StartsWith
};

inline bool bind_stream(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 1 ||
        request.forwarding_exception || request.int_comparer) return false;
    const auto rid = request.parent >> 3;
    const auto owner = projected(request.module, rid);
    const bool instance = frame_only(owner) && owner != value(Reader);
    const bool extension = !instance && metadata_handle::reference(request.module, rid, "MetadataReaderExtensions", ecma);
    if (!instance && !extension && !metadata_handle::reference(request.module, rid, "MetadataTokens", ecma)) return false;
    auto sig = request.shape;
    const auto name = request.name;
    const auto add = [&](StreamOp op, Type output, std::initializer_list<Type> inputs = {}) {
        result = {{output, inputs, instance}, owner, request.token, Builtin::SymbolData, static_cast<uint32_t>(op)};
        return true;
    };
    namespace mh = metadata_handle;
    if (owner == value(StringComparison)) {
        if (name != "StartsWith" && name != "Equals") return false;
        const bool ignore = sig.take({0x20, 3, 2});
        if (!ignore && !sig.take({0x20, 2, 2})) return false;
        const auto tag = mh::take_type(sig);
        if (tag != mh::string && (name == "StartsWith" || (tag != mh::name_space && tag != mh::document_name)))
            return false;
        const auto op = name == "StartsWith" ? StreamOp::StartsWith : StreamOp::Equals;
        if (ignore) return sig.end({14, 2}) && add(op, integer, {mh::value(tag), text, integer});
        return sig.end({14}) && add(op, integer, {mh::value(tag), text});
    }
    if (owner == value(AssemblyRow)) {
        if (!sig.take({0x20, 0})) return false;
        if (name == "get_Flags" || name == "get_HashAlgorithm") {
            uint32_t token = 0;
            const bool flags = name == "get_Flags";
            return sig.take({0x11}) && sig.type_ref(token) && sig.end() &&
                   mh::reference(sig.module(), token & 0xffffffu, flags ? "AssemblyFlags" : "AssemblyHashAlgorithm",
                                 "System.Reflection") && add(flags ? StreamOp::Flags : StreamOp::Algorithm, integer);
        }
        const auto tag = mh::take_type(sig);
        if (!sig.end()) return false;
        if (name == "get_Name" && tag == mh::string) return add(StreamOp::AssemblyName, mh::value(tag));
        if (name == "get_Culture" && tag == mh::string) return add(StreamOp::Culture, mh::value(tag));
        return name == "get_PublicKey" && tag == mh::blob && add(StreamOp::PublicKey, mh::value(tag));
    }
    if (owner == value(ModuleRow)) {
        if (name == "get_Generation" && sig.end({0x20, 0, 8})) return add(StreamOp::Generation, integer);
        if (!sig.take({0x20, 0})) return false;
        const auto tag = mh::take_type(sig);
        if (!sig.end()) return false;
        if (name == "get_Name" && tag == mh::string) return add(StreamOp::Name, mh::value(tag));
        if (tag != mh::guid) return false;
        if (name == "get_Mvid") return add(StreamOp::Mvid, mh::value(tag));
        if (name == "get_GenerationId") return add(StreamOp::GenerationId, mh::value(tag));
        if (name == "get_BaseGenerationId") return add(StreamOp::BaseGenerationId, mh::value(tag));
        return false;
    }
    if (owner == stream_reader) {
        if (name == ".ctor") {
            if (sig.end({0x20, 2, 1, 0x0f, 5, 8})) return add(StreamOp::Create, {}, {{Kind::StackPtr}, integer});
            return sig.take({0x20, 3, 1, 0x0f, 5, 8}) && enumeration(sig, "MetadataReaderOptions") &&
                   sig.end() && add(StreamOp::Create, {}, {{Kind::StackPtr}, integer, integer});
        }
        if (name == "get_MetadataLength" && sig.end({0x20, 0, 8})) return add(StreamOp::Length, integer);
        if (name == "get_MetadataVersion" && sig.end({0x20, 0, 14})) return add(StreamOp::Version, text);
        if (name == "get_IsAssembly" && sig.end({0x20, 0, 2})) return add(StreamOp::IsAssembly, integer);
        if (name == "get_Options") return sig.take({0x20, 0}) && enumeration(sig, "MetadataReaderOptions") &&
                                         sig.end() && add(StreamOp::Options, integer);
        if (name == "get_MetadataKind") return sig.take({0x20, 0}) && enumeration(sig, "MetadataKind") &&
                                              sig.end() && add(StreamOp::KindOf, integer);
        if (name == "get_StringComparer")
            return sig.take({0x20, 0}) && take(sig, value(StringComparison)) && sig.end() &&
                   add(StreamOp::Comparer, value(StringComparison));
        if (name == "GetAssemblyDefinition")
            return sig.take({0x20, 0}) && take(sig, value(AssemblyRow)) && sig.end() &&
                   add(StreamOp::Assembly, value(AssemblyRow));
        if (name == "GetModuleDefinition")
            return sig.take({0x20, 0}) && take(sig, value(ModuleRow)) && sig.end() && add(StreamOp::Module, value(ModuleRow));
        if (name == "GetGuid") return sig.take({0x20, 1, 0x11}) && sig.runtime("Guid") &&
            mh::take_type(sig) == mh::guid && sig.end() && add(StreamOp::Guid, {Kind::GuidValue}, {mh::value(mh::guid)});
        if (name == "GetBlobBytes") return sig.take({0x20, 1, 0x1d, 5}) && mh::take_type(sig) == mh::blob &&
            sig.end() && add(StreamOp::BlobBytes, array, {mh::value(mh::blob)});
        if (name == "GetBlobReader") {
            if (!sig.take({0x20, 1}) || !take(sig, value(Reader))) return false;
            const auto input = mh::take_type(sig);
            return sig.end() && (input == mh::blob || input == mh::string) &&
                   add(input == mh::blob ? StreamOp::BlobReader : StreamOp::StringReader,
                       value(Reader), {mh::value(input)});
        }
        if (!sig.take({0x20, 1, 14})) return false;
        const auto input = mh::take_type(sig);
        if (!sig.end()) return false;
        if (name == "GetString" && (input == mh::string || input == mh::name_space))
            return add(StreamOp::String, text, {mh::value(input)});
        if (name == "GetString" && input == mh::document_name) return add(StreamOp::NameBlob, text, {mh::value(input)});
        return name == "GetUserString" && input == mh::user_string && add(StreamOp::UserString, text, {mh::value(input)});
    }
    if (instance) return false;
    if (extension) {
        if (name == "GetNextHandle") {
            if (!sig.take({0, 2})) return false;
            const auto output = mh::take_type(sig);
            if (output != mh::blob && output != mh::string && output != mh::user_string) return false;
            return take(sig, stream_reader) && mh::take_type(sig) == output && sig.end() &&
                   add(StreamOp::Next, mh::value(output), {stream_reader, mh::value(output)});
        }
        if (name == "ResolveSignatureTypeKind")
            return sig.take({0, 3}) && enumeration(sig, "SignatureTypeKind") && take(sig, stream_reader) &&
                   mh::take_type(sig) == mh::entity && sig.end({5}) &&
                   add(StreamOp::Resolve, integer, {stream_reader, mh::value(mh::entity), integer});
        if (!sig.take({0, 2, 8}) || !take(sig, stream_reader)) return false;
        if (name == "GetTableRowCount")
            return mh::enumeration(sig, "TableIndex", ecma) && sig.end() &&
                   add(StreamOp::Rows, integer, {stream_reader, integer});
        if (!mh::enumeration(sig, "HeapIndex", ecma) || !sig.end()) return false;
        if (name == "GetHeapMetadataOffset") return add(StreamOp::HeapOffset, integer, {stream_reader, integer});
        if (name == "GetHeapSize") return add(StreamOp::HeapSize, integer, {stream_reader, integer});
        return false;
    }
    if (!sig.take({0, 2, 8}) || !take(sig, stream_reader)) return false;
    const auto input = mh::take_type(sig);
    if (!sig.end()) return false;
    if (name == "GetToken" && (input == mh::entity || input == mh::handle))
        return add(StreamOp::Token, integer, {stream_reader, mh::value(input)});
    if (name == "GetRowNumber" && input == mh::entity)
        return add(StreamOp::Row, integer, {stream_reader, mh::value(input)});
    return name == "GetHeapOffset" && input == mh::handle &&
           add(StreamOp::Offset, integer, {stream_reader, mh::value(input)});
}

}  // namespace novaclr::vm::typed::symbols
#endif
