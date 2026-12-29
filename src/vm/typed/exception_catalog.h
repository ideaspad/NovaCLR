#ifndef NOVACLR_VM_TYPED_EXCEPTION_CATALOG_H
#define NOVACLR_VM_TYPED_EXCEPTION_CATALOG_H

#include <cstdint>
#include <string_view>

namespace novaclr::vm::typed::exception_catalog {

// Base, sealed and public constructors from Microsoft.NETCore.App.Ref
// 10.0.14, tools/compat/surface (surface.jsonl SHA-256
// e8a786b9add916963a72f2b0f0d3c169633fec4fb810aa5e4d65f17d64c88071).
// HRESULT and en-US messages checked with Microsoft.NETCore.App 10.0.14.
// Each bit n admits only the canonical signature of arity n. Parameter
// names, object names, type names and aggregate inner lists do not have
// the same semantics as a message and an optional inner exception.
// Only include signatures with a fixed HRESULT across messages and causes.
// The inner exception can supply the HRESULT for e.g. HttpRequestException.
// Several DataException subclasses also change HRESULT for arity two.
enum Constructors : unsigned {
    none = 0, empty_only = 1, empty_message = 3, inner_only = 4, empty_inner = 5, message_inner = 6, all = 7
};

// Assembly identities from Microsoft.NETCore.App.Ref 10.0.14. Never match on a simple name alone.
namespace Scope {
inline constexpr std::string_view AccessControl = "System.Security.AccessControl"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view HttpListener = "System.Net.HttpListener"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
inline constexpr std::string_view PrincipalWindows = "System.Security.Principal.Windows"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view VisualBasic = "Microsoft.VisualBasic.Core"
    ", Version=15.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view WebSockets = "System.Net.WebSockets"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view Win32 = "Microsoft.Win32.Primitives"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view CSharp = "Microsoft.CSharp"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view Runtime{}; // Validated by is_runtime_ref.
inline constexpr std::string_view ComponentModelAnnotations = "System.ComponentModel.Annotations"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view DataCommon = "System.Data.Common"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view DiagnosticsTracing = "System.Diagnostics.Tracing"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view FormatsAsn1 = "System.Formats.Asn1"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
inline constexpr std::string_view IOFileSystemDriveInfo = "System.IO.FileSystem.DriveInfo"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view IOFileSystemWatcher = "System.IO.FileSystem.Watcher"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view IOIsolatedStorage = "System.IO.IsolatedStorage"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view NetHttp = "System.Net.Http"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view NetMail = "System.Net.Mail"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
inline constexpr std::string_view NetworkInformation = "System.Net.NetworkInformation"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view NetPing = "System.Net.Ping"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view NetPrimitives = "System.Net.Primitives"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view NetRequests = "System.Net.Requests"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view NetSecurity = "System.Net.Security"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view Primitives = "System.ComponentModel.Primitives"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view ReflectionMetadata = "System.Reflection.Metadata"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view RuntimeInteropServices = "System.Runtime.InteropServices"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view RuntimeSerializationPrimitives = "System.Runtime.Serialization.Primitives"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view SecurityCryptography = "System.Security.Cryptography"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view TextJson = "System.Text.Json"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
inline constexpr std::string_view TextRegularExpressions = "System.Text.RegularExpressions"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view Threading = "System.Threading"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view ThreadingChannels = "System.Threading.Channels"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
inline constexpr std::string_view ThreadingThread = "System.Threading.Thread"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view TransactionsLocal = "System.Transactions.Local"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
inline constexpr std::string_view TypeConverter = "System.ComponentModel.TypeConverter"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view XmlReaderWriter = "System.Xml.ReaderWriter"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view XmlXPath = "System.Xml.XPath"
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
}  // namespace Scope

struct ExceptionClass {
    const char* qualified;
    std::string_view base;
    bool sealed;
    Constructors constructors;
    uint32_t hresult;
    const char* message;
    std::string_view scope = Scope::Runtime;
    // Passing null to a message constructor need not equal calling ().
    // A null pointer indicates a context-dependent, unsupported result.
    const char* null_message = message;
    std::string_view name = scope == Scope::CSharp || scope == Scope::VisualBasic
        ? qualified : qualified + sizeof("System.") - 1;
};

inline constexpr ExceptionClass hierarchy[] = {
    {"System.AccessViolationException", "SystemException", false, all, 0x80004003u,
     "Attempted to read or write protected memory. This is often an indication that other memory is corrupt."},
    {"System.AggregateException", "Exception", false, empty_message, 0x80131500u,
     "One or more errors occurred."},
    {"System.AppDomainUnloadedException", "SystemException", false, all, 0x80131014u,
     "Attempted to access an unloaded AppDomain."},
    {"System.ApplicationException", "Exception", false, all, 0x80131600u,
     "Error in the application.", Scope::Runtime, "Exception of type 'System.ApplicationException' was thrown."},
    {"System.ArgumentException", "SystemException", false, all, 0x80070057u,
     "Value does not fall within the expected range."},
    {"System.ArgumentNullException", "ArgumentException", false, empty_inner, 0x80004003u,
     "Value cannot be null."},
    {"System.ArgumentOutOfRangeException", "ArgumentException", false, empty_inner, 0x80131502u,
     "Specified argument was out of the range of valid values."},
    {"System.ArithmeticException", "SystemException", false, all, 0x80070216u,
     "Overflow or underflow in the arithmetic operation."},
    {"System.ArrayTypeMismatchException", "SystemException", false, all, 0x80131503u,
     "Attempted to access an element as a type incompatible with the array."},
    {"System.BadImageFormatException", "SystemException", false, all, 0x8007000bu,
     "Format of the executable (.exe) or library (.dll) is invalid.", Scope::Runtime, nullptr},
    {"System.CannotUnloadAppDomainException", "SystemException", false, all, 0x80131015u,
     "Attempt to unload the AppDomain failed."},
    {"System.Collections.Generic.KeyNotFoundException", "SystemException", false, all, 0x80131577u,
     "The given key was not present in the dictionary."},
    {"System.ComponentModel.DataAnnotations.ValidationException", "Exception", false, all, 0x80131500u,
     "Exception of type 'System.ComponentModel.DataAnnotations.ValidationException' was thrown.",
     Scope::ComponentModelAnnotations},
    {"System.ComponentModel.Design.CheckoutException",
     "Runtime.InteropServices.ExternalException", false, all, 0x80004005u,
     "External component has thrown an exception.", Scope::TypeConverter},
    {"System.ComponentModel.InvalidAsynchronousStateException", "ArgumentException", false, all, 0x80070057u,
     "Value does not fall within the expected range.", Scope::Primitives},
    {"System.ComponentModel.InvalidEnumArgumentException", "ArgumentException", false, all, 0x80070057u,
     "Value does not fall within the expected range.", Scope::Primitives},
    {"System.ComponentModel.LicenseException", "SystemException", false, none, 0x80131901u,
     nullptr, Scope::TypeConverter},
    {"System.ComponentModel.WarningException", "SystemException", false, all, 0x80131501u,
     "Exception of type 'System.ComponentModel.WarningException' was thrown.", Scope::TypeConverter},
    {"System.ComponentModel.Win32Exception", "Runtime.InteropServices.ExternalException", false, message_inner, 0x80004005u,
     "External component has thrown an exception.", Scope::Win32},
    {"System.ContextMarshalException", "SystemException", false, all, 0x80131504u,
     "Attempted to marshal an object across a context boundary.", Scope::Runtime,
     "Exception of type 'System.ContextMarshalException' was thrown."},
    {"System.Data.Common.DbException", "Runtime.InteropServices.ExternalException", false, none, 0x80004005u,
     "External component has thrown an exception.", Scope::DataCommon},
    {"System.Data.ConstraintException", "Data.DataException", false, all, 0x8013192au,
     "Constraint Exception.", Scope::DataCommon},
    {"System.Data.DBConcurrencyException", "SystemException", true, all, 0x80131935u,
     "DB concurrency violation.", Scope::DataCommon},
    {"System.Data.DataException", "SystemException", false, empty_message, 0x80131920u,
     "Data Exception.", Scope::DataCommon},
    {"System.Data.DeletedRowInaccessibleException", "Data.DataException", false, all, 0x80131921u,
     "Deleted rows inaccessible.", Scope::DataCommon},
    {"System.Data.DuplicateNameException", "Data.DataException", false, all, 0x80131922u,
     "Duplicate name not allowed.", Scope::DataCommon},
    {"System.Data.EvaluateException", "Data.InvalidExpressionException", false, empty_message, 0x80131920u,
     "Data Exception.", Scope::DataCommon},
    {"System.Data.InRowChangingEventException", "Data.DataException", false, all, 0x80131923u,
     "Operation not supported in the RowChanging event.", Scope::DataCommon},
    {"System.Data.InvalidConstraintException", "Data.DataException", false, all, 0x80131924u,
     "Invalid constraint.", Scope::DataCommon},
    {"System.Data.InvalidExpressionException", "Data.DataException", false, empty_message, 0x80131920u,
     "Data Exception.", Scope::DataCommon},
    {"System.Data.MissingPrimaryKeyException", "Data.DataException", false, all, 0x80131925u,
     "Missing primary key.", Scope::DataCommon},
    {"System.Data.NoNullAllowedException", "Data.DataException", false, all, 0x80131926u,
     "Null not allowed.", Scope::DataCommon},
    {"System.Data.ReadOnlyException", "Data.DataException", false, all, 0x80131927u,
     "Column is marked read only.", Scope::DataCommon},
    {"System.Data.RowNotInTableException", "Data.DataException", false, all, 0x80131928u,
     "Row not found in table.", Scope::DataCommon},
    {"System.Data.SqlTypes.SqlAlreadyFilledException", "Data.SqlTypes.SqlTypeException", true, all, 0x80131931u,
     "SQL Type has already been loaded with data.", Scope::DataCommon,
     "Exception of type 'System.Data.SqlTypes.SqlAlreadyFilledException' was thrown."},
    {"System.Data.SqlTypes.SqlNotFilledException", "Data.SqlTypes.SqlTypeException", true, all, 0x80131931u,
     "SQL Type has not been loaded with data.", Scope::DataCommon,
     "Exception of type 'System.Data.SqlTypes.SqlNotFilledException' was thrown."},
    {"System.Data.SqlTypes.SqlNullValueException", "Data.SqlTypes.SqlTypeException", true, all, 0x80131931u,
     "Data is Null. This method or property cannot be called on Null values.", Scope::DataCommon,
     "Exception of type 'System.Data.SqlTypes.SqlNullValueException' was thrown."},
    {"System.Data.SqlTypes.SqlTruncateException", "Data.SqlTypes.SqlTypeException", true, all, 0x80131932u,
     "Numeric arithmetic causes truncation.", Scope::DataCommon,
     "Exception of type 'System.Data.SqlTypes.SqlTruncateException' was thrown."},
    {"System.Data.SqlTypes.SqlTypeException", "SystemException", false, all, 0x80131930u,
     "SqlType error.", Scope::DataCommon,
     "Exception of type 'System.Data.SqlTypes.SqlTypeException' was thrown."},
    {"System.Data.StrongTypingException", "Data.DataException", false, all, 0x8013192bu,
     "Data Exception.", Scope::DataCommon},
    {"System.Data.SyntaxErrorException", "Data.InvalidExpressionException", false, empty_message, 0x80131920u,
     "Data Exception.", Scope::DataCommon},
    {"System.Data.VersionNotFoundException", "Data.DataException", false, all, 0x80131929u,
     "Version not found.", Scope::DataCommon},
    {"System.DataMisalignedException", "SystemException", true, all, 0x80131541u,
     "A datatype misalignment was detected in a load or store instruction.", Scope::RuntimeInteropServices},
    {"System.Diagnostics.Tracing.EventSourceException", "Exception", false, all, 0x80131500u,
     "An error occurred when writing to a listener.", Scope::DiagnosticsTracing},
    {"System.Diagnostics.UnreachableException", "Exception", true, all, 0x80131500u,
     "The program executed an instruction that was thought to be unreachable."},
    {"System.DivideByZeroException", "ArithmeticException", false, all, 0x80020012u,
     "Attempted to divide by zero."},
    {"System.DllNotFoundException", "TypeLoadException", false, all, 0x80131524u,
     "Dll was not found.", Scope::RuntimeInteropServices},
    {"System.DuplicateWaitObjectException", "ArgumentException", false, empty_inner, 0x80131529u,
     "Duplicate objects in argument."},
    {"System.EntryPointNotFoundException", "TypeLoadException", false, all, 0x80131523u,
     "Entry point was not found."},
    {"System.Exception", "", false, all, 0x80131500u,
     "Exception of type 'System.Exception' was thrown."},
    {"System.ExecutionEngineException", "SystemException", true, all, 0x80131506u,
     "Internal error in the runtime."},
    {"System.FieldAccessException", "MemberAccessException", false, all, 0x80131507u,
     "Attempted to access a field that is not accessible by the caller."},
    {"System.FormatException", "SystemException", false, all, 0x80131537u,
     "One of the identified items was in an invalid format."},
    {"System.Formats.Asn1.AsnContentException", "Exception", false, all, 0x80131500u,
     "The ASN.1 value is invalid.", Scope::FormatsAsn1},
    {"System.Globalization.CultureNotFoundException", "ArgumentException", false, all, 0x80070057u,
     "Culture is not supported."},
    {"System.IO.DirectoryNotFoundException", "IO.IOException", false, all, 0x80070003u,
     "Attempted to access a path that is not on the disk."},
    {"System.IO.DriveNotFoundException", "IO.IOException", false, all, 0x80070003u,
     "Could not find the drive. The drive might not be ready or might not be mapped.", Scope::IOFileSystemDriveInfo},
    {"System.IO.EndOfStreamException", "IO.IOException", false, all, 0x80070026u,
     "Attempted to read past the end of the stream."},
    {"System.IO.FileLoadException", "IO.IOException", false, all, 0x80131621u,
     "Could not load the specified file.", Scope::Runtime, nullptr},
    {"System.IO.FileNotFoundException", "IO.IOException", false, all, 0x80070002u,
     "Unable to find the specified file.", Scope::Runtime, nullptr},
    {"System.IO.IOException", "SystemException", false, all, 0x80131620u,
     "I/O error occurred.", Scope::Runtime, "Exception of type 'System.IO.IOException' was thrown."},
    {"System.IO.InternalBufferOverflowException", "SystemException", false, all, 0x80131905u,
     "System error.", Scope::IOFileSystemWatcher,
     "Exception of type 'System.IO.InternalBufferOverflowException' was thrown."},
    {"System.IO.InvalidDataException", "SystemException", true, all, 0x80131501u,
     "Found invalid data while decoding."},
    {"System.IO.IsolatedStorage.IsolatedStorageException", "Exception", false, all, 0x80131450u,
     "An error occurred while accessing IsolatedStorage.", Scope::IOIsolatedStorage},
    {"System.IO.PathTooLongException", "IO.IOException", false, all, 0x800700ceu,
     "The specified file name or path is too long, or a component of the specified path is too long."},
    {"System.IndexOutOfRangeException", "SystemException", true, all, 0x80131508u,
     "Index was outside the bounds of the array."},
    {"System.InsufficientExecutionStackException", "SystemException", true, all, 0x80131578u,
     "Insufficient stack to continue executing the program safely. This can happen from having too many "
     "functions on the call stack or function on the stack using too much stack space."},
    {"System.InsufficientMemoryException", "OutOfMemoryException", true, all, 0x8013153du,
     "Insufficient memory to continue the execution of the program."},
    {"System.InvalidCastException", "SystemException", false, all, 0x80004002u,
     "Specified cast is not valid."},
    {"System.InvalidOperationException", "SystemException", false, all, 0x80131509u,
     "Operation is not valid due to the current state of the object."},
    {"System.InvalidProgramException", "SystemException", true, all, 0x8013153au,
     "Common Language Runtime detected an invalid program."},
    {"System.InvalidTimeZoneException", "Exception", false, all, 0x80131500u,
     "Exception of type 'System.InvalidTimeZoneException' was thrown."},
    {"System.MemberAccessException", "SystemException", false, all, 0x8013151au,
     "Cannot access member."},
    {"System.MethodAccessException", "MemberAccessException", false, all, 0x80131510u,
     "Attempt to access the method failed."},
    {"Microsoft.CSharp.RuntimeBinder.RuntimeBinderException", "Exception", false, all, 0x80131500u,
     "Exception of type 'Microsoft.CSharp.RuntimeBinder.RuntimeBinderException' was thrown.", Scope::CSharp},
    {"Microsoft.CSharp.RuntimeBinder.RuntimeBinderInternalCompilerException", "Exception", false, all, 0x80131500u,
     "Exception of type 'Microsoft.CSharp.RuntimeBinder.RuntimeBinderInternalCompilerException' was thrown.",
     Scope::CSharp},
    {"Microsoft.VisualBasic.FileIO.MalformedLineException", "Exception", false, all, 0x80131500u,
     "Exception of type 'Microsoft.VisualBasic.FileIO.MalformedLineException' was thrown.", Scope::VisualBasic},
    {"System.MissingFieldException", "MissingMemberException", false, all, 0x80131511u,
     "Attempted to access a non-existing field."},
    {"System.MissingMemberException", "MemberAccessException", false, all, 0x80131512u,
     "Attempted to access a missing member."},
    {"System.MissingMethodException", "MissingMemberException", false, all, 0x80131513u,
     "Attempted to access a missing method."},
    {"System.MulticastNotSupportedException", "SystemException", true, all, 0x80131514u,
     "Attempted to add multiple callbacks to a delegate that does not support multicast."},
    {"System.Net.CookieException", "FormatException", false, all, 0x80131537u,
     "One of the identified items was in an invalid format.", Scope::NetPrimitives},
    {"System.Net.Http.HttpIOException", "IO.IOException", false, none, 0x80131620u,
     nullptr, Scope::NetHttp},
    {"System.Net.Http.HttpProtocolException", "Net.Http.HttpIOException", true, none, 0x80131620u,
     nullptr, Scope::NetHttp},
    {"System.Net.Http.HttpRequestException", "Exception", false, empty_message, 0x80131500u,
     "Exception of type 'System.Net.Http.HttpRequestException' was thrown.", Scope::NetHttp},
    {"System.Net.HttpListenerException", "ComponentModel.Win32Exception", false, none, 0x80004005u,
     nullptr, Scope::HttpListener},
    {"System.Net.Mail.SmtpException", "Exception", false, all, 0x80131500u,
     "Syntax error, command unrecognized.", Scope::NetMail,
     "Exception of type 'System.Net.Mail.SmtpException' was thrown."},
    {"System.Net.Mail.SmtpFailedRecipientException", "Net.Mail.SmtpException", false, all, 0x80131500u,
     "Syntax error, command unrecognized.", Scope::NetMail,
     "Exception of type 'System.Net.Mail.SmtpFailedRecipientException' was thrown."},
    {"System.Net.Mail.SmtpFailedRecipientsException", "Net.Mail.SmtpFailedRecipientException", false, all, 0x80131500u,
     "Syntax error, command unrecognized.", Scope::NetMail,
     "Exception of type 'System.Net.Mail.SmtpFailedRecipientsException' was thrown."},
    {"System.Net.NetworkInformation.NetworkInformationException", "ComponentModel.Win32Exception", false, none,
     0x80004005u, nullptr, Scope::NetworkInformation},
    {"System.Net.NetworkInformation.PingException", "InvalidOperationException", false, message_inner, 0x80131509u,
     "Operation is not valid due to the current state of the object.", Scope::NetPing},
    {"System.Net.ProtocolViolationException", "InvalidOperationException", false, empty_message, 0x80131509u,
     "Operation is not valid due to the current state of the object.", Scope::NetRequests},
    {"System.Net.Sockets.SocketException", "ComponentModel.Win32Exception", false, none, 0x80004005u,
     nullptr, Scope::NetPrimitives},
    {"System.Net.WebException", "InvalidOperationException", false, empty_message, 0x80131509u,
     "Operation is not valid due to the current state of the object.", Scope::NetRequests},
    {"System.Net.WebSockets.WebSocketException", "ComponentModel.Win32Exception", true, none, 0x80004005u,
     nullptr, Scope::WebSockets},
    {"System.NotFiniteNumberException", "ArithmeticException", false, all, 0x80131528u,
     "Number encountered was not a finite quantity."},
    {"System.NotImplementedException", "SystemException", false, all, 0x80004001u,
     "The method or operation is not implemented."},
    {"System.NotSupportedException", "SystemException", false, all, 0x80131515u,
     "Specified method is not supported."},
    {"System.NullReferenceException", "SystemException", false, all, 0x80004003u,
     "Object reference not set to an instance of an object."},
    {"System.ObjectDisposedException", "InvalidOperationException", false, inner_only, 0x80131622u,
     "Cannot access a disposed object."},
    {"System.OperationCanceledException", "SystemException", false, all, 0x8013153bu,
     "The operation was canceled."},
    {"System.OutOfMemoryException", "SystemException", false, all, 0x8007000eu,
     "Insufficient memory to continue the execution of the program."},
    {"System.OverflowException", "ArithmeticException", false, all, 0x80131516u,
     "Arithmetic operation resulted in an overflow."},
    {"System.PlatformNotSupportedException", "NotSupportedException", false, all, 0x80131539u,
     "Operation is not supported on this platform."},
    {"System.RankException", "SystemException", false, all, 0x80131517u,
     "Attempted to operate on an array with the incorrect number of dimensions."},
    {"System.Reflection.AmbiguousMatchException", "SystemException", true, all, 0x8000211du,
     "Ambiguous match found."},
    {"System.Reflection.CustomAttributeFormatException", "FormatException", false, all, 0x80131605u,
     "Binary format of the specified custom attribute was invalid."},
    {"System.Reflection.InvalidFilterCriteriaException", "ApplicationException", false, all, 0x80131601u,
     "Specified filter criteria was invalid."},
    {"System.Reflection.Metadata.ImageFormatLimitationException", "Exception", false, all, 0x80131500u,
     "Exception of type 'System.Reflection.Metadata.ImageFormatLimitationException' was thrown.",
     Scope::ReflectionMetadata},
    {"System.Reflection.ReflectionTypeLoadException", "SystemException", true, none, 0x80131602u,
     nullptr},
    {"System.Reflection.TargetException", "ApplicationException", false, all, 0x80131603u,
     "Exception of type 'System.Reflection.TargetException' was thrown."},
    {"System.Reflection.TargetInvocationException", "ApplicationException", true, inner_only, 0x80131604u,
     "Exception has been thrown by the target of an invocation."},
    {"System.Reflection.TargetParameterCountException", "ApplicationException", true, all, 0x8002000eu,
     "Number of parameters specified does not match the expected number."},
    {"System.Resources.MissingManifestResourceException", "SystemException", false, all, 0x80131532u,
     "Unable to find manifest resource."},
    {"System.Resources.MissingSatelliteAssemblyException", "SystemException", false, all, 0x80131536u,
     "Resource lookup fell back to the ultimate fallback resources in a satellite assembly, but that "
     "satellite either was not found or could not be loaded. Please consider reinstalling or repairing "
     "the application."},
    {"System.Runtime.AmbiguousImplementationException", "Exception", true, all, 0x8013106au,
     "Ambiguous implementation found."},
    {"System.Runtime.CompilerServices.RuntimeWrappedException", "Exception", true, none, 0x8013153eu,
     nullptr},
    {"System.Runtime.CompilerServices.SwitchExpressionException", "InvalidOperationException", true, all, 0x80131509u,
     "Non-exhaustive switch expression failed to match its input."},
    {"System.Runtime.InteropServices.COMException",
     "Runtime.InteropServices.ExternalException", false, all, 0x80004005u,
     "Unexpected HRESULT has been returned from a call to a COM component.", Scope::RuntimeInteropServices},
    {"System.Runtime.InteropServices.ExternalException", "SystemException", false, all, 0x80004005u,
     "External component has thrown an exception."},
    {"System.Runtime.InteropServices.InvalidComObjectException", "SystemException", false, all, 0x80131527u,
     "Attempt has been made to use a COM object that does not have a backing class factory.",
     Scope::RuntimeInteropServices},
    {"System.Runtime.InteropServices.InvalidOleVariantTypeException", "SystemException", false, all, 0x80131531u,
     "Specified OLE variant was invalid.", Scope::RuntimeInteropServices},
    {"System.Runtime.InteropServices.MarshalDirectiveException", "SystemException", false, all, 0x80131535u,
     "Marshaling directives are invalid.", Scope::RuntimeInteropServices},
    {"System.Runtime.InteropServices.SEHException",
     "Runtime.InteropServices.ExternalException", false, all, 0x80004005u,
     "External component has thrown an exception.", Scope::RuntimeInteropServices},
    {"System.Runtime.InteropServices.SafeArrayRankMismatchException", "SystemException", false, all, 0x80131538u,
     "Specified array was not of the expected rank.", Scope::RuntimeInteropServices},
    {"System.Runtime.InteropServices.SafeArrayTypeMismatchException", "SystemException", false, all, 0x80131533u,
     "Specified array was not of the expected type.", Scope::RuntimeInteropServices},
    {"System.Runtime.Serialization.InvalidDataContractException", "Exception", false, all, 0x80131500u,
     "Exception of type 'System.Runtime.Serialization.InvalidDataContractException' was thrown.",
     Scope::RuntimeSerializationPrimitives},
    {"System.Runtime.Serialization.SerializationException", "SystemException", false, all, 0x8013150cu,
     "Serialization error."},
    {"System.Security.AccessControl.PrivilegeNotHeldException", "UnauthorizedAccessException", true, empty_only, 0x80070005u,
     "The process does not possess some privilege required for this operation.", Scope::AccessControl},
    {"System.Security.Authentication.AuthenticationException", "SystemException", false, all, 0x80131501u,
     "System error.", Scope::NetSecurity,
     "Exception of type 'System.Security.Authentication.AuthenticationException' was thrown."},
    {"System.Security.Authentication.InvalidCredentialException",
     "Security.Authentication.AuthenticationException", false, all, 0x80131501u,
     "System error.", Scope::NetSecurity,
     "Exception of type 'System.Security.Authentication.InvalidCredentialException' was thrown."},
    {"System.Security.Cryptography.AuthenticationTagMismatchException",
     "Security.Cryptography.CryptographicException", true, all, 0x80131501u,
     "The computed authentication tag did not match the input authentication tag.", Scope::SecurityCryptography},
    {"System.Security.Cryptography.CryptographicException", "SystemException", false, all, 0x80131501u,
     "Error occurred during a cryptographic operation."},
    {"System.Security.Cryptography.CryptographicUnexpectedOperationException",
     "Security.Cryptography.CryptographicException", false, all, 0x80131501u,
     "Error occurred during a cryptographic operation.", Scope::SecurityCryptography},
    {"System.Security.Cryptography.X509Certificates.Pkcs12LoadLimitExceededException",
     "Security.Cryptography.CryptographicException", true, none, 0x80131501u, nullptr, Scope::SecurityCryptography},
    {"System.Security.Principal.IdentityNotMappedException", "SystemException", true, all, 0x80131501u,
     "Some or all identity references could not be translated.", Scope::PrincipalWindows},
    {"System.Security.SecurityException", "SystemException", false, all, 0x8013150au,
     "Security error."},
    {"System.Security.VerificationException", "SystemException", false, all, 0x8013150du,
     "Operation could destabilize the runtime."},
    {"System.StackOverflowException", "SystemException", true, all, 0x800703e9u,
     "Operation caused a stack overflow."},
    {"System.SystemException", "Exception", false, all, 0x80131501u,
     "System error.", Scope::Runtime, "Exception of type 'System.SystemException' was thrown."},
    {"System.Text.DecoderFallbackException", "ArgumentException", true, all, 0x80070057u,
     "Value does not fall within the expected range."},
    {"System.Text.EncoderFallbackException", "ArgumentException", true, all, 0x80070057u,
     "Value does not fall within the expected range."},
    {"System.Text.Json.JsonException", "Exception", false, all, 0x80131500u,
     "Exception of type 'System.Text.Json.JsonException' was thrown.", Scope::TextJson},
    {"System.Text.RegularExpressions.RegexMatchTimeoutException", "TimeoutException", false, all, 0x80131505u,
     "The Regex engine has timed out while trying to match a pattern to an input string. This "
     "can occur for many reasons, including very large inputs or excessive backtracking caused "
     "by nested quantifiers, back-references and other factors.",
     Scope::TextRegularExpressions},
    {"System.Threading.AbandonedMutexException", "SystemException", false, all, 0x8013152du,
     "The wait completed due to an abandoned mutex.", Scope::Threading},
    {"System.Threading.BarrierPostPhaseException", "Exception", false, all, 0x80131500u,
     "The postPhaseAction failed with an exception.", Scope::Threading},
    {"System.Threading.Channels.ChannelClosedException", "InvalidOperationException", false, all, 0x80131509u,
     "The channel has been closed.", Scope::ThreadingChannels},
    {"System.Threading.LockRecursionException", "Exception", false, all, 0x80131500u,
     "Exception of type 'System.Threading.LockRecursionException' was thrown.", Scope::Threading},
    {"System.Threading.SemaphoreFullException", "SystemException", false, all, 0x80131501u,
     "Adding the specified count to the semaphore would cause it to exceed its maximum count.", Scope::Threading},
    {"System.Threading.SynchronizationLockException", "SystemException", false, all, 0x80131518u,
     "Object synchronization method was called from an unsynchronized block of code.", Scope::Threading},
    {"System.Threading.Tasks.TaskCanceledException", "OperationCanceledException", false, all, 0x8013153bu,
     "A task was canceled."},
    {"System.Threading.Tasks.TaskSchedulerException", "Exception", false, all, 0x80131500u,
     "An exception was thrown by a TaskScheduler."},
    {"System.Threading.ThreadInterruptedException", "SystemException", false, all, 0x80131519u,
     "Thread was interrupted from a waiting state.", Scope::ThreadingThread},
    {"System.Threading.ThreadStateException", "SystemException", false, all, 0x80131520u,
     "Thread was in an invalid state for the operation being executed.", Scope::ThreadingThread},
    {"System.Threading.WaitHandleCannotBeOpenedException", "ApplicationException", false, all, 0x8013152cu,
     "No handle of the given name exists.", Scope::Threading},
    {"System.TimeZoneNotFoundException", "Exception", false, all, 0x80131500u,
     "Exception of type 'System.TimeZoneNotFoundException' was thrown."},
    {"System.TimeoutException", "SystemException", false, all, 0x80131505u,
     "The operation has timed out."},
    {"System.Transactions.TransactionAbortedException", "Transactions.TransactionException", false, all, 0x80131501u,
     "The transaction has aborted.", Scope::TransactionsLocal},
    {"System.Transactions.TransactionException", "SystemException", false, all, 0x80131501u,
     "System error.", Scope::TransactionsLocal,
     "Exception of type 'System.Transactions.TransactionException' was thrown."},
    {"System.Transactions.TransactionInDoubtException", "Transactions.TransactionException", false, all, 0x80131501u,
     "The transaction is in doubt.", Scope::TransactionsLocal},
    {"System.Transactions.TransactionManagerCommunicationException",
     "Transactions.TransactionException", false, all, 0x80131501u,
     "Communication with the underlying transaction manager has failed.", Scope::TransactionsLocal},
    {"System.Transactions.TransactionPromotionException", "Transactions.TransactionException", false, all, 0x80131501u,
     "There was an error promoting the transaction to a distributed transaction.", Scope::TransactionsLocal},
    {"System.TypeAccessException", "TypeLoadException", false, all, 0x80131543u,
     "Attempt to access the type failed."},
    {"System.TypeInitializationException", "SystemException", true, none, 0x80131534u,
     nullptr},
    {"System.TypeLoadException", "SystemException", false, all, 0x80131522u,
     "Failure has occurred while loading a type."},
    {"System.TypeUnloadedException", "SystemException", false, all, 0x80131013u,
     "Type had been unloaded."},
    {"System.UnauthorizedAccessException", "SystemException", false, all, 0x80070005u,
     "Attempted to perform an unauthorized operation."},
    {"System.UriFormatException", "FormatException", false, all, 0x80131537u,
     "One of the identified items was in an invalid format."},
    {"System.Xml.Schema.XmlSchemaException", "SystemException", false, all, 0x80131941u,
     "A schema error occurred.", Scope::XmlReaderWriter},
    {"System.Xml.Schema.XmlSchemaInferenceException", "Xml.Schema.XmlSchemaException", false, all, 0x80131941u,
     "A schema error occurred.", Scope::XmlReaderWriter},
    {"System.Xml.Schema.XmlSchemaValidationException", "Xml.Schema.XmlSchemaException", false, all, 0x80131941u,
     "A schema error occurred.", Scope::XmlReaderWriter},
    {"System.Xml.XPath.XPathException", "SystemException", false, all, 0x80131943u,
     "", Scope::XmlXPath},
    {"System.Xml.XmlException", "SystemException", false, all, 0x80131940u,
     "An XML error has occurred.", Scope::XmlReaderWriter},
    {"System.Xml.Xsl.XsltCompileException", "Xml.Xsl.XsltException", false, all, 0x80131942u,
     "", Scope::XmlReaderWriter},
    {"System.Xml.Xsl.XsltException", "SystemException", false, all, 0x80131942u,
     "", Scope::XmlReaderWriter},
};

}  // namespace novaclr::vm::typed::exception_catalog

#endif
