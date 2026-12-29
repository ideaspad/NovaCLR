#include "vm/typed/exception_extra.h"
#include "vm/typed/aggregate_exception.h"

#include "bcl/net10/corelib.h"
#include "interp/arithmetic.h"
#include "metadata/assembly_refs.h"
#include "metadata/member_ref.h"
#include "metadata/pe.h"
#include "metadata/tables.h"
#include "metadata/type_spec.h"
#include "metadata/user_string.h"
#include "vm/managed_calls.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/exception_catalog.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/root_bind.h"
#include "vm/typed/strings.h"

#include <functional>
#include <iterator>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include "bcl/net10/encoding/utf8.h"

#include <system_error>
#endif

namespace novaclr::vm::typed {
namespace {

std::u16string number(uint32_t bits) {
    const auto decimal = std::to_string(interp::signed_bits(bits));
    return {decimal.begin(), decimal.end()};
}

#ifdef _WIN32
constexpr auto newline = u"\r\n";
#else
constexpr auto newline = u"\n";
#endif

}  // namespace

uint32_t culture_error_message(StringPool& pool, uint32_t message, uint32_t parameter,
                               uint32_t invalid, bool numeric) {
    const auto base = exception_text(pool, "System.Globalization.CultureNotFoundException", message, parameter);
    if (!numeric && !invalid) return base;
    std::u16string value(pool.text(base));
    value += newline;
    if (numeric) {
        value += number(invalid);
        value += u" (0x";
        // Integer culture identifiers use lowercase x4 (minimum width four).
        for (int n = 7; n >= 0; --n) {
            const auto part = invalid >> (4 * n);
            if (part || n <= 3) value += u"0123456789abcdef"[part & 15u];
        }
        value += u")";
    } else {
        value += pool.text(invalid);
    }
    value += u" is an invalid culture identifier.";
    return pool.create(value);
}

const char16_t* smtp_error_message(uint32_t code) noexcept {
    switch (code) {
    case 211: return u"System status, or system help reply.";
    case 214: return u"Help message.";
    case 220: return u"Service ready.";
    case 221: return u"Service closing transmission channel.";
    case 250: return u"Completed.";
    case 251: return u"User not local; will forward to specified path.";
    case 354: return u"Start mail input; end with <CRLF>.<CRLF>.";
    case 421: return u"Service not available, closing transmission channel.";
    case 450: return u"Mailbox unavailable.";
    case 451: return u"Error in processing.";
    case 452: return u"Insufficient system storage.";
    case 454: return u"Client does not have permission to submit mail to this server.";
    case 501: return u"Syntax error in parameters or arguments.";
    case 502: return u"Command not implemented.";
    case 503: return u"Bad sequence of commands.";
    case 504: return u"Command parameter not implemented.";
    case 530: return u"The SMTP server requires a secure connection or the client was not authenticated.";
    case 550: return u"Mailbox unavailable.";
    case 551: return u"User not local; please try a different path.";
    case 552: return u"Exceeded storage allocation.";
    case 553: return u"Mailbox name not allowed.";
    case 554: return u"Transaction failed.";
    default: return u"Syntax error, command unrecognized.";
    }
}

const char16_t* websocket_error_message(uint32_t code) noexcept {
    switch (code) {
    case 1:
        return u"The received  message type is invalid after calling WebSocket.CloseAsync. WebSocket.CloseAsync"
               u" should only be used if no more data is expected from the remote endpoint. Use "
               u"'WebSocket.CloseOutputAsync' instead to keep being able to receive data but close the output "
               u"channel.";
    case 2:
        return u"An exception caused the WebSocket to enter the Aborted state. Please see the InnerException, "
               u"if present, for more details.";
    case 4: return u"A WebSocket operation was called on a request or response that is not a WebSocket.";
    case 5: return u"Unsupported WebSocket version.";
    case 6: return u"The WebSocket request or response operation was called with unsupported protocol(s). ";
    case 7: return u"The WebSocket request or response contained unsupported header(s). ";
    case 8: return u"The remote party closed the WebSocket connection without completing the close handshake.";
    case 9:
        return u"The WebSocket instance cannot be used for communication because it has been transitioned into "
               u"an invalid state.";
    default:
        return u"An internal WebSocket error occurred. Please see the innerException, if present, for more "
               u"details. ";
    }
}

uint32_t integer_text(StringPool& pool, uint32_t bits) {
    return pool.create(number(bits));
}

uint32_t native_error_message(StringPool& pool, uint32_t code) {
#if defined(_WIN32)
    // The OS chooses the language. Do not interpret placeholders or leak the
    // formatting call's last-error slot to the embedding application.
    const auto saved = GetLastError();
    std::wstring buffer(512, L'\0');
    constexpr DWORD flags = FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS |
                            FORMAT_MESSAGE_ARGUMENT_ARRAY;
    auto size = FormatMessageW(flags, nullptr, code, 0, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr);
    if (!size && GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        SetLastError(saved);
        buffer.resize(65536);
        size = FormatMessageW(flags, nullptr, code, 0, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr);
    }
    SetLastError(saved);
    if (size) {
        while (size && buffer[size - 1] <= L' ') --size;
        return pool.create(std::u16string(buffer.begin(), buffer.begin() + size));
    }
    std::u16string result = u"Unknown error (0x";
    for (int shift = 28; shift >= 0; shift -= 4) {
        const auto part = code >> shift;
        if (part || !shift) result += u"0123456789abcdef"[part & 15u];
    }
    result += u')';
#else
    const auto text = std::generic_category().message(interp::signed_bits(code));
    std::u16string result(text.size(), u'\0');
    const auto decoded = bcl::net10::encoding::Decoder{}.convert(reinterpret_cast<const uint8_t*>(text.data()),
                                                                 text.size(), result.data(), result.size(), true);
    if (!decoded.completed) throw StorageError{5, "unsupported native message encoding"};
    result.resize(decoded.written);
#endif
    return pool.create(result);
}

uint32_t pkcs12_limit_message(StringPool& pool, uint32_t name) {
    std::u16string result = u"The PKCS#12/PFX violated the '";
    if (name) result += pool.text(name);
    result += u"' limit.";
    return pool.create(result);
}

uint32_t xslt_compile_message(StringPool& pool, uint32_t uri, uint32_t line, uint32_t position) {
    if (!line) return pool.create(u"XSLT compile error.");
    std::u16string message = u"XSLT compile error at ";
    if (uri) message += pool.text(uri);
    message += u"(" + number(line) + u"," + number(position) + u"). See InnerException for details.";
    return pool.create(message);
}

bool db_exception_defaults(const metadata::Image& image, uint32_t type) {
    // An override in any provider class needs managed dispatch. Only return
    // DbException's inherited defaults for a chain without such overrides.
    const metadata::PeView pe(image.bytes);
    const metadata::Tables tables(pe);
    for (uint32_t depth = 0; depth < 64 && (type >> 24) == 2; ++depth) {
        const auto row = type & 0xffffffu;
        if (!row || row > tables.count(2)) return false;
        const auto first = tables.get(2, row, 5);
        const auto last = row == tables.count(2) ? tables.count(6) + 1 : tables.get(2, row + 1, 5);
        if (!first || first > last || last > image.methods.size() + 1) return false;
        for (auto i = first; i < last; ++i) {
            const auto& method = image.methods[i - 1];
            if (method.name == "get_IsTransient" || method.name == "get_SqlState" ||
                method.name == "get_DbBatchCommand") return false;
        }
        for (uint32_t i = 1; i <= tables.count(25); ++i) {
            if (tables.get(25, i, 0) == row) return false;
        }
        const auto base = tables.get(2, row, 3);
        if ((base & 3u) == 1) return true;
        if (base & 3u) return false;
        type = 0x02000000u | (base >> 2);
    }
    return false;
}

uint32_t serialization_count(std::string_view name) noexcept {
    if (name == "Microsoft.VisualBasic.FileIO.MalformedLineException") return 13;
    // Exception writes twelve fields, including null stack and Watson entries.
    if (name.substr(0, 7) != "System.") return 12;
    name.remove_prefix(7);
    if (name == "Net.WebSockets.WebSocketException" || name == "ComponentModel.LicenseException" ||
        name == "Reflection.ReflectionTypeLoadException") return 14;
    if (name == "Security.AccessControl.PrivilegeNotHeldException" ||
        exception_assignable("ComponentModel.Win32Exception", name)) return 13;
    if (name == "Security.SecurityException" || name == "Xml.XmlException" ||
        exception_assignable("Xml.Schema.XmlSchemaException", name) ||
        exception_assignable("Xml.Xsl.XsltException", name)) return 18;
    if (name == "Text.Json.JsonException") return 16;
    if (name == "Globalization.CultureNotFoundException" || name == "Net.Mail.SmtpFailedRecipientsException" ||
        name == "Xml.XPath.XPathException") return 15;
    if (name == "IO.FileNotFoundException" || name == "IO.FileLoadException" ||
        name == "Net.Mail.SmtpFailedRecipientException") return 14;
    if (name == "Net.Mail.SmtpException") return 13;
    if (exception_assignable("TypeLoadException", name)) return 16;
    if (exception_assignable("MissingMemberException", name)) return 15;
    if (name == "BadImageFormatException" || name == "ComponentModel.WarningException" ||
        name == "ArgumentOutOfRangeException") return 14;
    if (exception_assignable("ArgumentException", name) || name == "NotFiniteNumberException" ||
        name == "ObjectDisposedException" || name == "AggregateException" ||
        name == "Runtime.CompilerServices.SwitchExpressionException" ||
        name == "Runtime.CompilerServices.RuntimeWrappedException" ||
        name == "TypeInitializationException") return 13;
    return 12;
}

constexpr uint32_t first_exception_identity = 0xfd000000u;

uint32_t framework_exception_identity(std::string_view name) {
    // Framework identities are plan-private. Do not confuse them with local
    // TypeDefs or with box tags when TypeRefs differ between assemblies.
    if (name == "System.Exception") return static_cast<uint32_t>(Kind::Exception);
    uint32_t identity = first_exception_identity;
    for (const auto& entry : exception_catalog::hierarchy) {
        if (name == entry.qualified) return identity;
        ++identity;
    }
    throw StorageError{5, "unknown framework exception type"};
}

std::string_view framework_exception_qualified(uint32_t identity) noexcept {
    if (identity == static_cast<uint32_t>(Kind::Exception)) return "System.Exception";
    const auto index = identity - first_exception_identity;
    if (index >= std::size(exception_catalog::hierarchy)) return {};
    const auto& entry = exception_catalog::hierarchy[index];
    // System.Exception uses the existing Kind handle exclusively.
    return entry.name == "Exception" ? std::string_view{} : std::string_view{entry.qualified};
}

std::u16string exception_title(std::string_view name, std::u16string_view message, bool image) {
    std::u16string title;
    for (const auto c : name) {
        if (static_cast<unsigned char>(c) > 127) throw StorageError{5, "unsupported exception name encoding"};
        title += static_cast<char16_t>(c);
    }
    if (image || !message.empty()) {
        title += u": ";
        title += message;
    }
    return title;
}

namespace {

// System.Diagnostics.StackTrace.ShowInStackTrace filters the displayed text
// only. TargetSite, the actual execution frames and the unwind stay intact.
bool hidden_frame(const Image& image, const Function& function, const metadata::PeView& pe,
                  const metadata::Tables& tables) {
    constexpr std::string_view marker = "System.Diagnostics.StackTraceHiddenAttribute";
    constexpr std::string_view core =
        "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";
    constexpr std::string_view runtime =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    const auto method = (function.method->token & 0xffffffu) << 5;
    const auto type = ((function.owner & 0xffffffu) << 5) | 3u;
    const metadata::ByteReader bytes(image.bytes);
    for (uint32_t row = 1; row <= tables.count(12); ++row) {
        const auto parent = tables.get(12, row, 0);
        if (parent != method && parent != type) continue;
        const auto data = tables.blob(tables.get(12, row, 2));
        if (data.size != 4 || bytes.read32(data.offset) != 1) continue;
        const auto ctor = tables.get(12, row, 1);
        const auto rid = ctor >> 3;
        if ((ctor & 7u) == 2 && rid && rid <= image.methods.size()) {
            const auto& local = image.methods[rid - 1];
            if (local.name == ".ctor" && local.type == marker && !(local.flags & 0x10u) &&
                local.signature_size == 3 && bytes.read16(local.signature_offset) == 0x20 &&
                bytes.read8(local.signature_offset + 2) == 1 && metadata::token_identity(pe, tables) == core)
                return true;
        } else if ((ctor & 7u) == 3 && rid && tables.blob(tables.get(10, rid, 2)).size == 3) {
            metadata::MemberIdentity ref;
            if (!metadata::read_member_identity(pe, tables, 0x0a000000u | rid, ref) &&
                (ref.assembly == runtime || ref.assembly == core) && ref.type == marker &&
                ref.name == ".ctor" && ref.signature == std::vector<uint8_t>{0x20, 0, 1})
                return true;
        }
    }
    return false;
}

// A closed call still displays the formal parameters from the executing
// MethodDef. The generic parameter table belongs to this image, not its caller.
std::vector<std::string_view> trace_variables(const metadata::Tables& tables, uint32_t rid, uint32_t count) {
    if (!count) return {};
    if (count > 64) throw StorageError{7, "trace method arity limit"};
    const auto owner = (rid << 1) | 1u;
    std::vector<std::string_view> result(count);
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        if (tables.get(42, row, 2) != owner) continue;
        const auto index = tables.get(42, row, 0);
        if (index >= count || !result[index].empty()) throw StorageError{3, "invalid trace method arity"};
        result[index] = tables.string(tables.get(42, row, 3));
    }
    for (const auto name : result)
        if (name.empty()) throw StorageError{3, "missing trace method parameter"};
    return result;
}

const metadata::TypeNode& trace_element(const metadata::TypeNode& slot) {
    using E = metadata::ElementType;
    const auto* node = &slot;
    while (node->kind == E::RequiredModifier || node->kind == E::OptionalModifier) {
        if (node->children.size() != 1) throw StorageError{3, "invalid trace modifier"};
        node = &node->children.front();
    }
    return *node;
}

std::string_view trace_scalar(const metadata::TypeNode& node, const std::vector<std::string_view>& variables) {
    using E = metadata::ElementType;
    constexpr std::string_view names[] = {
        "", "", "Boolean", "Char", "SByte", "Byte", "Int16", "UInt16", "Int32", "UInt32",
        "Int64", "UInt64", "Single", "Double", "String"
    };
    if (node.kind >= E::Boolean && node.kind <= E::String) return names[static_cast<size_t>(node.kind)];
    if (node.kind == E::NativeInt) return "IntPtr";
    if (node.kind == E::NativeUInt) return "UIntPtr";
    if (node.kind == E::Object) return "Object";
    if (node.kind == E::MethodVar) {
        if (node.variable >= variables.size()) throw StorageError{3, "invalid trace variable"};
        return variables[node.variable];
    }
    return {};
}

}  // namespace

std::u16string exception_frame_name(const metadata::Image& image, const Function& function, bool last) {
    if (!last && (function.method->impl_flags & 0x100u)) return {}; // AggressiveInlining
    const metadata::PeView pe(image.bytes);
    const metadata::Tables tables(pe);
    if (!last && hidden_frame(image, function, pe, tables)) return {};
    const auto& method = *function.method;
    const auto rid = method.token & 0xffffffu;
    const auto start = tables.get(6, rid, 5);
    const auto end = rid == tables.count(6) ? tables.count(8) + 1 : tables.get(6, rid + 1, 5);
    if (!start || start > end || end > tables.count(8) + 1) throw StorageError{3, "invalid parameter list"};
    const auto& args = function.signature.parameters;
    std::vector<std::string_view> names(args.size());
    for (auto row = start; row < end; ++row) {
        const auto seq = tables.get(8, row, 1);
        if (seq && seq <= names.size()) names[seq - 1] = tables.string(tables.get(8, row, 2));
    }
    std::u16string text = u"   at ";
    const auto append = [&](std::string_view value) {
        if (text.size() > 1048576 || value.size() > 1048576 - text.size())
            throw StorageError{7, "exception trace limit"};
        for (const auto ch : value) {
            if (static_cast<unsigned char>(ch) > 127) throw StorageError{5, "unsupported trace name encoding"};
            text += static_cast<char16_t>(ch);
        }
    };
    append(method.type);
    text += u".";
    append(method.name);
    metadata::MethodSignatureTree definition;
    try {
        definition = metadata::read_method_signature(pe, tables, method.token);
    } catch (const metadata::ParseError& error) {
        throw StorageError{error.status, error.reason};
    }
    const auto& slots = definition.signature.children;
    if (slots.size() != args.size() + 1) throw StorageError{3, "invalid trace parameter count"};
    const auto variables = trace_variables(tables, rid, definition.generic_arity);
    if (!variables.empty()) {
        text += u"[";
        for (size_t i = 0; i < variables.size(); ++i) {
            if (i) text += u",";
            append(variables[i]);
        }
        text += u"]";
    }
    text += u"(";
    for (size_t n = 0; n < args.size(); ++n) {
        if (n) text += u", ";
        // The evaluation stack widens narrow integers and can erase the
        // original signedness. A byref retains the declared element type.
        using E = metadata::ElementType;
        const auto& slot = trace_element(slots[n + 1]);
        const bool ref = slot.kind == E::ByRef;
        const bool array = slot.kind == E::SzArray;
        if ((ref || array) && slot.children.size() != 1) throw StorageError{3, "invalid trace element"};
        const auto& element = ref || array ? trace_element(slot.children.front()) : slot;
        const auto scalar = trace_scalar(element, variables);
        if (!scalar.empty()) {
            append(scalar);
            if (ref) text += u"&";
            if (array) text += u"[]";
        } else if (array && args[n].kind == Kind::ExceptionArray) {
            text += u"Exception[]";
        } else if (ref || array) {
            throw StorageError{5, "unsupported trace element type"};
        } else switch (args[n].kind) {
        case Kind::Exception: text += u"Exception"; break;
        case Kind::ExceptionList:
            text += args[n].token == 1 ? u"IEnumerable`1" : u"ReadOnlyCollection`1";
            break;
        case Kind::ExceptionDispatch: text += u"ExceptionDispatchInfo"; break;
        case Kind::ByteMemory: case Kind::ReadOnlyByteMemory: case Kind::CancelToken: {
            // Linked stream frames retain their original CoreLib TypeDefs.
            // A caller-side TypeRef must have the same framework identity.
            const bool token = args[n].kind == Kind::CancelToken;
            const auto type = token ? "CancellationToken" :
                args[n].kind == Kind::ByteMemory ? "Memory`1" : "ReadOnlyMemory`1";
            const auto ns = token ? "System.Threading" : "System";
            if (!token && (slot.kind != E::GenericInst || slot.children.size() != 2 ||
                           slot.children[1].kind != E::U1))
                throw StorageError{5, "unsupported trace memory type"};
            const auto& owner = token ? slot : slot.children[0];
            const auto row = owner.type_token & 0xffffffu;
            const auto table = owner.type_token >> 24;
            const bool known = table == 1 ? row && row <= tables.count(1) &&
                bcl::net10::is_runtime_ref(tables, row, image.bytes, ns, type) :
                table == 2 && row && row <= tables.count(2) &&
                tables.string(tables.get(2, row, 1)) == type && tables.string(tables.get(2, row, 2)) == ns &&
                metadata::token_identity(pe, tables) == linked_core_identity;
            if (owner.kind != E::ValueType || !known) throw StorageError{5, "unsupported trace parameter type"};
            append(type);
            break;
        }
        case Kind::Delegate: {
            if (slot.kind != metadata::ElementType::GenericInst || slot.children.size() < 2 ||
                slot.children.front().kind != metadata::ElementType::Class)
                throw StorageError{5, "unsupported trace parameter type"};
            const auto owner = slot.children.front().type_token;
            const auto row = owner & 0xffffffu;
            const auto arity = std::to_string(slot.children.size() - 1);
            const auto table = owner >> 24;
            if ((table != 1 && table != 2) || !row || row > tables.count(table))
                throw StorageError{5, "unsupported trace parameter type"};
            const auto name = tables.string(tables.get(table, row, 1));
            const bool valid = table == 1
                ? bcl::net10::is_runtime_ref(tables, row, image.bytes, "System", name)
                : (tables.string(tables.get(2, row, 2)) == "System" &&
                   metadata::token_identity(pe, tables) == linked_core_identity);
            if ((name != "Func`" + arity && name != "Action`" + arity) || !valid)
                throw StorageError{5, "unsupported trace parameter type"};
            append(name);
            break;
        }
        case Kind::WeakTarget:
            // StackTrace uses the simple CLR name, including generic arity.
            if (!root_bind::reference(args[n])) throw StorageError{5, "unsupported trace parameter type"};
            text += args[n] == root_bind::untyped ? u"WeakReference" : u"WeakReference`1";
            break;
        case Kind::AssemblyContext: {
            // The carrier also represents assemblies, names and contexts.
            // Check the originating image's TypeRef before printing the event type.
            const auto token = args[n].token;
            const auto row = token & 0xffffffu;
            if ((token >> 24) == 1 && row && row <= tables.count(1) &&
                bcl::net10::is_runtime_ref(tables, row, image.bytes, "System", "ResolveEventArgs")) {
                text += u"ResolveEventArgs";
                break;
            }
            [[fallthrough]];
        }
        default: throw StorageError{5, "unsupported trace parameter type"};
        }
        if (!names[n].empty()) {
            text += u" ";
            append(names[n]);
        }
    }
    text += u")";
    return text;
}

const char16_t* exception_newline() noexcept {
    return newline;
}

uint32_t remote_exception_text(StringPool& pool, std::u16string_view prefix) {
    std::u16string text(prefix);
    text += newline;
    text += u"--- End of stack trace from previous location ---";
    text += newline;
    return pool.create(text);
}

bool bind_missing_field(const Module& module, uint32_t token, Call& result) {
    const auto& t = module.tables;
    const auto rid = token & 0xffffffu;
    if ((token >> 24) != 10 || !rid || rid > t.count(10)) return false;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "MissingMemberException")) return false;
    const Type owner{Kind::Exception, 0x01000000u | (parent >> 3)};
    const auto name = t.string(t.get(10, rid, 1));
    const Shape sig(module, t.blob(t.get(10, rid, 2)));
    MissingFieldId id;
    if (name == "ClassName" && sig.end({6, 0x0e})) id = MissingFieldId::ClassName;
    else if (name == "MemberName" && sig.end({6, 0x0e})) id = MissingFieldId::MemberName;
    else if (name == "Signature" && sig.end({6, 0x1d, 5})) id = MissingFieldId::Signature;
    else return false;
    const Type field{id == MissingFieldId::Signature ? Kind::ByteArray : Kind::String};
    result = {{field, {}, true}, owner, token, Builtin::MissingField, static_cast<uint32_t>(id)};
    return true;
}

uint32_t missing_member_text(StringPool& pool, std::string_view reason, uint32_t owner, uint32_t member) {
    if (!owner) {
        return pool.create(reason == "System.MissingMemberException" ? u"Cannot access member."
                                                                      : u"Attempted to access a missing member.");
    }
    std::u16string value = reason == "System.MissingMethodException" ? u"Method '" :
                           reason == "System.MissingFieldException" ? u"Field '" : u"Member '";
    value += pool.text(owner);
    value += u".";
    if (member) value += pool.text(member);
    value += u"' not found.";
    return pool.create(value);
}

uint32_t exception_text(StringPool& pool, const char* reason, uint32_t message,
                        uint32_t name, uint32_t suffix) {
    const std::string_view type = reason;
    const auto parameter = name ? std::u16string_view(pool.text(name)) : std::u16string_view{};
    std::u16string value;
    if (type == "System.TypeInitializationException") {
        value = u"The type initializer for '";
        value.append(parameter);
        value += u"' threw an exception.";
        return pool.create(value);
    }
    if (message) {
        value = pool.text(message);
    } else {
        const char* fallback = default_exception_message(type);
        if (!fallback) throw StorageError{5, "unsupported exception message"};
        const std::string_view text = fallback;
        value.assign(text.begin(), text.end());
    }
    if (type == "System.AggregateException") {
        if (suffix) {
            value += u" (";
            value += pool.text(suffix);
            value += u")";
        }
    } else if (type == "System.ObjectDisposedException") {
        if (!parameter.empty()) {
            value += newline;
            value += u"Object name: '";
            value.append(parameter);
            value += u"'.";
        }
    } else {
        if (!parameter.empty()) {
            value += u" (Parameter '";
            value.append(parameter);
            value += u"')";
        }
        if (suffix) {
            value += newline;
            value += u"Actual value was ";
            value += pool.text(suffix);
            value += u".";
        }
    }
    if (message && value == pool.text(message)) return message;
    return pool.create(value);
}

#include "vm/typed/aggregate_exception_bind.inc"

}  // namespace novaclr::vm::typed
