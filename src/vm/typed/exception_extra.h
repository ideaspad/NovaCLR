#ifndef NOVACLR_VM_TYPED_EXCEPTION_EXTRA_H
#define NOVACLR_VM_TYPED_EXCEPTION_EXTRA_H

#include <cstdint>
#include <string>
#include <string_view>

namespace novaclr::metadata { struct Image; }

namespace novaclr::vm::typed {
class StringPool;
struct Module;
struct Call;

// Handles refer to the execution-local string and byte array pools.
struct MissingMemberFields {
    uint32_t class_name = 0;
    uint32_t member_name = 0;
    uint32_t signature = 0;
};

enum class MissingFieldId : uint32_t { ClassName, MemberName, Signature };
bool bind_missing_field(const Module& module, uint32_t token, Call& result);
struct Function;
uint32_t serialization_count(std::string_view name) noexcept;
uint32_t framework_exception_identity(std::string_view name);
std::string_view framework_exception_qualified(uint32_t identity) noexcept;
std::u16string exception_title(std::string_view name, std::u16string_view message, bool image);

// A hidden frame has no display text unless it is the last frame.
std::u16string exception_frame_name(const metadata::Image& image, const Function& function, bool last);

// Zero is reserved for the ordinary framework constructor.
enum class ExceptionOp : uint32_t {
    Name = 1, NameMessage, MessageName, MessageNameCause, Actual, ObjectName,
    ObjectMessage, Aggregate, TypeInit, ParamName, ActualValue, GetObjectName,
    GetTypeName, Flatten, DisposedObject, DisposedType,
    Capture, DispatchThrow, StaticThrow, SourceException, SetRemote, SetCurrent, StackTrace,
    EventCtor, EventObject, IsTerminating, FileName, FusionLog, GetHelp, GetSource, SetHelp, SetSource,
    Cast, Floating, Number, BadImage, Missing, Warning, HelpUrl, HelpTopic, EnumArgument,
    AggregateMany, InnerList, ListCount, ListItem, Wrapped, WrappedObject, Switch, SwitchCause,
    ToString, GetType, Message, Base, TargetSite, MethodName, Data, DataRead, DataWrite,
    DataAdd, DataClear, DataRemove, DataCount, DataContains, Canceled, TokenRead, TokenCtor,
    TokenNone, TokenState, TokenThrow, TokenEqual, TokenUnequal, TokenEquals, MethodEqual, MethodUnequal,
    Deserialize, Serialize, Formatter, Info, InfoCount, InfoText, InfoI32, InfoI64, InfoDouble, Handle, ContractRaise,
    SerializeState, SetUnhandled, RaiseUnhandled,
    TokenRequested, SourceCtor, SourceLink, SourceToken, SourceState, SourceReset, SourceCancel, SourceDispose,
    TraceCtor, TraceGet, TraceAdd, TraceClear, TraceWrite, ContractTrigger,
    TraceWritePartial, TraceWriteIf, TraceWritePartialIf, TraceFlush, TraceClose,
    TraceObject, TraceObjectPartial, TraceObjectIf, TraceObjectPartialIf,
    TraceCount, TraceContains, TraceIndexOf, TraceRemove, TraceRemoveAt,
    TraceGetAutoFlush, TraceSetAutoFlush, TraceGetGlobalLock, TraceSetGlobalLock,
    TraceGetLevel, TraceSetLevel, TraceGetSize, TraceSetSize, TraceIndent, TraceUnindent,
    TaskCanceledCtor, CanceledTask, TaskSchedulerCause, FromCanceled,
    Cause, DataCause, NetworkCause, ExternalCode, NeverResume,
    XmlLocation, XmlLine, XmlPosition, XmlUri,
    NativeMessage, NativeCode, WebSocketCode, MalformedLine, LongCode, Privilege, HttpIo, HttpProtocol, HttpRequestCode,
    ListenerGetName, ListenerSetName, ListenerGetLevel, ListenerSetLevel, ListenerGetSize, ListenerSetSize,
    ListenerGetNeedIndent, ListenerSetNeedIndent, ListenerThreadSafe, TraceByName, TraceByIndex, TraceRemoveName, TraceCtorCustom,
    DecoderBytes, UnknownBytes, FallbackIndex, EncoderDefault,
    SmtpCtor, RecipientCtor, SmtpStatus, SetSmtpStatus, WebCtor, WebStatus, WebResponse,
    SocketText, SocketKind, SocketKindNative,
    SecurityCtor, SecurityType, SecurityState, SecurityDenied, SecurityOnly, SecurityDemand,
    SecurityGranted, SecurityRefused, SecurityUrl, SecurityAssembly, SecurityMethod,
    CultureParam, CultureCause, CultureName, CultureId, MutexCtor, MutexIndex, MutexHandle,
    RegexCtor, RegexInput, RegexPattern, RegexTimeout, SchemaSource, SchemaObject,
    LicenseCtor, LicensedType, NativeSystem, CryptoCode, Pkcs12Limit,
    CryptoFormat, ValidationCtor, ValidationAttribute, ValidationValue, JsonPath,
    DbTransient, DbState, DbCommand, LoadTypesCtor, LoaderExceptions, LoadedTypes,
    XsltCompile, ConcurrencyCtor, ConcurrencyRow, ConcurrencyCount, CopyRows,
    InfoType, InfoSetType, InfoName, InfoAssembly, InfoNamed, InfoAssemblyNamed, InfoSetName, InfoSetAssembly,
    AddBool, AddChar, AddI8, AddU8, AddI16, AddU16, AddI32, AddU32, AddI64, AddU64, AddSingle, AddDouble,
    AddDecimal, AddDate, AddObject, AddTypedObject, InfoBool, InfoChar, InfoI8, InfoU8, InfoI16, InfoU16,
    InfoU32, InfoU64, InfoSingle, InfoDecimal, InfoDate, InfoValue,
    InfoConvert, InfoConvertCode,
    InfoEnumerate, InfoMoveNext, InfoReset, InfoCurrentName, InfoCurrentType, InfoCurrentValue,
    ListenerGetOptions, ListenerSetOptions,
    ListenerWrite, ListenerLine, ListenerFlush, ListenerClose, ListenerDispose, ListenerIndent, ListenerFail,
    ListenerData, ListenerEvent, ListenerTransfer, TraceFail, TraceAssert,
    DebugFormattedLine,
    EncoderHigh, EncoderLow, EncoderPair,
};

inline bool direct_listener(uint32_t id) noexcept {
    return id >= static_cast<uint32_t>(ExceptionOp::ListenerWrite) &&
           id <= static_cast<uint32_t>(ExceptionOp::TraceAssert);
}

bool db_exception_defaults(const metadata::Image& image, uint32_t type);

uint32_t culture_error_message(StringPool& pool, uint32_t message, uint32_t parameter,
                               uint32_t invalid, bool numeric);

const char16_t* smtp_error_message(uint32_t status) noexcept;
const char16_t* websocket_error_message(uint32_t code) noexcept;
uint32_t native_error_message(StringPool& pool, uint32_t code);
uint32_t pkcs12_limit_message(StringPool& pool, uint32_t name);
uint32_t xslt_compile_message(StringPool& pool, uint32_t uri, uint32_t line, uint32_t position);

const char16_t* exception_newline() noexcept;
uint32_t remote_exception_text(StringPool& pool, std::u16string_view prefix);
uint32_t missing_member_text(StringPool& pool, std::string_view reason, uint32_t owner, uint32_t member);
uint32_t exception_text(StringPool& pool, const char* reason, uint32_t message,
                        uint32_t name, uint32_t suffix = 0);
uint32_t integer_text(StringPool& pool, uint32_t bits);

}  // namespace novaclr::vm::typed
#endif
