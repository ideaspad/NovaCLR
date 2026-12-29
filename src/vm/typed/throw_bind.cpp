#include "vm/typed/serialization_fields.h"
#include "vm/typed/throw_bind.h"
#include "vm/typed/exception_catalog.h"
#include "vm/typed/exception_extra.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/delegate_bind.h"

#include "metadata/assembly_refs.h"
#include "vm/typed/storage.h"

namespace novaclr::vm::typed {
namespace {

bool bind_trace(const BindingRequest& request, Call& result) {
    if (request.instantiated || (request.parent & 7u) != 1) return false;
    const auto rid = request.parent >> 3;
    const auto name = request.name;
    auto shape = request.shape;
    constexpr Type text{Kind::String}, integer{Kind::I32}, collection{Kind::TraceListeners};
    const auto set = [&](ExceptionOp op, Type target, Type ret, std::initializer_list<Type> args,
                         Builtin builtin = Builtin::TraceDispatch) {
        result = {{ret, args, target.kind != Kind::Void}, target, request.token, builtin, static_cast<uint32_t>(op)};
        return true;
    };
    constexpr auto ns = "System.Diagnostics";
    using Op = ExceptionOp;
    const bool trace = assembly_type_ref(request.module, rid, "Trace", ns, trace_identity);
    if (trace || request.runtime_owner("Debug", ns)) {
        constexpr Type object{Kind::Object};
        if (trace && name == "Fail") {
            if (shape.end({0, 1, 1, 0x0e})) return set(Op::TraceFail, {}, {}, {text});
            if (shape.end({0, 2, 1, 0x0e, 0x0e})) return set(Op::TraceFail, {}, {}, {text, text});
        }
        if (trace && name == "Assert") {
            if (shape.end({0, 1, 1, 2})) return set(Op::TraceAssert, {}, {}, {integer});
            if (shape.end({0, 2, 1, 2, 0x0e})) return set(Op::TraceAssert, {}, {}, {integer, text});
            if (shape.end({0, 3, 1, 2, 0x0e, 0x0e})) return set(Op::TraceAssert, {}, {}, {integer, text, text});
        }
        if (!trace && (name == "Print" || name == "WriteLine") && shape.end({0, 2, 1, 0x0e, 0x1d, 0x1c}))
            return set(Op::DebugFormattedLine, {}, {}, {text, {Kind::ObjectArray}});
        if (!trace && name == "Print" && shape.end({0, 1, 1, 0x0e})) return set(Op::TraceWrite, {}, {}, {text});
        if (name == "Write" || name == "WriteLine") {
            const auto op = name == "Write" ? Op::TraceWritePartial : Op::TraceWrite;
            if (shape.end({0, 1, 1, 0x0e})) return set(op, {}, {}, {text});
            if (shape.end({0, 2, 1, 0x0e, 0x0e})) return set(op, {}, {}, {text, text});
            const auto boxed = !trace ? op : name == "Write" ? Op::TraceObjectPartial : Op::TraceObject;
            if (shape.end({0, 1, 1, 0x1c})) return set(boxed, {}, {}, {object});
            if (shape.end({0, 2, 1, 0x1c, 0x0e})) return set(boxed, {}, {}, {object, text});
        }
        if (name == "WriteIf" || name == "WriteLineIf") {
            const auto op = name == "WriteIf" ? Op::TraceWritePartialIf : Op::TraceWriteIf;
            if (shape.end({0, 2, 1, 2, 0x0e})) return set(op, {}, {}, {integer, text});
            if (shape.end({0, 3, 1, 2, 0x0e, 0x0e})) return set(op, {}, {}, {integer, text, text});
            const auto boxed = !trace ? op : name == "WriteIf" ? Op::TraceObjectPartialIf : Op::TraceObjectIf;
            if (shape.end({0, 2, 1, 2, 0x1c})) return set(boxed, {}, {}, {integer, object});
            if (shape.end({0, 3, 1, 2, 0x1c, 0x0e})) return set(boxed, {}, {}, {integer, object, text});
        }
        if (shape.end({0, 0, 1})) {
            if (name == "Indent") return set(Op::TraceIndent, {}, {}, {});
            if (name == "Unindent") return set(Op::TraceUnindent, {}, {}, {});
            if (trace && name == "Flush") return set(Op::TraceFlush, {}, {}, {});
            if (trace && name == "Close") return set(Op::TraceClose, {}, {}, {});
        }
        if (shape.end({0, 0, 8})) {
            if (name == "get_IndentLevel") return set(Op::TraceGetLevel, {}, integer, {});
            if (name == "get_IndentSize") return set(Op::TraceGetSize, {}, integer, {});
        }
        if (shape.end({0, 1, 1, 8})) {
            if (name == "set_IndentLevel") return set(Op::TraceSetLevel, {}, {}, {integer});
            if (name == "set_IndentSize") return set(Op::TraceSetSize, {}, {}, {integer});
        }
        if (trace && shape.end({0, 0, 2})) {
            if (name == "get_AutoFlush") return set(Op::TraceGetAutoFlush, {}, integer, {});
            if (name == "get_UseGlobalLock") return set(Op::TraceGetGlobalLock, {}, integer, {});
        }
        if (trace && shape.end({0, 1, 1, 2})) {
            if (name == "set_AutoFlush") return set(Op::TraceSetAutoFlush, {}, {}, {integer});
            if (name == "set_UseGlobalLock") return set(Op::TraceSetGlobalLock, {}, {}, {integer});
        }
    }
    const Type listener{Kind::Object, 0x01000000u | rid};
    if (trace_listener_type(request.module, listener.token)) {
        uint32_t token;
        if (name == "get_TraceOutputOptions" || name == "set_TraceOutputOptions") {
            const bool get = name == "get_TraceOutputOptions";
            if (get ? !shape.take({0x20, 0, 0x11}) : !shape.take({0x20, 1, 1, 0x11})) return false;
            if (!shape.type_ref(token) || !shape.end() ||
                !assembly_type_ref(request.module, token & 0xffffffu, "TraceOptions", ns, trace_identity)) return false;
            return get ? set(Op::ListenerGetOptions, listener, integer, {}) :
                         set(Op::ListenerSetOptions, listener, {}, {integer});
        }
        if (name == "Write" || name == "WriteLine") {
            const auto op = name == "Write" ? Op::ListenerWrite : Op::ListenerLine;
            if (shape.end({0x20, 1, 1, 0x0e})) return set(op, listener, {}, {text});
            if (shape.end({0x20, 2, 1, 0x0e, 0x0e})) return set(op, listener, {}, {text, text});
            if (shape.end({0x20, 1, 1, 0x1c})) return set(op, listener, {}, {{Kind::Object}});
            if (shape.end({0x20, 2, 1, 0x1c, 0x0e})) return set(op, listener, {}, {{Kind::Object}, text});
        }
        if (name == "Fail") {
            if (shape.end({0x20, 1, 1, 0x0e})) return set(Op::ListenerFail, listener, {}, {text});
            if (shape.end({0x20, 2, 1, 0x0e, 0x0e})) return set(Op::ListenerFail, listener, {}, {text, text});
        }
        if (name == "TraceTransfer" && shape.take({0x20, 5, 1, 0x12}) && shape.type_ref(token) &&
            assembly_type_ref(request.module, token & 0xffffffu, "TraceEventCache", ns, trace_identity) &&
            shape.take({0x0e, 8, 0x0e, 0x11}) && shape.runtime("Guid") && shape.end())
            return set(Op::ListenerTransfer, listener, {}, {{Kind::Null}, text, integer, text, {Kind::GuidValue}});
        if (name == "TraceEvent" || name == "TraceData") {
            // Only a null event cache is projected. Never substitute local OS
            // process or clock values for a managed TraceEventCache.
            const bool data = name == "TraceData";
            const bool empty = !data && shape.take({0x20, 4, 1, 0x12});
            const bool format = !data && !empty && shape.take({0x20, 6, 1, 0x12});
            if ((!empty && !format && !shape.take({0x20, 5, 1, 0x12})) || !shape.type_ref(token) ||
                !assembly_type_ref(request.module, token & 0xffffffu, "TraceEventCache", ns, trace_identity) ||
                !shape.take({0x0e, 0x11}) || !shape.type_ref(token) ||
                !assembly_type_ref(request.module, token & 0xffffffu, "TraceEventType", ns, trace_identity)) return false;
            constexpr Type cache{Kind::Null};
            if (empty) return shape.end({8}) && set(Op::ListenerEvent, listener, {}, {cache, text, integer, integer});
            if (format) return shape.end({8, 0x0e, 0x1d, 0x1c}) &&
                set(Op::ListenerEvent, listener, {}, {cache, text, integer, integer, text, {Kind::ObjectArray}});
            if (!data && shape.end({8, 0x0e}))
                return set(Op::ListenerEvent, listener, {}, {cache, text, integer, integer, text});
            if (data && shape.end({8, 0x1c}))
                return set(Op::ListenerData, listener, {}, {cache, text, integer, integer, {Kind::Object}});
            if (data && shape.end({8, 0x1d, 0x1c}))
                return set(Op::ListenerData, listener, {}, {cache, text, integer, integer, {Kind::ObjectArray}});
            return false;
        }
        if (shape.end({0x20, 0, 1})) {
            if (name == "Flush") return set(Op::ListenerFlush, listener, {}, {});
            if (name == "Close") return set(Op::ListenerClose, listener, {}, {});
            if (name == "Dispose") return set(Op::ListenerDispose, listener, {}, {});
        }
        if (name == "get_Name" && shape.end({0x20, 0, 0x0e})) return set(Op::ListenerGetName, listener, text, {});
        if (name == "set_Name" && shape.end({0x20, 1, 1, 0x0e})) return set(Op::ListenerSetName, listener, {}, {text});
        if (name == "get_IsThreadSafe" && shape.end({0x20, 0, 2}))
            return set(Op::ListenerThreadSafe, listener, integer, {});
        if (shape.end({0x20, 0, 8})) {
            if (name == "get_IndentLevel") return set(Op::ListenerGetLevel, listener, integer, {});
            if (name == "get_IndentSize") return set(Op::ListenerGetSize, listener, integer, {});
        }
        if (shape.end({0x20, 1, 1, 8})) {
            if (name == "set_IndentLevel") return set(Op::ListenerSetLevel, listener, {}, {integer});
            if (name == "set_IndentSize") return set(Op::ListenerSetSize, listener, {}, {integer});
        }
        const auto caller = request.module.owners.find(request.caller);
        if ((request.caller >> 24) != 6 || caller == request.module.owners.end() ||
            request.module.classes.at(caller->second).base != (0x01000000u | rid) ||
            !request.module.classes.at(caller->second).sealed) return false;
        if (name == "WriteIndent" && shape.end({0x20, 0, 1})) return set(Op::ListenerIndent, listener, {}, {});
        if (name == "get_NeedIndent" && shape.end({0x20, 0, 2}))
            return set(Op::ListenerGetNeedIndent, listener, integer, {});
        if (name == "set_NeedIndent" && shape.end({0x20, 1, 1, 2}))
            return set(Op::ListenerSetNeedIndent, listener, {}, {integer});
        if (name != ".ctor" || request.module.image.methods.at((request.caller & 0xffffffu) - 1).name != ".ctor")
            return false;
        // Never silently use the base Name/IsThreadSafe implementation
        // when a local listener provides virtual overrides or MethodImpls.
        auto ctor = Op::TraceCtor;
        const auto& tables = request.module.tables;
        const auto owner = caller->second & 0xffffffu;
        const auto end = owner == tables.count(2) ? tables.count(6) + 1 : tables.get(2, owner + 1, 5);
        for (auto row = tables.get(2, owner, 5); row < end; ++row) {
            const auto& method = request.module.image.methods.at(row - 1);
            if ((method.flags & 0x40) && (method.name == "get_Name" || method.name == "set_Name" ||
                method.name == "get_IsThreadSafe")) ctor = Op::TraceCtorCustom;
        }
        for (uint32_t row = 1; row <= tables.count(25); ++row)
            if (tables.get(25, row, 0) == owner) ctor = Op::TraceCtorCustom;
        if (shape.end({0x20, 1, 1, 0x0e}))
            return set(ctor, listener, {}, {text}, Builtin::TraceListenerCtor);
        return shape.end({0x20, 0, 1}) && set(ctor, listener, {}, {}, Builtin::TraceListenerCtor);
    }
    uint32_t token;
    if (name == "get_Listeners" && trace) {
        return shape.take({0, 0, 0x12}) && shape.type_ref(token) && shape.end() &&
               assembly_type_ref(request.module, token & 0xffffffu, "TraceListenerCollection", ns, trace_identity) &&
               set(ExceptionOp::TraceGet, {}, collection, {});
    }
    if (assembly_type_ref(request.module, rid, "TraceListenerCollection", ns, trace_identity)) {
        if (name == "get_Item") {
            if (!shape.take({0x20, 1, 0x12}) || !shape.type_ref(token) ||
                !trace_listener_type(request.module, token)) return false;
            const Type item{Kind::Object, token};
            if (shape.end({8})) return set(Op::TraceByIndex, collection, item, {integer});
            return shape.end({0x0e}) && set(Op::TraceByName, collection, item, {text});
        }
        if (name == "Remove" && shape.end({0x20, 1, 1, 0x0e}))
            return set(Op::TraceRemoveName, collection, {}, {text});
        if (name == "Clear") return shape.end({0x20, 0, 1}) && set(ExceptionOp::TraceClear, collection, {}, {});
        if (name == "get_Count") return shape.end({0x20, 0, 8}) && set(Op::TraceCount, collection, integer, {});
        if (name == "RemoveAt") return shape.end({0x20, 1, 1, 8}) && set(Op::TraceRemoveAt, collection, {}, {integer});
        if (name == "Insert") {
            return shape.take({0x20, 2, 1, 8, 0x12}) && shape.type_ref(token) && shape.end() &&
                   trace_listener_type(request.module, token) &&
                   set(Op::TraceAdd, collection, {}, {integer, {Kind::Object, token}});
        }
        if (name != "Add" && name != "Contains" && name != "IndexOf" && name != "Remove") return false;
        const auto ret = static_cast<uint8_t>(name == "Remove" ? 1 : name == "Contains" ? 2 : 8);
        if (!shape.take({0x20, 1, ret, 0x12}) || !shape.type_ref(token) || !shape.end() ||
            !trace_listener_type(request.module, token)) return false;
        const auto op = name == "Add" ? Op::TraceAdd : name == "Contains" ? Op::TraceContains :
                        name == "IndexOf" ? Op::TraceIndexOf : Op::TraceRemove;
        return set(op, collection, name == "Remove" ? Type{} : integer, {{Kind::Object, token}});
    }
    if (name != "TriggerFailure") return false;
    constexpr auto identity = "System.Diagnostics.Contracts, Version=10.0.0.0, Culture=neutral, "
                              "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    uint32_t kind = 0;
    return assembly_type_ref(request.module, rid, "ContractHelper", "System.Runtime.CompilerServices", identity) &&
           shape.take({0, 5, 1, 0x11}) && shape.type_ref(kind) &&
           assembly_type_ref(request.module, kind & 0xffffffu, "ContractFailureKind",
                             "System.Diagnostics.Contracts", identity) &&
           shape.take({0x0e, 0x0e, 0x0e, 0x12}) && shape.runtime("Exception", "System", &token) && shape.end() &&
           set(ExceptionOp::ContractTrigger, {}, {}, {integer, text, text, text, {Kind::Exception, token}});
}

bool serializable_exception(std::string_view name) {
    if (name == "System.Net.NetworkInformation.NetworkInformationException" ||
        name == "System.ComponentModel.LicenseException" || name == "System.Data.Common.DbException") return true;
    if (name == "Microsoft.VisualBasic.FileIO.MalformedLineException" || name == "System.ComponentModel.Win32Exception" ||
        name == "System.Net.HttpListenerException" || name == "System.Net.Sockets.SocketException") return true;
    constexpr std::string_view supported[] = {
        "Microsoft.CSharp.RuntimeBinder.RuntimeBinderException",
        "Microsoft.CSharp.RuntimeBinder.RuntimeBinderInternalCompilerException",
        "System.AccessViolationException",
        "System.AggregateException",
        "System.AppDomainUnloadedException",
        "System.ApplicationException",
        "System.ArgumentException",
        "System.ArgumentNullException",
        "System.ArgumentOutOfRangeException",
        "System.ArithmeticException",
        "System.ArrayTypeMismatchException",
        "System.BadImageFormatException",
        "System.CannotUnloadAppDomainException",
        "System.Collections.Generic.KeyNotFoundException",
        "System.ComponentModel.DataAnnotations.ValidationException",
        "System.ComponentModel.Design.CheckoutException",
        "System.ComponentModel.InvalidAsynchronousStateException",
        "System.ComponentModel.InvalidEnumArgumentException",
        "System.ComponentModel.WarningException",
        "System.ContextMarshalException",
        "System.Data.ConstraintException",
        "System.Data.DataException",
        "System.Data.DeletedRowInaccessibleException",
        "System.Data.DuplicateNameException",
        "System.Data.EvaluateException",
        "System.Data.InRowChangingEventException",
        "System.Data.InvalidConstraintException",
        "System.Data.InvalidExpressionException",
        "System.Data.MissingPrimaryKeyException",
        "System.Data.NoNullAllowedException",
        "System.Data.ReadOnlyException",
        "System.Data.RowNotInTableException",
        "System.Data.SqlTypes.SqlTypeException",
        "System.Data.StrongTypingException",
        "System.Data.SyntaxErrorException",
        "System.Data.VersionNotFoundException",
        "System.Diagnostics.Tracing.EventSourceException",
        "System.DivideByZeroException",
        "System.DllNotFoundException",
        "System.DuplicateWaitObjectException",
        "System.EntryPointNotFoundException",
        "System.Exception",
        "System.FieldAccessException",
        "System.FormatException",
        "System.Formats.Asn1.AsnContentException",
        "System.Globalization.CultureNotFoundException",
        "System.IO.DirectoryNotFoundException",
        "System.IO.DriveNotFoundException",
        "System.IO.EndOfStreamException",
        "System.IO.FileLoadException",
        "System.IO.FileNotFoundException",
        "System.IO.IOException",
        "System.IO.InternalBufferOverflowException",
        "System.IO.IsolatedStorage.IsolatedStorageException",
        "System.IO.PathTooLongException",
        "System.InvalidCastException",
        "System.InvalidOperationException",
        "System.InvalidTimeZoneException",
        "System.MemberAccessException",
        "System.MethodAccessException",
        "System.MissingFieldException",
        "System.MissingMemberException",
        "System.MissingMethodException",
        "System.Net.CookieException",
        "System.Net.Mail.SmtpException",
        "System.Net.Mail.SmtpFailedRecipientException",
        "System.Net.Mail.SmtpFailedRecipientsException",
        "System.Net.NetworkInformation.PingException",
        "System.Net.ProtocolViolationException",
        "System.Net.WebException",
        "System.NotFiniteNumberException",
        "System.NotImplementedException",
        "System.NotSupportedException",
        "System.NullReferenceException",
        "System.ObjectDisposedException",
        "System.OperationCanceledException",
        "System.OutOfMemoryException",
        "System.OverflowException",
        "System.PlatformNotSupportedException",
        "System.RankException",
        "System.Reflection.CustomAttributeFormatException",
        "System.Reflection.InvalidFilterCriteriaException",
        "System.Reflection.Metadata.ImageFormatLimitationException",
        "System.Reflection.TargetException",
        "System.Resources.MissingManifestResourceException",
        "System.Resources.MissingSatelliteAssemblyException",
        "System.Runtime.InteropServices.COMException",
        "System.Runtime.InteropServices.ExternalException",
        "System.Runtime.InteropServices.InvalidComObjectException",
        "System.Runtime.InteropServices.InvalidOleVariantTypeException",
        "System.Runtime.InteropServices.MarshalDirectiveException",
        "System.Runtime.InteropServices.SEHException",
        "System.Runtime.InteropServices.SafeArrayRankMismatchException",
        "System.Runtime.InteropServices.SafeArrayTypeMismatchException",
        "System.Runtime.Serialization.InvalidDataContractException",
        "System.Runtime.Serialization.SerializationException",
        "System.Security.Authentication.AuthenticationException",
        "System.Security.Authentication.InvalidCredentialException",
        "System.Security.Cryptography.CryptographicException",
        "System.Security.Cryptography.CryptographicUnexpectedOperationException",
        "System.Security.SecurityException",
        "System.Security.VerificationException",
        "System.SystemException",
        "System.Text.Json.JsonException",
        "System.Text.RegularExpressions.RegexMatchTimeoutException",
        "System.Threading.AbandonedMutexException",
        "System.Threading.BarrierPostPhaseException",
        "System.Threading.Channels.ChannelClosedException",
        "System.Threading.LockRecursionException",
        "System.Threading.SemaphoreFullException",
        "System.Threading.SynchronizationLockException",
        "System.Threading.Tasks.TaskCanceledException",
        "System.Threading.Tasks.TaskSchedulerException",
        "System.Threading.ThreadInterruptedException",
        "System.Threading.ThreadStateException",
        "System.Threading.WaitHandleCannotBeOpenedException",
        "System.TimeZoneNotFoundException",
        "System.TimeoutException",
        "System.Transactions.TransactionAbortedException",
        "System.Transactions.TransactionException",
        "System.Transactions.TransactionInDoubtException",
        "System.Transactions.TransactionManagerCommunicationException",
        "System.Transactions.TransactionPromotionException",
        "System.TypeAccessException",
        "System.TypeLoadException",
        "System.TypeUnloadedException",
        "System.UnauthorizedAccessException",
        "System.UriFormatException",
        "System.Xml.Schema.XmlSchemaException",
        "System.Xml.Schema.XmlSchemaInferenceException",
        "System.Xml.Schema.XmlSchemaValidationException",
        "System.Xml.XPath.XPathException",
        "System.Xml.XmlException",
        "System.Xml.Xsl.XsltCompileException",
        "System.Xml.Xsl.XsltException",
    };
    for (const auto item : supported) if (name == item) return true;
    return false;
}

bool bind_serialization(const BindingRequest& request, Call& result) {
    if (request.instantiated || (request.parent & 7u) != 1) return false;
    const auto rid = request.parent >> 3;
    const auto token = 0x01000000u | rid;
    const auto name = request.name;
    constexpr auto ns = "System.Runtime.Serialization";
    constexpr Type info{Kind::SerializationInfo}, context{Kind::StreamingContext}, converter{Kind::FormatterConverter};
    constexpr Type integer{Kind::I32};
    auto shape = request.shape;
    const auto bind = [&](ExceptionOp operation, Type owner, Type ret, std::initializer_list<Type> args,
                          Builtin builtin = Builtin::ExceptionExtra) {
        result = {{ret, args, true}, owner, request.token, builtin, static_cast<uint32_t>(operation)};
        return true;
    };
    constexpr auto identity = "System.Runtime.Serialization.Formatters, Version=8.1.0.0, "
                              "Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (assembly_type_ref(request.module, rid, "FormatterConverter", ns, identity)) {
        if (name == ".ctor" && shape.end({0x20, 0, 1}))
            return bind(ExceptionOp::Formatter, converter, {}, {}, Builtin::ExceptionEventCtor);
        return serialization::bind_converter(request, converter, result);
    }
    constexpr Type contract{Kind::FormatterConverter, 1};
    if (request.runtime_owner("IFormatterConverter", ns)) return serialization::bind_converter(request, contract, result);
    if (request.runtime_owner("SerializationInfoEnumerator", ns)) return serialization::bind_iterator(request, result);
    if (request.runtime_owner("SerializationInfo", ns)) {
        if (name == ".ctor") {
            const bool legacy = shape.take({0x20, 3, 1, 0x12});
            if ((!legacy && !shape.take({0x20, 2, 1, 0x12})) || !shape.runtime("Type") ||
                !shape.take({0x12}) || !shape.runtime("IFormatterConverter", ns)) return false;
            if (legacy) return shape.end({2}) && bind(ExceptionOp::Info, info, {},
                {{Kind::RuntimeType}, contract, integer}, Builtin::ExceptionEventCtor);
            return shape.end() && bind(ExceptionOp::Info, info, {}, {{Kind::RuntimeType}, contract},
                                       Builtin::ExceptionEventCtor);
        }
        return serialization::bind(request, result);
    }
    if (name != "GetObjectData" && (name != ".ctor" || !request.forwarding_exception)) return false;
    if (!shape.take({0x20, 2, 1, 0x12}) || !shape.runtime("SerializationInfo", ns) ||
        !shape.take({0x11}) || !shape.runtime("StreamingContext", ns) || !shape.end()) return false;
    const auto* reason = framework_exception_name(request.module, token);
    if (!reason) return false;
    const std::string_view type = reason;
    if (name == "GetObjectData") {
        constexpr std::string_view serializers[] = {
            "System.Reflection.ReflectionTypeLoadException",
            "System.Data.DBConcurrencyException",
            "Microsoft.VisualBasic.FileIO.MalformedLineException",
            "System.ComponentModel.LicenseException",
            "System.ComponentModel.Win32Exception",
            "System.Net.WebSockets.WebSocketException",
            "System.Security.AccessControl.PrivilegeNotHeldException",
            "System.Security.Principal.IdentityNotMappedException",
            "System.AggregateException",
            "System.ArgumentException",
            "System.ArgumentOutOfRangeException",
            "System.BadImageFormatException",
            "System.ComponentModel.WarningException",
            "System.Exception",
            "System.Globalization.CultureNotFoundException",
            "System.IO.FileLoadException",
            "System.IO.FileNotFoundException",
            "System.MissingMemberException",
            "System.Net.CookieException",
            "System.Net.Mail.SmtpException",
            "System.Net.Mail.SmtpFailedRecipientException",
            "System.Net.Mail.SmtpFailedRecipientsException",
            "System.Net.ProtocolViolationException",
            "System.Net.WebException",
            "System.NotFiniteNumberException",
            "System.ObjectDisposedException",
            "System.Runtime.CompilerServices.RuntimeWrappedException",
            "System.Runtime.CompilerServices.SwitchExpressionException",
            "System.Security.SecurityException",
            "System.Text.Json.JsonException",
            "System.TypeInitializationException",
            "System.TypeLoadException",
            "System.Xml.Schema.XmlSchemaException",
            "System.Xml.Schema.XmlSchemaInferenceException",
            "System.Xml.Schema.XmlSchemaValidationException",
            "System.Xml.XPath.XPathException",
            "System.Xml.XmlException",
            "System.Xml.Xsl.XsltCompileException",
            "System.Xml.Xsl.XsltException",
        };
        bool declared = false;
        for (const auto item : serializers) if (item == type) declared = true;
        if (!declared) return false;
        return bind(ExceptionOp::Serialize, {Kind::Exception, token}, {}, {info, context});
    }
    if (!serializable_exception(type)) return false;
    return bind(ExceptionOp::Deserialize, {Kind::Exception, token}, {}, {info, context}, Builtin::ExceptionCtor);
}

bool bind_deep_exception(const BindingRequest& request, Call& result) {
    if (request.instantiated || (request.parent & 7u) != 1) return false;
    const auto name = request.name;
    auto shape = request.shape;
    constexpr Type text{Kind::String}, integer{Kind::I32}, object{Kind::Object};
    constexpr Type data{Kind::ExceptionData}, method{Kind::ExceptionMethod};
    constexpr Type cancel{Kind::CancelToken};
    const auto bind = [&](ExceptionOp op, Type owner, Type ret, std::initializer_list<Type> args,
                          Builtin builtin = Builtin::ExceptionExtra) {
        result = {{ret, args, owner.kind != Kind::Void}, owner, request.token, builtin, static_cast<uint32_t>(op)};
        return true;
    };
    if (request.runtime_owner("CancellationTokenSource", "System.Threading")) {
        constexpr Type source{Kind::CancelSource};
        if (name == ".ctor" && shape.end({0x20, 0, 1}))
            return bind(ExceptionOp::SourceCtor, source, {}, {}, Builtin::ExceptionEventCtor);
        if (name == "get_Token" && shape.take({0x20, 0, 0x11}) &&
            shape.runtime("CancellationToken", "System.Threading") && shape.end())
            return bind(ExceptionOp::SourceToken, source, cancel, {});
        if (name == "get_IsCancellationRequested" && shape.end({0x20, 0, 2}))
            return bind(ExceptionOp::SourceState, source, integer, {});
        if (name == "TryReset" && shape.end({0x20, 0, 2}))
            return bind(ExceptionOp::SourceReset, source, integer, {});
        if (name == "Dispose" && shape.end({0x20, 0, 1}))
            return bind(ExceptionOp::SourceDispose, source, {}, {});
        if (name == "Cancel") {
            if (shape.end({0x20, 0, 1})) return bind(ExceptionOp::SourceCancel, source, {}, {});
            if (shape.end({0x20, 1, 1, 2})) return bind(ExceptionOp::SourceCancel, source, {}, {integer});
        }
        if (name == "CreateLinkedTokenSource") {
            for (uint8_t count = 1; count <= 2; ++count) {
                auto link = shape;
                if (!link.take({0, count, 0x12}) || !link.runtime("CancellationTokenSource", "System.Threading") ||
                    !link.take({0x11}) || !link.runtime("CancellationToken", "System.Threading")) continue;
                if (count == 1 && link.end()) return bind(ExceptionOp::SourceLink, {}, source, {cancel});
                if (count == 2 && link.take({0x11}) && link.runtime("CancellationToken", "System.Threading") && link.end())
                    return bind(ExceptionOp::SourceLink, {}, source, {cancel, cancel});
            }
        }
        return false;
    }
    if (request.runtime_owner("CancellationToken", "System.Threading")) {
        if (name == ".ctor" && shape.end({0x20, 1, 1, 2})) return bind(ExceptionOp::TokenCtor, cancel, {}, {integer});
        if (name == "get_None" && shape.take({0, 0, 0x11}) &&
            shape.runtime("CancellationToken", "System.Threading") && shape.end())
            return bind(ExceptionOp::TokenNone, {}, cancel, {});
        if (shape.end({0x20, 0, 2}) && (name == "get_IsCancellationRequested" || name == "get_CanBeCanceled"))
            return bind(name == "get_CanBeCanceled" ? ExceptionOp::TokenState : ExceptionOp::TokenRequested,
                        cancel, integer, {});
        if (name == "ThrowIfCancellationRequested" && shape.end({0x20, 0, 1}))
            return bind(ExceptionOp::TokenThrow, cancel, {}, {});
        if (name == "Equals" && shape.take({0x20, 1, 2, 0x11}) &&
            shape.runtime("CancellationToken", "System.Threading") && shape.end())
            return bind(ExceptionOp::TokenEquals, cancel, integer, {cancel});
        if ((name == "op_Equality" || name == "op_Inequality") && shape.take({0, 2, 2, 0x11}) &&
            shape.runtime("CancellationToken", "System.Threading") && shape.take({0x11}) &&
            shape.runtime("CancellationToken", "System.Threading") && shape.end())
            return bind(name == "op_Equality" ? ExceptionOp::TokenEqual : ExceptionOp::TokenUnequal,
                        {}, integer, {cancel, cancel});
        return false;
    }
    if (request.runtime_owner("IDictionary", "System.Collections")) {
        if (name == "get_Item" && shape.end({0x20, 1, 0x1c, 0x1c}))
            return bind(ExceptionOp::DataRead, data, object, {object});
        if ((name == "set_Item" || name == "Add") && shape.end({0x20, 2, 1, 0x1c, 0x1c}))
            return bind(name == "Add" ? ExceptionOp::DataAdd : ExceptionOp::DataWrite, data, {}, {object, object});
        if (name == "Contains" && shape.end({0x20, 1, 2, 0x1c}))
            return bind(ExceptionOp::DataContains, data, integer, {object});
        if (name == "Remove" && shape.end({0x20, 1, 1, 0x1c}))
            return bind(ExceptionOp::DataRemove, data, {}, {object});
        if (name == "Clear" && shape.end({0x20, 0, 1}))
            return bind(ExceptionOp::DataClear, data, {}, {});
        return false;
    }
    if (request.runtime_owner("ICollection", "System.Collections") && name == "get_Count" && shape.end({0x20, 0, 8}))
        return bind(ExceptionOp::DataCount, data, integer, {});
    if (request.runtime_owner("MethodBase", "System.Reflection") &&
        (name == "op_Equality" || name == "op_Inequality") && shape.take({0, 2, 2, 0x12}) &&
        shape.runtime("MethodBase", "System.Reflection") && shape.take({0x12}) &&
        shape.runtime("MethodBase", "System.Reflection") && shape.end())
        return bind(name == "op_Equality" ? ExceptionOp::MethodEqual : ExceptionOp::MethodUnequal,
                    {}, integer, {method, method});
    if (request.runtime_owner("MemberInfo", "System.Reflection") && name == "get_Name" && shape.end({0x20, 0, 0x0e}))
        return bind(ExceptionOp::MethodName, method, text, {});
    const Type owner{Kind::Exception, 0x01000000u | (request.parent >> 3)};
    if (request.runtime_owner("TaskSchedulerException", "System.Threading.Tasks") && name == ".ctor") {
        uint32_t root = 0;
        return shape.take({0x20, 1, 1, 0x12}) && shape.runtime("Exception", "System", &root) && shape.end() &&
               bind(ExceptionOp::TaskSchedulerCause, owner, {}, {{Kind::Exception, root}}, Builtin::ExceptionCtor);
    }
    if (request.runtime_owner("TaskCanceledException", "System.Threading.Tasks") && name == "get_Task") {
        return shape.take({0x20, 0, 0x12}) && shape.runtime("Task", "System.Threading.Tasks") && shape.end() &&
               bind(ExceptionOp::CanceledTask, owner, {Kind::TaskValue}, {});
    }
    if (request.runtime_owner("TaskCanceledException", "System.Threading.Tasks") && name == ".ctor") {
        auto task = shape;
        if (task.take({0x20, 1, 1, 0x12}) && task.runtime("Task", "System.Threading.Tasks") && task.end())
            return bind(ExceptionOp::TaskCanceledCtor, owner, {}, {{Kind::TaskValue}}, Builtin::ExceptionCtor);
        uint32_t root = 0;
        return shape.take({0x20, 3, 1, 0x0e, 0x12}) && shape.runtime("Exception", "System", &root) &&
               shape.take({0x11}) && shape.runtime("CancellationToken", "System.Threading") && shape.end() &&
               bind(ExceptionOp::Canceled, owner, {}, {text, {Kind::Exception, root}, cancel}, Builtin::ExceptionCtor);
    }
    if (request.runtime_owner("OperationCanceledException")) {
        if (name == "get_CancellationToken" && shape.take({0x20, 0, 0x11}) &&
            shape.runtime("CancellationToken", "System.Threading") && shape.end())
            return bind(ExceptionOp::TokenRead, owner, cancel, {});
        if (name != ".ctor") return false;
        for (uint8_t count = 1; count <= 3; ++count) {
            auto ctor = shape;
            uint32_t root = 0;
            if (!ctor.take({0x20, count, 1}) || (count > 1 && !ctor.take({0x0e})) ||
                (count == 3 && !(ctor.take({0x12}) && ctor.runtime("Exception", "System", &root))) ||
                !ctor.take({0x11}) || !ctor.runtime("CancellationToken", "System.Threading") || !ctor.end()) continue;
            if (count == 1) return bind(ExceptionOp::Canceled, owner, {}, {cancel}, Builtin::ExceptionCtor);
            if (count == 2) return bind(ExceptionOp::Canceled, owner, {}, {text, cancel}, Builtin::ExceptionCtor);
            return bind(ExceptionOp::Canceled, owner, {}, {text, {Kind::Exception, root}, cancel}, Builtin::ExceptionCtor);
        }
        return false;
    }
    if (request.runtime_owner("Exception")) {
        if (name == "GetType" && shape.take({0x20, 0, 0x12}) && shape.runtime("Type") && shape.end())
            return bind(ExceptionOp::GetType, owner, {Kind::RuntimeType}, {});
        if (name == "get_Data" && shape.take({0x20, 0, 0x12}) &&
            shape.runtime("IDictionary", "System.Collections") && shape.end())
            return bind(ExceptionOp::Data, owner, data, {});
        if (name == "get_TargetSite" && shape.take({0x20, 0, 0x12}) &&
            shape.runtime("MethodBase", "System.Reflection") && shape.end())
            return bind(ExceptionOp::TargetSite, owner, method, {});
    }
    if (name == "GetBaseException" && request.runtime_owner("AggregateException")) {
        uint32_t root = 0;
        return shape.take({0x20, 0, 0x12}) && shape.runtime("Exception", "System", &root) && shape.end() &&
               bind(ExceptionOp::Base, owner, {Kind::Exception, root}, {});
    }
    if (!shape.end({0x20, 0, 0x0e})) return false;
    if (name == "ToString" && (request.runtime_owner("Exception") || request.runtime_owner("AggregateException") ||
                               request.runtime_owner("BadImageFormatException")))
        return bind(ExceptionOp::ToString, owner, text, {});
    if (name == "get_Message" && (request.runtime_owner("AggregateException") ||
        request.runtime_owner("ArgumentException") || request.runtime_owner("ArgumentOutOfRangeException") ||
        request.runtime_owner("BadImageFormatException") || request.runtime_owner("MissingFieldException") ||
        request.runtime_owner("MissingMethodException") || request.runtime_owner("MissingMemberException") ||
        request.runtime_owner("ObjectDisposedException") || request.runtime_owner("TypeLoadException") ||
        request.runtime_owner("SwitchExpressionException", "System.Runtime.CompilerServices")))
        return bind(ExceptionOp::Message, owner, text, {});
    return false;
}

bool bind_exception_service(const BindingRequest& request, Call& result) {
    if (request.instantiated) return false;
    const auto name = request.name;
    const auto owner = request.parent >> 3;
    constexpr Type text{Kind::String}, integer{Kind::I32}, object{Kind::Object}, real{Kind::F64};
    constexpr Type list{Kind::ExceptionList}, array{Kind::ExceptionArray}, dispatch{Kind::ExceptionDispatch};
    constexpr std::string_view service = "System.Runtime.ExceptionServices";
    auto shape = request.shape;
    uint32_t token = 0;
    const auto bind = [&](ExceptionOp op, Type target, Type ret, std::initializer_list<Type> args,
                          Builtin builtin = Builtin::ExceptionExtra) {
        result = {{ret, args, target.kind != Kind::Void}, target, request.token, builtin, static_cast<uint32_t>(op)};
        return true;
    };
    if ((request.parent & 7u) == 4 && (name == "get_Count" || name == "get_Item")) {
        const auto& tables = request.module.tables;
        if (!owner || owner > tables.count(27)) return false;
        Shape parent(request.module, tables.blob(tables.get(27, owner, 0)));
        if (!parent.take({0x15, 0x12}) || !parent.runtime("ReadOnlyCollection`1", "System.Collections.ObjectModel") ||
            !parent.take({1, 0x12}) || !parent.runtime("Exception", "System", &token) || !parent.end()) return false;
        if (name == "get_Count" && shape.end({0x20, 0, 8}))
            return bind(ExceptionOp::ListCount, list, integer, {});
        return name == "get_Item" && shape.end({0x20, 1, 0x13, 0, 8}) &&
               bind(ExceptionOp::ListItem, list, {Kind::Exception, token}, {integer});
    }
    if ((request.parent & 7u) != 1) return false;
    if (request.runtime_owner("ExceptionHandling", service)) {
        if (name == "RaiseAppDomainUnhandledExceptionEvent")
            return shape.end({0, 1, 1, 0x1c}) && bind(ExceptionOp::RaiseUnhandled, {}, {}, {object});
        if (name != "SetUnhandledExceptionHandler" || !shape.take({0, 1, 1, 0x15, 0x12}) ||
            !shape.runtime("Func`2") || !shape.take({2, 0x12}) || !shape.runtime("Exception") ||
            !shape.end({2})) return false;
        const auto callback = exception_predicate_spec(request.module);
        // A null-only call can have no constructed TypeSpec in its image.
        return bind(ExceptionOp::SetUnhandled, {}, {},
                    {callback.kind == Kind::Delegate ? callback : Type{Kind::Null}});
    }
    if (request.runtime_owner("Exception") &&
        (name == "add_SerializeObjectState" || name == "remove_SerializeObjectState")) {
        if (!shape.take({0x20, 1, 1, 0x15, 0x12}) || !shape.runtime("EventHandler`1") ||
            !shape.take({1, 0x12}) || !shape.runtime("SafeSerializationEventArgs", "System.Runtime.Serialization") ||
            !shape.end()) return false;
        const auto caller = request.module.owners.find(request.caller);
        if ((request.caller >> 24) != 6 || caller == request.module.owners.end() ||
            (caller->second >> 24) != 2 || !exception_base(request.module, caller->second)) return false;
        // Family access demands a receiver assignable to the local caller.
        const auto listener = safe_serialization_spec(request.module);
        return bind(ExceptionOp::SerializeState, {Kind::Exception, caller->second}, {},
                    {listener.kind == Kind::Delegate ? listener : Type{Kind::Null}});
    }
    if (request.runtime_owner("ExceptionDispatchInfo", service)) {
        if (name == "get_SourceException" && shape.take({0x20, 0, 0x12}) &&
            shape.runtime("Exception", "System", &token) && shape.end())
            return bind(ExceptionOp::SourceException, dispatch, {Kind::Exception, token}, {});
        if (name == "Capture" && shape.take({0, 1, 0x12}) &&
            shape.runtime("ExceptionDispatchInfo", service) && shape.take({0x12}) &&
            shape.runtime("Exception", "System", &token) && shape.end())
            return bind(ExceptionOp::Capture, {}, dispatch, {{Kind::Exception, token}});
        if (name == "Throw") {
            if (shape.end({0x20, 0, 1})) return bind(ExceptionOp::DispatchThrow, dispatch, {}, {});
            return shape.take({0, 1, 1, 0x12}) && shape.runtime("Exception", "System", &token) &&
                   shape.end() && bind(ExceptionOp::StaticThrow, {}, {}, {{Kind::Exception, token}});
        }
        const bool remote = name == "SetRemoteStackTrace";
        if (!remote && name != "SetCurrentStackTrace") return false;
        const auto arity = static_cast<uint8_t>(remote ? 2 : 1);
        if (!shape.take({0, arity, 0x12}) || !shape.runtime("Exception", "System", &token) ||
            !shape.take({0x12}) || !shape.runtime("Exception")) return false;
        const Type exception{Kind::Exception, token};
        if (remote) return shape.end({0x0e}) && bind(ExceptionOp::SetRemote, {}, exception, {exception, text});
        return shape.end() && bind(ExceptionOp::SetCurrent, {}, exception, {exception});
    }
    if (name == "RaiseContractFailedEvent" && (request.parent & 7u) == 1) {
        constexpr auto identity = "System.Diagnostics.Contracts, Version=10.0.0.0, Culture=neutral, "
                                  "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
        uint32_t kind = 0;
        return assembly_type_ref(request.module, owner, "ContractHelper", "System.Runtime.CompilerServices", identity) &&
               shape.take({0, 4, 0x0e, 0x11}) && shape.type_ref(kind) &&
               assembly_type_ref(request.module, kind & 0xffffffu, "ContractFailureKind",
                                 "System.Diagnostics.Contracts", identity) &&
               shape.take({0x0e, 0x0e, 0x12}) && shape.runtime("Exception", "System", &token) && shape.end() &&
               bind(ExceptionOp::ContractRaise, {}, text, {integer, text, text, {Kind::Exception, token}});
    }
    if (request.runtime_owner("FirstChanceExceptionEventArgs", service)) {
        constexpr Type event{Kind::ExceptionEvent};
        if (name == ".ctor" && shape.take({0x20, 1, 1, 0x12}) &&
            shape.runtime("Exception", "System", &token) && shape.end())
            return bind(ExceptionOp::EventCtor, event, {}, {{Kind::Exception, token}}, Builtin::ExceptionEventCtor);
        return name == "get_Exception" && shape.take({0x20, 0, 0x12}) &&
               shape.runtime("Exception", "System", &token) && shape.end() &&
               bind(ExceptionOp::EventObject, event, {Kind::Exception, token}, {});
    }
    if (request.runtime_owner("UnhandledExceptionEventArgs")) {
        constexpr Type event{Kind::UnhandledEvent};
        if (name == ".ctor" && shape.end({0x20, 2, 1, 0x1c, 2}))
            return bind(ExceptionOp::EventCtor, event, {}, {object, integer}, Builtin::ExceptionEventCtor);
        if (name == "get_IsTerminating" && shape.end({0x20, 0, 2}))
            return bind(ExceptionOp::IsTerminating, event, integer, {});
        return name == "get_ExceptionObject" && shape.end({0x20, 0, 0x1c}) &&
               bind(ExceptionOp::EventObject, event, object, {});
    }
    const Type type{Kind::Exception, 0x01000000u | owner};
    const auto* raw = framework_exception_name(request.module, type.token);
    if (!raw) return false;
    const std::string_view cls = raw;
    const bool security = cls == "System.Security.SecurityException";
    const bool culture = cls == "System.Globalization.CultureNotFoundException";
    const bool regex_timeout = cls == "System.Text.RegularExpressions.RegexMatchTimeoutException";
    const bool abandoned = cls == "System.Threading.AbandonedMutexException";
    const bool license = cls == "System.ComponentModel.LicenseException";
    constexpr Type runtime_type{Kind::RuntimeType}, duration{Kind::TimeSpan};
    using Op = ExceptionOp;
    if (security && (name.substr(0, 4) == "get_" || name.substr(0, 4) == "set_")) {
        const auto key = name.substr(4);
        const bool read = name.substr(0, 4) == "get_";
        if (!(read ? shape.take({0x20, 0}) : shape.take({0x20, 1, 1}))) return false;
        const auto property = [&](Op op, Type value) {
            return shape.end() && (read ? bind(op, type, value, {}) : bind(op, type, {}, {value}));
        };
        if (key == "PermissionType") return shape.take({0x12}) && shape.runtime("Type") &&
            property(Op::SecurityType, runtime_type);
        if (key == "Method") return shape.take({0x12}) && shape.runtime("MethodInfo", "System.Reflection") &&
            property(Op::SecurityMethod, {Kind::ExceptionMethod});
        if (key == "FailedAssemblyInfo") return shape.take({0x12}) && shape.runtime("AssemblyName", "System.Reflection") &&
            property(Op::SecurityAssembly, object);
        if (shape.take({0x0e})) {
            if (key == "PermissionState") return property(Op::SecurityState, text);
            if (key == "GrantedSet") return property(Op::SecurityGranted, text);
            if (key == "RefusedSet") return property(Op::SecurityRefused, text);
            if (key == "Url") return property(Op::SecurityUrl, text);
        } else if (shape.take({0x1c})) {
            if (key == "Demanded") return property(Op::SecurityDemand, object);
            if (key == "DenySetInstance") return property(Op::SecurityDenied, object);
            if (key == "PermitOnlySetInstance") return property(Op::SecurityOnly, object);
        }
        return false;
    }
    if (culture && name == "get_InvalidCultureName" && shape.end({0x20, 0, 0x0e}))
        return bind(Op::CultureName, type, text, {});
    if (culture && name == "get_InvalidCultureId") return shape.take({0x20, 0, 0x15, 0x11}) &&
        shape.runtime("Nullable`1") && shape.end({1, 8}) && bind(Op::CultureId, type, {Kind::NullableInt}, {});
    if (regex_timeout) {
        if (name == "get_Input" && shape.end({0x20, 0, 0x0e})) return bind(Op::RegexInput, type, text, {});
        if (name == "get_Pattern" && shape.end({0x20, 0, 0x0e})) return bind(Op::RegexPattern, type, text, {});
        if (name == "get_MatchTimeout") return shape.take({0x20, 0, 0x11}) && shape.runtime("TimeSpan") &&
            shape.end() && bind(Op::RegexTimeout, type, duration, {});
    }
    if (abandoned && name == "get_MutexIndex" && shape.end({0x20, 0, 8}))
        return bind(Op::MutexIndex, type, integer, {});
    if (abandoned && name == "get_Mutex") return shape.take({0x20, 0, 0x12}) && shape.type_ref(token) &&
        assembly_type_ref(request.module, token & 0xffffffu, "Mutex", "System.Threading", exception_catalog::Scope::Threading) &&
        shape.end() && bind(Op::MutexHandle, type, object, {});
    if (license && name == "get_LicensedType") return shape.take({0x20, 0, 0x12}) && shape.runtime("Type") &&
        shape.end() && bind(Op::LicensedType, type, runtime_type, {});
    // Family access requires both a derived caller and a receiver typed as
    // that caller. Resolving only the MemberRef would allow an unrelated caller.
    const auto family = [&](Op op, Type ret, std::initializer_list<Type> args) {
        const auto caller = request.module.owners.find(request.caller);
        if ((request.caller >> 24) != 6 || caller == request.module.owners.end() ||
            (caller->second >> 24) != 2 || !exception_assignable(request.module, type.token, caller->second))
            return false;
        return bind(op, {Kind::Exception, caller->second}, ret, args);
    };
    if (cls == "System.Xml.Schema.XmlSchemaValidationException") {
        if (name == "SetSourceObject" && shape.end({0x20, 1, 1, 0x1c}))
            return family(Op::SchemaSource, {}, {object});
        if (name == "get_SourceObject" && shape.end({0x20, 0, 0x1c})) return bind(Op::SchemaSource, type, object, {});
    }
    if (cls == "System.Xml.Schema.XmlSchemaException" && name == "get_SourceSchemaObject")
        return shape.take({0x20, 0, 0x12}) && shape.type_ref(token) &&
            assembly_type_ref(request.module, token & 0xffffffu, "XmlSchemaObject", "System.Xml.Schema",
                              exception_catalog::Scope::XmlReaderWriter) && shape.end() &&
            bind(Op::SchemaObject, type, object, {});
    const bool malformed = cls == "Microsoft.VisualBasic.FileIO.MalformedLineException";
    const bool win32 = cls == "System.ComponentModel.Win32Exception";
    const bool socket = cls == "System.Net.Sockets.SocketException";
    const bool web_socket = cls == "System.Net.WebSockets.WebSocketException";
    const bool network_info = cls == "System.Net.NetworkInformation.NetworkInformationException";
    const bool native_error = socket || web_socket || network_info || cls == "System.Net.HttpListenerException";
    const bool privilege = cls == "System.Security.AccessControl.PrivilegeNotHeldException";
    const bool http_io = cls == "System.Net.Http.HttpIOException";
    const bool protocol = cls == "System.Net.Http.HttpProtocolException";
    const bool reflection_load = cls == "System.Reflection.ReflectionTypeLoadException";
    const bool external = cls == "System.Runtime.InteropServices.ExternalException" ||
                          cls == "System.Runtime.InteropServices.COMException";
    const bool file_error = cls == "System.IO.FileLoadException" || cls == "System.IO.FileNotFoundException";
    const bool xml_message = cls == "System.Xml.XmlException" || cls == "System.Xml.Schema.XmlSchemaException" ||
                             cls == "System.Xml.XPath.XPathException" || cls == "System.Xml.Xsl.XsltException";
    if ((win32 || malformed || reflection_load || external || file_error || security) &&
        name == "ToString" && shape.end({0x20, 0, 0x0e}))
        return bind(ExceptionOp::ToString, type, text, {});
    if ((socket || http_io || reflection_load || culture || file_error || xml_message ||
         cls == "System.Text.Json.JsonException") && name == "get_Message" && shape.end({0x20, 0, 0x0e}))
        return bind(ExceptionOp::Message, type, text, {});
    if (reflection_load && name == "get_LoaderExceptions")
        return shape.take({0x20, 0, 0x1d, 0x12}) && shape.runtime("Exception") && shape.end() &&
               bind(Op::LoaderExceptions, type, array, {});
    if (reflection_load && name == "get_Types")
        return shape.take({0x20, 0, 0x1d, 0x12}) && shape.runtime("Type") && shape.end() &&
               bind(Op::LoadedTypes, type, {Kind::ObjectArray}, {});
    if (((win32 && name == "get_NativeErrorCode") || (native_error && name == "get_ErrorCode")) &&
        shape.end({0x20, 0, 8})) return bind(ExceptionOp::NativeCode, type, integer, {});
    if (((malformed && name == "get_LineNumber") || (protocol && name == "get_ErrorCode")) &&
        shape.end({0x20, 0, 0x0a})) return bind(ExceptionOp::LongCode, type, {Kind::I64}, {});
    if (privilege && name == "get_PrivilegeName" && shape.end({0x20, 0, 0x0e}))
        return bind(ExceptionOp::FileName, type, text, {});
    const auto consume_enum = [&](std::string_view enum_name, std::string_view ns, std::string_view scope) {
        uint32_t ref = 0;
        return shape.type_ref(ref) && assembly_type_ref(request.module, ref & 0xffffffu, enum_name, ns, scope);
    };
    const bool decoder = cls == "System.Text.DecoderFallbackException";
    const bool encoder = cls == "System.Text.EncoderFallbackException";
    const bool mail = cls == "System.Net.Mail.SmtpException";
    const bool web = cls == "System.Net.WebException";
    const auto status = [&] {
        return mail || cls == "System.Net.Mail.SmtpFailedRecipientException"
            ? consume_enum("SmtpStatusCode", "System.Net.Mail", exception_catalog::Scope::NetMail)
            : consume_enum("WebExceptionStatus", "System.Net", exception_catalog::Scope::NetRequests);
    };
    if ((decoder || encoder) && name == "get_Index" && shape.end({0x20, 0, 8}))
        return bind(ExceptionOp::FallbackIndex, type, integer, {});
    if (decoder && name == "get_BytesUnknown" && shape.end({0x20, 0, 0x1d, 5}))
        return bind(ExceptionOp::UnknownBytes, type, {Kind::ByteArray}, {});
    if (encoder && (((name == "get_CharUnknown" || name == "get_CharUnknownHigh" ||
                      name == "get_CharUnknownLow") && shape.end({0x20, 0, 3})) ||
                    (name == "IsUnknownSurrogate" && shape.end({0x20, 0, 2}))))
        return bind(name == "get_CharUnknownHigh" ? ExceptionOp::EncoderHigh :
                    name == "get_CharUnknownLow" ? ExceptionOp::EncoderLow :
                    name == "IsUnknownSurrogate" ? ExceptionOp::EncoderPair :
                    ExceptionOp::EncoderDefault, type, integer, {});
    if ((mail && name == "get_StatusCode") || (web && name == "get_Status"))
        return shape.take({0x20, 0, 0x11}) && status() && shape.end() &&
               bind(mail ? ExceptionOp::SmtpStatus : ExceptionOp::WebStatus, type, integer, {});
    if (mail && name == "set_StatusCode")
        return shape.take({0x20, 1, 1, 0x11}) && status() && shape.end() &&
               bind(ExceptionOp::SetSmtpStatus, type, {}, {integer});
    if (web && name == "get_Response")
        return shape.take({0x20, 0, 0x12}) && consume_enum("WebResponse", "System.Net",
            exception_catalog::Scope::NetRequests) && shape.end() && bind(ExceptionOp::WebResponse, type, object, {});
    if (web_socket && name == "get_WebSocketErrorCode")
        return shape.take({0x20, 0, 0x11}) && consume_enum("WebSocketError", "System.Net.WebSockets",
            exception_catalog::Scope::WebSockets) && shape.end() && bind(ExceptionOp::WebSocketCode, type, integer, {});
    if (socket && name == "get_SocketErrorCode")
        return shape.take({0x20, 0, 0x11}) && consume_enum("SocketError", "System.Net.Sockets",
            exception_catalog::Scope::NetPrimitives) && shape.end() && bind(ExceptionOp::NativeCode, type, integer, {});
    const bool concurrency = cls == "System.Data.DBConcurrencyException";
    const auto row_type = [&] {
        return shape.take({0x12}) && consume_enum("DataRow", "System.Data", exception_catalog::Scope::DataCommon);
    };
    if (concurrency && name == "get_RowCount")
        return shape.end({0x20, 0, 8}) && bind(Op::ConcurrencyCount, type, integer, {});
    if (concurrency && name == "get_Row")
        return shape.take({0x20, 0}) && row_type() && shape.end() && bind(Op::ConcurrencyRow, type, object, {});
    if (concurrency && name == "set_Row")
        return shape.take({0x20, 1, 1}) && row_type() && shape.end() && bind(Op::ConcurrencyRow, type, {}, {object});
    if (concurrency && name == "CopyToRows") {
        if (shape.take({0x20, 1, 1, 0x1d})) return row_type() && shape.end() &&
            bind(Op::CopyRows, type, {}, {{Kind::ObjectArray}});
        return shape.take({0x20, 2, 1, 0x1d}) && row_type() && shape.end({8}) &&
               bind(Op::CopyRows, type, {}, {{Kind::ObjectArray}, integer});
    }
    if (cls == "System.Data.Common.DbException") {
        if (name == "get_IsTransient" && shape.end({0x20, 0, 2})) return bind(Op::DbTransient, type, integer, {});
        if (name == "get_SqlState" && shape.end({0x20, 0, 0x0e})) return bind(Op::DbState, type, text, {});
        if (name == "get_BatchCommand" || name == "get_DbBatchCommand") {
            if (!shape.take({0x20, 0, 0x12}) || !consume_enum("DbBatchCommand", "System.Data.Common",
                exception_catalog::Scope::DataCommon) || !shape.end()) return false;
            return name == "get_DbBatchCommand" ? family(Op::DbCommand, object, {}) :
                   bind(Op::DbCommand, type, object, {});
        }
    }
    const bool validation = cls == "System.ComponentModel.DataAnnotations.ValidationException";
    const auto attribute = [&] {
        return shape.take({0x12}) && consume_enum("ValidationAttribute", "System.ComponentModel.DataAnnotations",
                                                exception_catalog::Scope::ComponentModelAnnotations);
    };
    if (validation && name == "get_ValidationAttribute")
        return shape.take({0x20, 0}) && attribute() && shape.end() && bind(Op::ValidationAttribute, type, object, {});
    if (validation && name == "get_Value" && shape.end({0x20, 0, 0x1c}))
        return bind(Op::ValidationValue, type, object, {});
    if (cls == "System.Text.Json.JsonException" && name == "get_Path" && shape.end({0x20, 0, 0x0e}))
        return bind(Op::JsonPath, type, text, {});
    if ((http_io || cls == "System.Net.Http.HttpRequestException") && name == "get_HttpRequestError")
        return shape.take({0x20, 0, 0x11}) && consume_enum("HttpRequestError", "System.Net.Http",
            exception_catalog::Scope::NetHttp) && shape.end() && bind(ExceptionOp::HttpRequestCode, type, integer, {});
    const bool file = cls == "System.BadImageFormatException" || file_error;
    const bool xml = cls == "System.Xml.XmlException" || cls == "System.Xml.Schema.XmlSchemaException";
    const bool smtp = cls == "System.Net.Mail.SmtpFailedRecipientException";
    const bool satellite = cls == "System.Resources.MissingSatelliteAssemblyException";
    if (cls == "System.Runtime.InteropServices.ExternalException" && name == "get_ErrorCode" &&
        shape.end({0x20, 0, 8})) return bind(ExceptionOp::ExternalCode, type, integer, {});
    if (cls == "System.Runtime.InteropServices.SEHException" && name == "CanResume" &&
        shape.end({0x20, 0, 2})) return bind(ExceptionOp::NeverResume, type, integer, {});
    if (xml || cls == "System.Xml.Xsl.XsltException") {
        if (name == "get_LineNumber" && shape.end({0x20, 0, 8})) return bind(ExceptionOp::XmlLine, type, integer, {});
        if (name == "get_LinePosition" && shape.end({0x20, 0, 8})) return bind(ExceptionOp::XmlPosition, type, integer, {});
        if (name == "get_SourceUri" && shape.end({0x20, 0, 0x0e})) return bind(ExceptionOp::XmlUri, type, text, {});
    }
    if (name == "Handle" && cls == "System.AggregateException") {
        if (!shape.take({0x20, 1, 1, 0x15, 0x12}) || !shape.runtime("Func`2") ||
            !shape.take({2, 0x12}) || !shape.runtime("Exception") || !shape.end({2})) return false;
        const auto callback = exception_predicate_spec(request.module);
        return callback.kind == Kind::Delegate && bind(ExceptionOp::Handle, type, {}, {callback});
    }
    if (name == "get_InnerExceptions" && cls == "System.AggregateException") {
        return shape.take({0x20, 0, 0x15, 0x12}) &&
               shape.runtime("ReadOnlyCollection`1", "System.Collections.ObjectModel") &&
               shape.take({1, 0x12}) && shape.runtime("Exception") && shape.end() &&
               bind(ExceptionOp::InnerList, type, list, {});
    }
    if (name == "get_OffendingNumber" && cls == "System.NotFiniteNumberException" && shape.end({0x20, 0, 0x0d}))
        return bind(ExceptionOp::Number, type, real, {});
    if ((name == "get_UnmatchedValue" && cls == "System.Runtime.CompilerServices.SwitchExpressionException") ||
        (name == "get_WrappedException" && cls == "System.Runtime.CompilerServices.RuntimeWrappedException"))
        return shape.end({0x20, 0, 0x1c}) && bind(ExceptionOp::WrappedObject, type, object, {});
    if (cls == "System.Exception" && shape.end({0x20, 1, 1, 0x0e})) {
        if (name == "set_HelpLink") return bind(ExceptionOp::SetHelp, type, {}, {text});
        if (name == "set_Source") return bind(ExceptionOp::SetSource, type, {}, {text});
    }
    if (shape.end({0x20, 0, 0x0e})) {
        if (cls == "System.Exception") {
            if (name == "get_HelpLink") return bind(ExceptionOp::GetHelp, type, text, {});
            if (name == "get_Source") return bind(ExceptionOp::GetSource, type, text, {});
            if (name == "get_StackTrace") return bind(ExceptionOp::StackTrace, type, text, {});
        }
        if ((satellite && name == "get_CultureName") || (smtp && name == "get_FailedRecipient"))
            return bind(ExceptionOp::FileName, type, text, {});
        if (file) {
            if (name == "get_FileName") return bind(ExceptionOp::FileName, type, text, {});
            if (name == "get_FusionLog") return bind(ExceptionOp::FusionLog, type, text, {});
        }
        if (cls == "System.ComponentModel.WarningException") {
            if (name == "get_HelpUrl") return bind(ExceptionOp::HelpUrl, type, text, {});
            if (name == "get_HelpTopic") return bind(ExceptionOp::HelpTopic, type, text, {});
        }
        if (cls == "System.TypeLoadException" && name == "get_TypeName")
            return bind(ExceptionOp::GetTypeName, type, text, {});
    }
    if (name != ".ctor") return false;
    const auto ctor = [&](ExceptionOp op, std::initializer_list<Type> args) {
        return bind(op, type, {}, args, Builtin::ExceptionCtor);
    };
    if (decoder && shape.end({0x20, 3, 1, 0x0e, 0x1d, 5, 8}))
        return ctor(ExceptionOp::DecoderBytes, {text, {Kind::ByteArray}, integer});
    // Shape::take advances on partial matches. Probe a copy when alternatives share a prefix.
    const auto prefix = [&](std::initializer_list<uint8_t> tags) {
        auto probe = shape;
        return probe.take(tags) && shape.take(tags);
    };
    const auto inner = [&] {
        return shape.take({0x12}) && shape.runtime("Exception", "System", &token) && shape.end();
    };
    if (security) {
        if (prefix({0x20, 2, 1, 0x0e, 0x12})) return shape.runtime("Type") && shape.end() &&
            ctor(Op::SecurityCtor, {text, runtime_type});
        return prefix({0x20, 3, 1, 0x0e, 0x12}) && shape.runtime("Type") && shape.end({0x0e}) &&
            ctor(Op::SecurityCtor, {text, runtime_type, text});
    }
    if (license) {
        if (prefix({0x20, 1, 1, 0x12})) return shape.runtime("Type") && shape.end() &&
            ctor(Op::LicenseCtor, {runtime_type});
        if (prefix({0x20, 2, 1, 0x12})) return shape.runtime("Type") && shape.end({0x1c}) &&
            ctor(Op::LicenseCtor, {runtime_type, object});
        if (prefix({0x20, 3, 1, 0x12})) return shape.runtime("Type") && shape.end({0x1c, 0x0e}) &&
            ctor(Op::LicenseCtor, {runtime_type, object, text});
        return prefix({0x20, 4, 1, 0x12}) && shape.runtime("Type") && shape.take({0x1c, 0x0e}) && inner() &&
            ctor(Op::LicenseCtor, {runtime_type, object, text, {Kind::Exception, token}});
    }
    if (culture) {
        if (shape.end({0x20, 2, 1, 0x0e, 0x0e})) return ctor(Op::CultureParam, {text, text});
        if (!prefix({0x20, 3, 1, 0x0e})) return false;
        const bool numeric = shape.take({8});
        if (!numeric && !shape.take({0x0e})) return false;
        const auto invalid = numeric ? integer : text;
        if (shape.end({0x0e})) return ctor(Op::CultureParam, {text, invalid, text});
        return inner() && ctor(Op::CultureCause, {text, invalid, {Kind::Exception, token}});
    }
    if (abandoned) {
        const auto wait = [&] {
            return shape.take({8, 0x12}) && shape.runtime("WaitHandle", "System.Threading") && shape.end();
        };
        if (prefix({0x20, 2, 1})) return wait() && ctor(Op::MutexCtor, {integer, object});
        if (prefix({0x20, 3, 1, 0x0e})) return wait() && ctor(Op::MutexCtor, {text, integer, object});
        return prefix({0x20, 4, 1, 0x0e, 0x12}) && shape.runtime("Exception", "System", &token) && wait() &&
            ctor(Op::MutexCtor, {text, {Kind::Exception, token}, integer, object});
    }
    if (regex_timeout) return prefix({0x20, 3, 1, 0x0e, 0x0e, 0x11}) && shape.runtime("TimeSpan") &&
        shape.end() && ctor(Op::RegexCtor, {text, text, duration});
    if ((mail || smtp) && (prefix({0x20, 1, 1, 0x11}) || prefix({0x20, 2, 1, 0x11}) ||
                           prefix({0x20, 3, 1, 0x11}))) {
        if (!status()) return false;
        // Validate the argument count independently of the tail.
        const auto arity = [&](uint8_t n) { auto sig = request.shape; return sig.take({0x20, n}); };
        if (mail && arity(1)) return shape.end() && ctor(ExceptionOp::SmtpCtor, {integer});
        if (arity(2)) return shape.end({0x0e}) &&
            ctor(mail ? ExceptionOp::SmtpCtor : ExceptionOp::RecipientCtor, {integer, text});
        return smtp && arity(3) && shape.end({0x0e, 0x0e}) &&
               ctor(ExceptionOp::RecipientCtor, {integer, text, text});
    }
    if (web && prefix({0x20, 2, 1, 0x0e, 0x11}))
        return status() && shape.end() && ctor(ExceptionOp::WebCtor, {text, integer});
    if (web && prefix({0x20, 4, 1, 0x0e, 0x12}))
        return shape.runtime("Exception", "System", &token) && shape.take({0x11}) && status() &&
               shape.take({0x12}) && consume_enum("WebResponse", "System.Net", exception_catalog::Scope::NetRequests) &&
               shape.end() && ctor(ExceptionOp::WebCtor, {text, {Kind::Exception, token}, integer, object});
    if (native_error || win32) {
        if (shape.end({0x20, 0, 1})) return ctor(Op::NativeSystem, {});
        if (shape.end({0x20, 1, 1, 8})) return ctor(Op::NativeSystem, {integer});
    }
    if (reflection_load) {
        const bool message = shape.take({0x20, 3, 1});
        if (!message && !shape.take({0x20, 2, 1})) return false;
        if (!shape.take({0x1d, 0x12}) || !shape.runtime("Type") ||
            !shape.take({0x1d, 0x12}) || !shape.runtime("Exception")) return false;
        if (message) return shape.end({0x0e}) && ctor(Op::LoadTypesCtor, {{Kind::ObjectArray}, array, text});
        return shape.end() && ctor(Op::LoadTypesCtor, {{Kind::ObjectArray}, array});
    }
    if (concurrency && shape.take({0x20, 3, 1, 0x0e, 0x12}))
        return shape.runtime("Exception", "System", &token) && shape.take({0x1d}) && row_type() && shape.end() &&
               ctor(Op::ConcurrencyCtor, {text, {Kind::Exception, token}, {Kind::ObjectArray}});
    if (cls == "System.Xml.Xsl.XsltCompileException" && shape.take({0x20, 4, 1, 0x12}))
        return shape.runtime("Exception", "System", &token) && shape.end({0x0e, 8, 8}) &&
               ctor(Op::XsltCompile, {{Kind::Exception, token}, text, integer, integer});
    if (validation && shape.take({0x20, 3, 1, 0x0e}))
        return attribute() && shape.end({0x1c}) && ctor(Op::ValidationCtor, {text, object, object});
    if ((cls == "System.Security.Cryptography.CryptographicException" ||
         cls == "System.Security.Cryptography.CryptographicUnexpectedOperationException") &&
        shape.end({0x20, 2, 1, 0x0e, 0x0e})) return ctor(Op::CryptoFormat, {text, text});
    if (cls == "System.Security.Cryptography.CryptographicException" && shape.end({0x20, 1, 1, 8}))
        return ctor(Op::CryptoCode, {integer});
    if (cls == "System.Security.Cryptography.X509Certificates.Pkcs12LoadLimitExceededException" &&
        shape.end({0x20, 1, 1, 0x0e})) return ctor(Op::Pkcs12Limit, {text});
    // DbException is abstract. These protected constructors are callable only
    // after the local constructor forwarding chain has been checked.
    if (cls == "System.Data.Common.DbException" && request.forwarding_exception) {
        constexpr auto ordinary = static_cast<Op>(0);
        if (shape.end({0x20, 0, 1})) return ctor(ordinary, {});
        if (shape.end({0x20, 1, 1, 0x0e})) return ctor(ordinary, {text});
        return shape.take({0x20, 2, 1, 0x0e, 0x12}) && shape.runtime("Exception", "System", &token) &&
               shape.end() && ctor(ordinary, {text, {Kind::Exception, token}});
    }
    if (!network_info && (native_error || win32) && shape.end({0x20, 2, 1, 8, 0x0e}))
        return ctor(ExceptionOp::NativeMessage, {integer, text});
    if (web_socket) {
        const auto cause = [&] {
            return shape.take({0x12}) && shape.runtime("Exception", "System", &token) && shape.end();
        };
        if (shape.end({0x20, 1, 1, 0x0e})) return ctor(ExceptionOp::SocketText, {text});
        if (prefix({0x20, 2, 1, 0x0e}))
            return cause() && ctor(ExceptionOp::SocketText, {text, {Kind::Exception, token}});
        if (prefix({0x20, 2, 1, 8}))
            return cause() && ctor(ExceptionOp::SocketText, {integer, {Kind::Exception, token}});
        const auto kind = [&] {
            return consume_enum("WebSocketError", "System.Net.WebSockets", exception_catalog::Scope::WebSockets);
        };
        if (prefix({0x20, 1, 1, 0x11})) return kind() && shape.end() && ctor(ExceptionOp::SocketKind, {integer});
        if (prefix({0x20, 2, 1, 0x11})) {
            if (!kind()) return false;
            if (shape.end({8})) return ctor(ExceptionOp::SocketKindNative, {integer, integer});
            if (shape.end({0x0e})) return ctor(ExceptionOp::SocketKind, {integer, text});
            return cause() && ctor(ExceptionOp::SocketKind, {integer, {Kind::Exception, token}});
        }
        if (prefix({0x20, 3, 1, 0x11})) {
            if (!kind()) return false;
            if (shape.end({8, 0x0e})) return ctor(ExceptionOp::SocketKindNative, {integer, integer, text});
            if (shape.take({8})) return cause() &&
                ctor(ExceptionOp::SocketKindNative, {integer, integer, {Kind::Exception, token}});
            return shape.take({0x0e}) && cause() && ctor(ExceptionOp::SocketKind, {integer, text, {Kind::Exception, token}});
        }
        return prefix({0x20, 4, 1, 0x11}) && kind() && shape.take({8, 0x0e}) && cause() &&
               ctor(ExceptionOp::SocketKindNative, {integer, integer, text, {Kind::Exception, token}});
    }
    if (privilege) {
        if (shape.end({0x20, 1, 1, 0x0e})) return ctor(ExceptionOp::Privilege, {text});
        return shape.take({0x20, 2, 1, 0x0e, 0x12}) && shape.runtime("Exception", "System", &token) &&
               shape.end() && ctor(ExceptionOp::Privilege, {text, {Kind::Exception, token}});
    }
    if (malformed) {
        if (shape.end({0x20, 2, 1, 0x0e, 0x0a})) return ctor(ExceptionOp::MalformedLine, {text, {Kind::I64}});
        return shape.take({0x20, 3, 1, 0x0e, 0x0a, 0x12}) && shape.runtime("Exception", "System", &token) &&
               shape.end() && ctor(ExceptionOp::MalformedLine, {text, {Kind::I64}, {Kind::Exception, token}});
    }
    if (protocol || http_io) {
        if (protocol) {
            if (!shape.take({0x20, 3, 1, 0x0a})) return false;
        } else if (!shape.take({0x20, 3, 1, 0x11}) ||
                   !consume_enum("HttpRequestError", "System.Net.Http", exception_catalog::Scope::NetHttp)) return false;
        return shape.take({0x0e, 0x12}) && shape.runtime("Exception", "System", &token) && shape.end() &&
               ctor(protocol ? ExceptionOp::HttpProtocol : ExceptionOp::HttpIo,
                    {protocol ? Type{Kind::I64} : integer, text, {Kind::Exception, token}});
    }
    if ((cls == "System.InvalidCastException" || cls == "System.IO.IOException" ||
         cls == "System.Runtime.InteropServices.COMException" || cls == "System.Runtime.InteropServices.ExternalException" ||
         cls == "System.ComponentModel.Design.CheckoutException") && shape.end({0x20, 2, 1, 0x0e, 8}))
        return ctor(ExceptionOp::Cast, {text, integer});
    if ((cls == "System.Reflection.TargetInvocationException" || cls == "System.Threading.Channels.ChannelClosedException" ||
         cls == "System.Threading.BarrierPostPhaseException") && shape.take({0x20, 1, 1, 0x12}))
        return shape.runtime("Exception", "System", &token) && shape.end() && ctor(ExceptionOp::Cause, {{Kind::Exception, token}});
    const bool data = cls == "System.Data.DataException" || cls == "System.Data.EvaluateException" ||
                      cls == "System.Data.InvalidExpressionException" || cls == "System.Data.SyntaxErrorException";
    if ((data || cls == "System.Net.Http.HttpRequestException" || cls == "System.Net.WebException") &&
        shape.take({0x20, 2, 1, 0x0e, 0x12}))
        return shape.runtime("Exception", "System", &token) && shape.end() &&
               ctor(data ? ExceptionOp::DataCause : ExceptionOp::NetworkCause, {text, {Kind::Exception, token}});
    if ((xml || cls == "System.Xml.Schema.XmlSchemaValidationException" ||
         cls == "System.Xml.Schema.XmlSchemaInferenceException") && shape.take({0x20, 4, 1, 0x0e, 0x12}))
        return shape.runtime("Exception", "System", &token) && shape.end({8, 8}) &&
               ctor(ExceptionOp::XmlLocation, {text, {Kind::Exception, token}, integer, integer});
    if (cls == "System.NotFiniteNumberException") {
        if (shape.end({0x20, 1, 1, 0x0d})) return ctor(ExceptionOp::Floating, {real});
        if (shape.end({0x20, 2, 1, 0x0e, 0x0d})) return ctor(ExceptionOp::Floating, {text, real});
        return shape.take({0x20, 3, 1, 0x0e, 0x0d, 0x12}) && shape.runtime("Exception", "System", &token) &&
               shape.end() && ctor(ExceptionOp::Floating, {text, real, {Kind::Exception, token}});
    }
    if (cls == "System.AggregateException") {
        const auto array_form = [&](Shape spec, bool message) {
            return spec.take({0x20, static_cast<uint8_t>(message ? 2 : 1), 1}) &&
                   (!message || spec.take({0x0e})) &&
                   spec.take({0x1d, 0x12}) && spec.runtime("Exception") && spec.end();
        };
        const auto enum_form = [&](Shape spec, bool message) {
            return spec.take({0x20, static_cast<uint8_t>(message ? 2 : 1), 1}) &&
                   (!message || spec.take({0x0e})) &&
                   spec.take({0x15, 0x12}) && spec.runtime("IEnumerable`1", "System.Collections.Generic") &&
                   spec.take({1, 0x12}) && spec.runtime("Exception") && spec.end();
        };
        constexpr Type seq{Kind::ExceptionList, 1};
        if (array_form(shape, false)) return ctor(ExceptionOp::AggregateMany, {array});
        if (array_form(shape, true)) return ctor(ExceptionOp::AggregateMany, {text, array});
        if (enum_form(shape, false)) return ctor(ExceptionOp::AggregateMany, {seq});
        return enum_form(shape, true) && ctor(ExceptionOp::AggregateMany, {text, seq});
    }
    if (file || smtp || satellite) {
        if (!smtp && shape.end({0x20, 2, 1, 0x0e, 0x0e})) return ctor(ExceptionOp::BadImage, {text, text});
        if (satellite) return false;
        return shape.take({0x20, 3, 1, 0x0e, 0x0e, 0x12}) && shape.runtime("Exception", "System", &token) &&
               shape.end() && ctor(ExceptionOp::BadImage, {text, text, {Kind::Exception, token}});
    }
    if (cls == "System.ComponentModel.WarningException") {
        if (shape.end({0x20, 2, 1, 0x0e, 0x0e})) return ctor(ExceptionOp::Warning, {text, text});
        return shape.end({0x20, 3, 1, 0x0e, 0x0e, 0x0e}) && ctor(ExceptionOp::Warning, {text, text, text});
    }
    if (cls == "System.ComponentModel.InvalidEnumArgumentException" &&
        shape.take({0x20, 3, 1, 0x0e, 8, 0x12}) && shape.runtime("Type") && shape.end())
        return ctor(ExceptionOp::EnumArgument, {text, integer, {Kind::RuntimeType}});
    if ((cls == "System.MissingMethodException" || cls == "System.MissingFieldException" ||
         cls == "System.MissingMemberException") && shape.end({0x20, 2, 1, 0x0e, 0x0e}))
        return ctor(ExceptionOp::Missing, {text, text});
    if (cls == "System.Runtime.CompilerServices.SwitchExpressionException") {
        if (shape.end({0x20, 1, 1, 0x1c})) return ctor(ExceptionOp::Switch, {object});
        return shape.take({0x20, 1, 1, 0x12}) && shape.runtime("Exception", "System", &token) &&
               shape.end() && ctor(ExceptionOp::SwitchCause, {{Kind::Exception, token}});
    }
    return cls == "System.Runtime.CompilerServices.RuntimeWrappedException" && shape.end({0x20, 1, 1, 0x1c}) &&
           ctor(ExceptionOp::Wrapped, {object});
}

bool bind_exception_extra(const BindingRequest& request, Call& result) {
    if (request.instantiated || (request.parent & 7u) != 1) return false;
    const auto token = 0x01000000u | (request.parent >> 3);
    const Type owner{Kind::Exception, token};
    constexpr Type text{Kind::String}, object{Kind::Object}, integer{Kind::I32};
    const auto bind = [&](ExceptionOp op, std::initializer_list<Type> args, Type ret = Type{}) {
        const bool ctor = request.name == ".ctor";
        const bool instance = request.name != "ThrowIf";
        result = {{ret, args, instance}, instance ? owner : Type{}, request.token,
                  ctor ? Builtin::ExceptionCtor : Builtin::ExceptionExtra, static_cast<uint32_t>(op)};
        return true;
    };
    auto shape = request.shape;
    if (request.name == "ThrowIf" && request.runtime_owner("ObjectDisposedException")) {
        if (shape.end({0, 2, 1, 2, 0x1c})) return bind(ExceptionOp::DisposedObject, {integer, object});
        return shape.take({0, 2, 1, 2, 0x12}) && shape.runtime("Type") && shape.end() &&
               bind(ExceptionOp::DisposedType, {integer, {Kind::RuntimeType}});
    }
    if (request.name == "Flatten" && request.runtime_owner("AggregateException")) {
        return shape.take({0x20, 0, 0x12}) && shape.runtime("AggregateException") && shape.end() &&
               bind(ExceptionOp::Flatten, {}, owner);
    }
    if (shape.end({0x20, 0, 0x0e})) {
        if (request.name == "get_ParamName" && request.runtime_owner("ArgumentException"))
            return bind(ExceptionOp::ParamName, {}, text);
        if (request.name == "get_ObjectName" && request.runtime_owner("ObjectDisposedException"))
            return bind(ExceptionOp::GetObjectName, {}, text);
        if (request.name == "get_TypeName" && request.runtime_owner("TypeInitializationException"))
            return bind(ExceptionOp::GetTypeName, {}, text);
    }
    if (request.name == "get_ActualValue" && request.runtime_owner("ArgumentOutOfRangeException") &&
        shape.end({0x20, 0, 0x1c})) return bind(ExceptionOp::ActualValue, {}, object);
    if (request.name != ".ctor") return false;
    if (request.runtime_owner("ArgumentNullException") || request.runtime_owner("ArgumentOutOfRangeException") ||
        request.runtime_owner("DuplicateWaitObjectException")) {
        if (shape.end({0x20, 1, 1, 0x0e})) return bind(ExceptionOp::Name, {text});
        if (shape.end({0x20, 2, 1, 0x0e, 0x0e})) return bind(ExceptionOp::NameMessage, {text, text});
        return request.runtime_owner("ArgumentOutOfRangeException") &&
               shape.end({0x20, 3, 1, 0x0e, 0x1c, 0x0e}) && bind(ExceptionOp::Actual, {text, object, text});
    }
    if (request.runtime_owner("ObjectDisposedException")) {
        if (shape.end({0x20, 1, 1, 0x0e})) return bind(ExceptionOp::ObjectName, {text});
        return shape.end({0x20, 2, 1, 0x0e, 0x0e}) && bind(ExceptionOp::ObjectMessage, {text, text});
    }
    uint32_t cause = 0;
    if (request.runtime_owner("ArgumentException")) {
        if (shape.end({0x20, 2, 1, 0x0e, 0x0e})) return bind(ExceptionOp::MessageName, {text, text});
        return shape.take({0x20, 3, 1, 0x0e, 0x0e, 0x12}) && shape.runtime("Exception", "System", &cause) &&
               shape.end() && bind(ExceptionOp::MessageNameCause, {text, text, {Kind::Exception, cause}});
    }
    if (shape.take({0x20, 2, 1, 0x0e, 0x12}) && shape.runtime("Exception", "System", &cause) && shape.end()) {
        if (request.runtime_owner("AggregateException"))
            return bind(ExceptionOp::Aggregate, {text, {Kind::Exception, cause}});
        if (request.runtime_owner("TypeInitializationException"))
            return bind(ExceptionOp::TypeInit, {text, {Kind::Exception, cause}});
    }
    return false;
}

}  // namespace

bool bind_throw_helper(const BindingRequest& request, Call& result) {
    if (request.name == "FromCanceled" && request.runtime_owner("Task", "System.Threading.Tasks")) {
        auto shape = request.shape;
        if (request.instantiated) {
            if (request.method_arity != 1 || request.method_argument_tag != 8 ||
                !shape.take({0x10, 1, 1, 0x15, 0x12}) || !shape.runtime("Task`1", "System.Threading.Tasks") ||
                !shape.take({1, 0x1e, 0})) return false;
        } else if (request.method_arity || !shape.take({0, 1, 0x12}) ||
                   !shape.runtime("Task", "System.Threading.Tasks")) {
            return false;
        }
        if (!shape.take({0x11}) || !shape.runtime("CancellationToken", "System.Threading") || !shape.end())
            return false;
        const Type task{Kind::TaskValue, request.instantiated ? 1u : 0u};
        result = {{task, {{Kind::CancelToken}}, false}, {}, request.token, Builtin::ExceptionExtra,
                  static_cast<uint32_t>(ExceptionOp::FromCanceled)};
        return true;
    }
    if (bind_trace(request, result)) return true;
    if (bind_serialization(request, result)) return true;
    if (bind_deep_exception(request, result)) return true;
    if (bind_exception_service(request, result) || bind_exception_extra(request, result)) return true;
    // All range guards and both string guards require their CoreLib IL.
    if (request.instantiated || request.name != "ThrowIfNull" ||
        !request.runtime_owner("ArgumentNullException")) return false;
    Type value;
    if (request.shape.end({0, 2, 1, 0x1c, 0x0e})) value = {Kind::Object};
    else if (request.shape.end({0, 2, 1, 0x0f, 1, 0x0e})) value = {Kind::StackPtr};
    else return false;
    result = {{{}, {value, {Kind::String}}, false}, {}, request.token, Builtin::ThrowHelper, 0};
    return true;
}

}  // namespace novaclr::vm::typed
