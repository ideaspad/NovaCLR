#ifndef NOVACLR_VM_MANAGED_CALLS_H
#define NOVACLR_VM_MANAGED_CALLS_H

#include "ir/program.h"
#include "metadata/tables.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::metadata { class AssemblyCatalog; }

namespace novaclr::vm {
class ManagedCalls;

// Constructed only after exact application binding and whole-graph checks.
// The registered images must outlive this program and every borrowed plan.
class WideBridge {
public:
    WideBridge(WideBridge&&) noexcept = default;
    WideBridge& operator=(WideBridge&&) = delete;
    const ir::Program& program() const noexcept { return program_; }
    const ir::StaticLayout* static_layout() const noexcept {
        return has_static_layout_ ? &static_layout_ : nullptr;
    }
    const ir::ByRefLayout* byref_layout() const noexcept {
        return has_byref_layout_ ? &byref_layout_ : nullptr;
    }
private:
    friend class ManagedCalls;
    explicit WideBridge(ir::Program graph) : program_(std::move(graph)) {}
    WideBridge(ir::Program graph, ir::StaticLayout layout)
        : program_(std::move(graph)), static_layout_(std::move(layout)), has_static_layout_(true) {}
    WideBridge(ir::Program graph, ir::StaticLayout static_layout, ir::ByRefLayout byref_layout)
        : program_(std::move(graph)), static_layout_(std::move(static_layout)),
          byref_layout_(std::move(byref_layout)), has_static_layout_(true), has_byref_layout_(true) {}
    ir::Program program_;
    ir::StaticLayout static_layout_;
    ir::ByRefLayout byref_layout_;
    bool has_static_layout_ = false;
    bool has_byref_layout_ = false;
};

namespace typed { class PrivateReferences; }
namespace typed { class LinkedEncodingUtf32; }
namespace typed { class PropertyInvocation; class ParameterInvocation; }
namespace typed { class LinkedVectorIO; class LinkedRecord; class LinkedStopwatch; class LinkedRandom; class LinkedEnvironment; }
namespace typed { class LinkedRuntimeInfo; }
namespace typed { struct LinkedTupleRead; }
namespace typed { struct LinkedDelegateIteration; struct LinkedWeakReference; }
namespace typed { struct LinkedSemaphoreSlim; }
namespace typed { class LinkedListCursor; }
namespace typed { struct PairCollection; struct DictionaryCursor; struct DictionaryLookup; }
namespace typed { struct SetSlot; class LinkedStringSlice; class LinkedPath; }
namespace typed { class LinkedValueArray; class LinkedArrayFill; }
namespace typed { class LinkedThreadPool; class LinkedValueAwaiter; class LinkedNullable; class LinkedKeyValuePair; }
namespace typed { class LinkedArrayEmpty; class MethodInvocation; class LinkedBuilderAppend; class LinkedInterpolation; class LinkedGraph; class LinkedSequence; class LinkedListAdd; class LinkedListSpan; class LinkedListItem; class LinkedTypeTest; class LinkedManifest; class LinkedTypeQuery; struct Function; struct Instruction; struct Module; struct Call; class LinkedTimeDefault; class LinkedStack; class LinkedEncoding; class LinkedDateFormat; class LinkedCancellation; class LinkedUri; struct LinkedUriSite; class LinkedConvertHex; struct DictionaryMutation; class LinkedCrypto; class LinkedArraySegment; struct LinkedHashSet; class LinkedQueue; class LinkedStringEdit; class LinkedStringWriter; }
namespace typed { class LinkedSpanTransfer; struct SpanTransferRequest; }
namespace typed { class LinkedBinaryPrimitives; struct BinaryPrimitiveRequest; }
namespace typed { class LinkedDecimalCalc; }
namespace typed { class LinkedStringReader; }
namespace typed { class LinkedJsonWriter; }
namespace typed { struct LinkedLinkedList; struct LinkedLinkedListSite; }
namespace typed { class LinkedTimeFormat; }
namespace typed { class FieldInvocation; }
namespace typed { class LinkedStringOps; }
namespace typed { class LinkedVersion; }
namespace typed { class LinkedBinaryIO; }
namespace typed { class LinkedLazy; struct Type; }
namespace typed { struct LinkedPriorityQueue; struct LinkedPriorityQueueSite; }
namespace typed { class LinkedOs; }
namespace typed { class LinkedBitArray; }
namespace typed { class LinkedHashCode; }
namespace typed { class LinkedDtoFormat; }
namespace typed { class LinkedShaHash; }
namespace typed { class LinkedSortedList; }
namespace typed { class LinkedConvertBase64; }
namespace typed { class LinkedEncodingWide; }
namespace typed { class LinkedTimeSpanText; }
namespace typed { class LinkedHmacHash; }
namespace typed { class LinkedMemoryOps; struct MemoryOpsRequest; }
namespace typed { struct LinkedLinqSetOps; }
namespace typed { class LinkedCtorInvoke; }
namespace typed { class LinkedBigInteger; }
namespace typed { class LinkedInterlocked; }
namespace typed { class LinkedStringCasing; }
namespace typed { class LinkedEnumParse; }
namespace typed { class LinkedStringFormat; }
namespace typed { class LinkedMathHelpers; }
namespace typed { class LinkedLinqExtra; }
namespace typed { struct LinkedSortedSetSite; }
namespace typed { struct LinkedSortedSetGraph; }
namespace typed { class LinkedSortedSet; }
namespace typed { class LinkedBufferedStream; }
namespace typed { class LinkedStreamText; }
namespace typed { class LinkedLock; }

// A typed call site can retain a verified graph, but cannot construct one or
// substitute another MemberRef with the same arity or MethodDef row number.
class ManagedBody final {
public:
    const ir::Program& program() const { return program_; }
    bool matches(const ManagedCalls* owner, const metadata::Image& source, uint32_t member) const {
        return owner == owner_ && &source == source_ && member == member_ && scope_.empty();
    }

    bool matches_order(const ManagedCalls* owner, const metadata::Image& source, uint32_t member,
                       const typed::Function& caller, uint32_t constraint) const;

private:
    friend class ManagedCalls;
    ManagedBody(const ManagedCalls* owner, const metadata::Image& source, uint32_t member, ir::Program graph);
    const ManagedCalls* owner_;
    const metadata::Image* source_;
    uint32_t member_;
    ir::Program program_;
    std::vector<uint64_t> scope_; // constrained caller, TypeSpec and both sets of closed arguments
};

// An immutable set of explicitly loaded images, owned by one registry. The
// catalog is lazy. No execution state or failed bindings survive a new load.
class ManagedCalls {
public:
    explicit ManagedCalls(const std::vector<const metadata::Image*>& images);
    ~ManagedCalls();

    bool contains_image(const metadata::Image& image) const noexcept {
        for (const auto* registered : images_)
            if (registered == &image) return true;
        return false;
    }
    bool covers(const std::vector<const metadata::Image*>& images) const { return images_ == images; }
    ir::Program compile(const metadata::Image& image, const metadata::Method& entry);
    WideBridge compile_wide_bridge(const metadata::Image& image, const metadata::Method& entry,
                                   ir::Optimization optimization = ir::Optimization::None);
    // In a larger scope both images must be explicitly named. Each graph
    // still has one dependency and never probes the other loaded images.
    WideBridge compile_wide_bridge(const metadata::Image& image, const metadata::Method& entry,
                                   const metadata::Image& dependency,
                                   ir::Optimization optimization = ir::Optimization::None);
    WideBridge compile_wide_group(const metadata::Image& image, const metadata::Method& entry,
                                  const std::vector<const metadata::Image*>& dependencies,
                                  ir::Optimization optimization = ir::Optimization::None);
    WideBridge compile_wide_chain(const metadata::Image& image, const metadata::Method& entry,
                                  const std::vector<const metadata::Image*>& dependencies,
                                  ir::Optimization optimization = ir::Optimization::None);

    // Each root must reach every named dependency. I4 and wide edges
    // may share an intermediate MethodDef, with a single verified frame.
    WideBridge compile_integer_graph(const metadata::Image& image, const metadata::Method& entry,
                                     const std::vector<const metadata::Image*>& dependencies,
                                     ir::Optimization optimization = ir::Optimization::None);
    // Opt-in floating-point graph permitting Single (R4) and Double (R8) edges and locals.
    WideBridge compile_float_graph(const metadata::Image& image, const metadata::Method& entry,
                                   const std::vector<const metadata::Image*>& dependencies,
                                   ir::Optimization optimization = ir::Optimization::None);
    // Opt-in cross-assembly static field & type/module .cctor graph.
    WideBridge compile_static_graph(const metadata::Image& image, const metadata::Method& entry,
                                    const std::vector<const metadata::Image*>& dependencies,
                                    ir::Optimization optimization = ir::Optimization::None);
    // Opt-in cross-assembly managed reference (byref) graph.
    WideBridge compile_byref_graph(const metadata::Image& image, const metadata::Method& entry,
                                   const std::vector<const metadata::Image*>& dependencies,
                                   ir::Optimization optimization = ir::Optimization::None);

    // An explicit private load has a closed set of application images.
    // Host registrations retain the ordinary unresolved-call fallback.
    void append_framework(std::vector<const metadata::Image*>& scope) const;
    void restrict_to_private_scope(const metadata::Method* vector_entry = nullptr,
                                   const ManagedCalls* registry = nullptr,
                                   std::shared_ptr<typed::PrivateReferences> references = {});
    bool private_array_entry(const metadata::Method& candidate) const;
    void check_private_token(const typed::Module& caller, uint32_t token) const;
    void check_private_locals(const typed::Module& caller, const metadata::Method& method) const;
    size_t bind_value_array(const typed::Module& source, uint32_t member, const typed::Call& call);
    const typed::LinkedValueArray* value_array(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedNullable* bind_nullable(const typed::Module& caller, uint32_t token,
                                               const typed::Function& scope, uint32_t constraint = 0);
    const typed::LinkedNullable* nullable(const metadata::Image& caller, uint32_t token,
                                          const typed::Function& scope, uint32_t constraint = 0) const;
    const typed::LinkedKeyValuePair* bind_kvp(const typed::Module& caller, uint32_t token,
                                              const typed::Function& scope);
    const typed::LinkedKeyValuePair* kvp(const metadata::Image& caller, uint32_t token,
                                         const typed::Function& scope) const;
    const typed::LinkedArraySegment* bind_array_segment(const typed::Module& caller, uint32_t token,
                                                        const typed::Function& scope, uint32_t constraint = 0);
    const typed::LinkedArraySegment* array_segment(const metadata::Image& caller, uint32_t token,
                                                   const typed::Function& scope, uint32_t constraint = 0) const;
    const typed::LinkedLazy* bind_lazy(const typed::Module& caller, uint32_t token);
    const typed::LinkedLazy* lazy(const metadata::Image& caller, uint32_t token) const;
    const typed::LinkedLazy* bind_lazy_tostring(const typed::Module& caller, typed::Type lazy_type,
                                                uint32_t object_tostring_member = 0);
    const typed::LinkedLazy* lazy_tostring(const metadata::Image& caller, uint32_t payload_token) const;
    const typed::LinkedHashCode* bind_hash_code(const typed::Module& caller, uint32_t token,
                                                const typed::Function& scope, uint32_t constraint = 0);
    const typed::LinkedHashCode* hash_code(const metadata::Image& caller, uint32_t token,
                                           const typed::Function& scope, uint32_t constraint = 0) const;
    bool has_sorted_set_collections() const noexcept;
    const typed::LinkedSortedSetSite* bind_sorted_set(const typed::Module& source, uint32_t token,
                                                      uint32_t constraint = 0);
    const typed::LinkedSortedSetSite* sorted_set_site(const metadata::Image& source, uint32_t token,
                                                      uint32_t constraint = 0) const;
    const typed::LinkedSortedSetGraph* sorted_set_graph(uint8_t element) const;
    const typed::LinkedValueAwaiter* bind_value_awaiter(const typed::Module& source, uint32_t token,
                                                        const typed::Call& call);
    const typed::LinkedValueAwaiter* value_awaiter(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedArrayEmpty* bind_array_empty(const typed::Module& caller, uint32_t token,
                                                   const typed::Function* scope);
    const typed::LinkedArrayEmpty* array_empty(const metadata::Image& caller, uint32_t token,
                                              const typed::Function* scope = nullptr) const;
    const typed::MethodInvocation* bind_invocation(const typed::Module& caller, uint32_t token);
    const typed::MethodInvocation* invocation(const metadata::Image& caller, uint32_t token) const;

    // A dynamic request can only name an image explicitly admitted to
    // this registry. No probes, implicit loads or process-wide aliases.
    const metadata::Image* loaded_assembly(const metadata::Image& source, std::string_view simple,
                                           std::string_view display);
    // An unversioned request selects the exact culture slot. An empty
    // culture denotes the neutral definition, never the first satellite.
    const metadata::Image* loaded_assembly(const metadata::Image& source, std::string_view simple,
                                           std::string_view display, std::string_view culture);

    // An observed frame may belong to a transitive dependency. This lookup
    // never loads an image or creates a metadata view for an unexecuted target.
    const typed::Module* diagnostic_module(const metadata::Image& image) const noexcept;

    // VM-owned objects resolve their class in the explicitly registered
    // CoreLib. A returned TypeDef is scoped to that module, never the caller.
    const typed::Module& core_definition(std::string_view name, uint32_t& definition);

    // Resolve a public application class through the same catalog as calls.
    // The definition token belongs to the returned module, never the caller.
    const typed::Module* instance_class(const typed::Module& caller, uint32_t token,
                                        uint32_t& definition);
    // Only static fields have an execution path which prepares and runs
    // the defining image's module initializer before its type guard.
    const typed::Module* static_field_class(const typed::Module& caller, uint32_t token,
                                            uint32_t& definition);
    // Resolve a public or publicly-nested application static-field owner.
    const typed::Module* static_field_owner(const typed::Module& caller, uint32_t token,
                                            uint32_t& definition);
    uint32_t static_module_initializer(const metadata::Image& image) const;
    // Array signatures need the final definition, without importing a
    // forwarded instance layout or authorizing fields on that layout.
    const typed::Module* array_class(const typed::Module& caller, uint32_t token,
                                     uint32_t& definition);
    const typed::PropertyInvocation* bind_property(const typed::Module& caller, uint32_t token);
    const typed::PropertyInvocation* property_site(const metadata::Image& caller, uint32_t token) const;
    const typed::ParameterInvocation* bind_parameter(const typed::Module& caller, uint32_t token);
    const typed::ParameterInvocation* parameter_site(const metadata::Image& caller, uint32_t token) const;
    const typed::FieldInvocation* bind_field(const typed::Module& caller, uint32_t token);
    const typed::FieldInvocation* field_site(const metadata::Image& caller, uint32_t token) const;
    const typed::FieldInvocation* bind_field_member(const typed::Module& caller, uint32_t token);
    const typed::FieldInvocation* field_member_site(const metadata::Image& caller, uint32_t token) const;
    // Abstract declarations have no Function frame. Their projected key
    // and receiver type still identify the verified per-plan override table.
    void register_property_slot(const metadata::Image& caller, const metadata::Method& declaration,
                                uint32_t method, uint32_t owner);
    std::pair<uint32_t, uint32_t> property_slot(const metadata::Image& caller,
                                                const metadata::Method& declaration) const;

    // The receiver, an inherited parent and the final declaration can all
    // belong to different images in the same registered closure.
    const typed::Module* static_interface(const typed::Module& caller, uint32_t token, uint32_t& definition,
                                           const metadata::AssemblyCatalog*& catalog, bool numeric = true);

    // A one-based TypeDef ordinal within this immutable registered closure,
    // plus its checked display name. The ordinal never crosses a plan boundary.
    std::pair<uint32_t, std::string> registered_struct(const typed::Module& source, uint32_t reference);
    uint32_t registered_definition(uint32_t ordinal) const;
    const typed::Module* registered_owner(uint32_t ordinal) const;
    // The default is a CoreLib-only assertion for boxed primitives. Metadata
    // services also request the declaring module for a checked TypeDef.
    uint32_t framework_type(const metadata::Image& source, uint32_t token, const metadata::Image& core) const;
    uint32_t framework_type(const metadata::Image& source, uint32_t token, const metadata::Image& core,
                            uint32_t* reflection_module) const;

    // Empty only when the existing binder may try an unmigrated operation.
    // Identity violations and verification failures propagate to the caller.
    std::shared_ptr<const ManagedBody> bind(const metadata::Image& source, const metadata::PeView& pe,
                                            const metadata::Tables& tables, uint32_t token);

    const typed::LinkedBuilderAppend* bind_builder_append(const typed::Module& source, uint32_t token);
    const typed::LinkedBuilderAppend* bind_builder_cursor(const typed::Module& source, uint32_t token,
                                                         const typed::Call& call);
    const typed::LinkedBuilderAppend* bind_char_view(const typed::Module& source, uint32_t token,
                                                    const typed::Call& call);
    const typed::LinkedBuilderAppend* bind_builder_override(const typed::Module& source, uint32_t token);
    const typed::LinkedBuilderAppend* builder_append(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedStringWriter* bind_string_writer(const typed::Module& source, uint32_t token);
    const typed::LinkedStringWriter* string_writer(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedStringWriter* string_writer_dispose() const;
    const typed::LinkedStringWriter* string_writer_to_string() const;
    size_t bind_list_cursor(const typed::Module& source, const typed::Function& caller,
                            const typed::Call& call, uint32_t constraint);
    const typed::LinkedListCursor* list_cursor(const metadata::Image& source, const typed::Call& call,
                                              uint32_t constraint) const;
    const typed::LinkedListSpan* bind_list_span(const typed::Module& source, uint32_t token);
    const typed::DictionaryLookup* bind_dictionary_lookup(const typed::Module& source);
    const typed::DictionaryLookup* dictionary_lookup() const;
    const typed::DictionaryMutation* bind_dictionary_mutation(const typed::Module& source);
    const typed::DictionaryMutation* dictionary_mutation() const;
    const typed::LinkedPriorityQueueSite* bind_priority_queue(const typed::Module& source, uint32_t token,
                                                              const typed::Function& caller);
    const typed::LinkedPriorityQueueSite* priority_queue_site(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedPriorityQueue* priority_queue_graph() const;
    const typed::LinkedSemaphoreSlim* bind_semaphore_slim(const typed::Module& source, uint32_t token,
                                                          const typed::Call& call);
    const typed::LinkedSemaphoreSlim* semaphore_slim() const;
    const typed::DictionaryCursor* bind_dictionary_cursor(const typed::Module& source,
                                                         const typed::Call& call);
    const typed::DictionaryCursor* dictionary_cursor(const typed::Call& call) const;
    const typed::PairCollection* bind_pair_collection(const typed::Module& source, uint32_t token);
    const typed::PairCollection* pair_collection(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedLinkedListSite* bind_linked_list(const typed::Module& source, uint32_t token,
                                                        uint32_t constraint = 0);
    const typed::LinkedLinkedListSite* linked_list(const metadata::Image& source, uint32_t token,
                                                   uint32_t constraint = 0) const;
    const typed::SetSlot* bind_set_slot(const typed::Module& source, uint32_t token);
    const typed::SetSlot* set_slot(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedListAdd* bind_list_collection_add(const typed::Module& source, uint32_t token);
    const typed::LinkedHashSet* bind_hash_set(const typed::Module& source, bool required = false);
    const typed::LinkedHashSet* hash_set() const;
    const typed::LinkedListSpan* list_span(const metadata::Image& source, uint32_t token) const;
    std::shared_ptr<const ManagedBody> bind_order(const typed::Module& source, uint32_t member,
                                                  uint32_t constraint, const typed::Function& caller);
    size_t bind_timespan_text(const typed::Module& source, uint32_t token,
                              const typed::Call& call, uint32_t constraint = 0);
    const typed::LinkedTimeSpanText* timespan_text(const metadata::Image& source, uint32_t token,
                                                   uint32_t constraint = 0) const;
    const typed::LinkedTimeSpanText* bind_boxed_timespan_text(const typed::Module& source,
                                                              uint32_t token, uint8_t slot);
    const typed::LinkedTimeSpanText* boxed_timespan_text(const metadata::Image& source, uint32_t token) const;
    size_t bind_interpolation(const typed::Module& source, uint32_t token, const typed::Call& call,
                              uint32_t constraint = 0);
    size_t bind_scoped_interpolation(const typed::Module& source, uint32_t token,
                                     const typed::Function& caller, typed::Call& result);
    const typed::LinkedInterpolation* interpolation(const metadata::Image& source, uint32_t member,
                                                   uint32_t constraint = 0, uint32_t specialization = 0) const;
    size_t bind_date_format(const typed::Module& source, uint32_t token, const typed::Call& call,
                            uint32_t constraint = 0);
    const typed::LinkedDateFormat* date_format(const metadata::Image& source, uint32_t member,
                                               uint32_t constraint = 0) const;
    std::shared_ptr<const typed::LinkedGraph> bind_typed_order(const typed::Module& source,
        const typed::Function& caller, const typed::Instruction& instruction);
    bool bind_environment_service(const typed::Module& source, uint32_t member, typed::Call& call);
    bool matches_environment_service(const metadata::Image& source, uint32_t member, const typed::Call& call) const;
    bool bind_runtime_service(const typed::Module& source, uint32_t member, typed::Call& call);
    bool matches_runtime_service(const metadata::Image& source, uint32_t member, const typed::Call& call) const;
    const typed::LinkedTimeDefault* time_default(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedTimeDefault* range_comparer(const metadata::Image& core, uint32_t member, uint8_t tag) const;
    std::shared_ptr<const typed::LinkedGraph> bind_time_comparer(const typed::Module& source,
        const typed::Instruction& ins, const typed::LinkedTimeDefault*& getter);
    std::shared_ptr<const typed::LinkedGraph> bind_time_override(const typed::Module& source,
        const typed::Function& caller, const typed::Instruction& instruction);
    bool bind_span_data(const typed::Module& source, uint32_t token, typed::Call& call);
    const typed::LinkedLinqExtra* bind_linq_extra(const typed::Module& source, uint32_t token,
                                                  const typed::Call& call);
    const typed::LinkedLinqExtra* linq_extra(const metadata::Image& source, uint32_t token) const;
    std::shared_ptr<const typed::LinkedSequence> bind_sequence(const typed::Module& source, uint32_t token);
    const typed::LinkedLinqSetOps* bind_linq_setops(const typed::Module& source, bool required);
    const typed::LinkedLinqSetOps* linq_setops() const;
    std::shared_ptr<const typed::LinkedGraph> bind_instance(const typed::Module& source, uint32_t token,
                                                           const typed::Function& caller,
                                                           const typed::LinkedListAdd** add = nullptr,
                                                           const typed::LinkedListItem** item_plan = nullptr);
    // The handle and definition are canonical tokens in this caller's scope.
    struct ReflectedGeneric {
        uint32_t handle, definition;
        bool framework, value_type;
        std::vector<uint32_t> arguments;
        uint32_t metadata_owner;  // Resolved TypeDef in the declaring module.
        uint32_t module = 0;      // Registered image number for application TypeRefs.
        uint32_t direct = 0;      // A caller TypeSpec, when one is available for member lookup.
        uint32_t element = 0;     // A reflected array has no generic definition of its own.
        uint32_t rank = 0;        // Zero denotes SZARRAY when element is present.
    };
    // A verified imported base can be closed without a TypeSpec for that
    // base in the entry assembly. Reuse its registered definition and args.
    uint32_t reflected_member_owner(const metadata::Image& caller, const typed::Module& module,
                                    uint32_t owner, const std::vector<uint32_t>& arguments);
    const metadata::Image* reflected_image(uint32_t module) const;
    uint32_t reflected_declaration(const metadata::Image& caller, const metadata::Image& declaring,
                                   uint32_t token, bool bind_reference = false);
    uint32_t bind_reflected_generic(const typed::Module& source, uint32_t token, uint32_t caller = 0);
    const ReflectedGeneric* reflected_generic(const metadata::Image& source, uint32_t token) const;

    const typed::LinkedVectorIO* bind_vector_io(const typed::Module& source, uint32_t member);
    const typed::LinkedVectorIO* vector_io(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedBinaryPrimitives* bind_binary_primitive(const typed::Module& source, uint32_t member);
    const typed::LinkedBinaryPrimitives* binary_primitive(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedRecord* bind_record(const typed::Module& source, uint32_t member);
    const typed::LinkedRecord* record(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedStreamText* bind_stream_text(const typed::Module& source, uint32_t member);
    const typed::LinkedStreamText* stream_text(const metadata::Image& source, uint32_t member) const;
    bool bind_stream_text_dispose(const typed::Module& source, uint32_t member, size_t& charged_bytes);
    const typed::LinkedStreamText* stream_text_dispose(const metadata::Image& source, uint32_t member,
                                                       bool writer) const;
    const typed::LinkedRuntimeInfo* bind_runtime_info(const typed::Module& source, uint32_t member,
                                                      uint32_t constraint = 0);
    const typed::LinkedRuntimeInfo* runtime_info(const metadata::Image& source, uint32_t member,
                                                 uint32_t constraint = 0) const;
    size_t bind_delegate_iteration(const typed::Module& source, uint32_t token, const typed::Call& call);
    const typed::LinkedDelegateIteration* delegate_iteration(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedStopwatch* bind_stopwatch(const typed::Module& source, uint32_t member);
    const typed::LinkedStopwatch* stopwatch(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedStopwatch* bind_stopwatch_field(const typed::Module& source, uint32_t member);
    const typed::LinkedStopwatch* stopwatch_field(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedRandom* bind_random(const typed::Module& source, uint32_t member);
    const typed::LinkedRandom* random_call(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedEnvironment* bind_environment_readonly(const typed::Module& source, uint32_t member);
    const typed::LinkedEnvironment* environment_readonly(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedVersion* bind_version(const typed::Module& source, uint32_t member);
    const typed::LinkedVersion* bind_version_override(const typed::Module& source, uint32_t member);
    const typed::LinkedVersion* version(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedBinaryIO* bind_binary_io(const typed::Module& source, uint32_t member);
    const typed::LinkedBinaryIO* binary_io(const metadata::Image& source, uint32_t member) const;
    bool bind_binary_io_dispose(const typed::Module& source, uint32_t member, size_t& charged_bytes);
    const typed::LinkedBinaryIO* binary_io_dispose(const metadata::Image& source, uint32_t member,
                                                   bool writer) const;
    const typed::LinkedOs* bind_os(const typed::Module& source, uint32_t member);
    const typed::LinkedOs* os(const metadata::Image& source, uint32_t member) const;
    size_t bind_dto_format(const typed::Module& source, uint32_t token, const typed::Call& call,
                           uint32_t constraint = 0);
    const typed::LinkedDtoFormat* dto_format(const metadata::Image& source, uint32_t token,
                                             uint32_t constraint = 0) const;
    size_t bind_tuple_read(const typed::Module& source, uint32_t member, const typed::Call& call);
    const typed::LinkedTupleRead* tuple_read(const metadata::Image& source, uint32_t member) const;
    size_t bind_weak_ref(const typed::Module& source, uint32_t member, const typed::Call& call);
    const typed::LinkedWeakReference* weak_ref(const metadata::Image& source, uint32_t member) const;
    size_t bind_time_format(const typed::Module& source, uint32_t token, const typed::Call& call,
                            uint32_t constraint = 0);
    const typed::LinkedTimeFormat* time_format(const metadata::Image& source, uint32_t token,
                                               uint32_t constraint = 0) const;
    const typed::LinkedTimeFormat* bind_boxed_time_format(const typed::Module& source, uint32_t token,
                                                          uint8_t slot);
    const typed::LinkedTimeFormat* boxed_time_format(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedSpanTransfer* bind_span_transfer(const typed::Module& source,
                                                        const typed::SpanTransferRequest& request,
                                                        const typed::Function& caller);
    const typed::LinkedSpanTransfer* span_transfer(const metadata::Image& source, uint32_t member,
                                                  uint32_t element) const;
    const typed::LinkedMemoryOps* bind_memory_ops(const typed::Module& source,
                                                  const typed::MemoryOpsRequest& request,
                                                  const typed::Function& caller);
    const typed::LinkedMemoryOps* memory_ops(const metadata::Image& source, uint32_t member,
                                             uint32_t key) const;
    const typed::LinkedTypeQuery* bind_type_query(const typed::Module& source, uint32_t member, bool instance);
    const typed::LinkedTypeQuery* type_query(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedCtorInvoke* bind_ctor_invoke(const typed::Module& source, uint32_t member, bool instance);
    const typed::LinkedCtorInvoke* ctor_invoke(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedStringSlice* bind_string_slice(const typed::Module& source, uint32_t member);
    const typed::LinkedStringSlice* string_slice(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedStringCasing* bind_string_casing(const typed::Module& source, uint32_t member);
    const typed::LinkedStringCasing* string_casing(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedBitArray* bind_bit_array(const typed::Module& source, uint32_t member);
    const typed::LinkedBitArray* bit_array(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedConvertBase64* bind_convert_base64(const typed::Module& source, uint32_t member,
                                                          const typed::Call& call);
    const typed::LinkedConvertBase64* convert_base64(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedMathHelpers* bind_math_helpers(const typed::Module& source, uint32_t member);
    const typed::LinkedMathHelpers* math_helpers(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedThreadPool* bind_thread_pool(const typed::Module& source, uint32_t member);
    const typed::LinkedThreadPool* thread_pool(const metadata::Image& source, uint32_t member) const;
    bool has_interlocked_platform() const;
    bool is_interlocked_candidate(const typed::Module& source, uint32_t token) const;
    const typed::LinkedInterlocked* bind_interlocked(const typed::Module& source, uint32_t token,
                                                     const typed::Call& call);
    const typed::LinkedInterlocked* interlocked(const metadata::Image& source, uint32_t token,
                                                const typed::Call& call) const;
    const typed::LinkedLock* bind_lock(const typed::Module& source, uint32_t member);
    const typed::LinkedLock* linked_lock(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedPath* bind_path(const typed::Module& source, uint32_t member);
    const typed::LinkedPath* path(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedEncoding* bind_encoding(const typed::Module& source, uint32_t member);
    const typed::LinkedEncoding* encoding(const metadata::Image& source, uint32_t member) const;
    bool has_cancellation_platform() const noexcept;
    const typed::LinkedCancellation* bind_cancellation(const typed::Module& source, uint32_t member,
                                                       const typed::Call& call, uint32_t constraint = 0);
    const typed::LinkedCancellation* cancellation(const metadata::Image& source, uint32_t member,
                                                  uint32_t constraint = 0) const;
    const typed::LinkedCancellation* bind_cancellation_dispose(const typed::Module& source, uint32_t member,
                                                               const typed::Call& call);
    const typed::LinkedCancellation* cancellation_dispose(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedUriSite* bind_uri(const typed::Module& source, uint32_t member);
    const typed::LinkedUriSite* uri_site(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedUriSite* bind_uri_override(const typed::Module& source, uint32_t member, uint8_t kind);
    const typed::LinkedUriSite* uri_override(const metadata::Image& source, uint32_t member, uint8_t kind) const;
    const typed::LinkedUri* uri_graph() const;
    const typed::LinkedConvertHex* bind_convert_hex(const typed::Module& source, uint32_t member,
                                                    const typed::Call& call);
    const typed::LinkedConvertHex* convert_hex(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedCrypto* bind_crypto(const typed::Module& source, uint32_t member);
    const typed::LinkedCrypto* crypto(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedStringEdit* bind_string_edit(const typed::Module& source, uint32_t member);
    const typed::LinkedStringEdit* string_edit(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedStringOps* bind_string_ops(const typed::Module& source, uint32_t member);
    const typed::LinkedStringOps* string_ops(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedShaHash* bind_sha_hash(const typed::Module& source, uint32_t member);
    const typed::LinkedShaHash* sha_hash(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedHmacHash* bind_hmac_hash(const typed::Module& source, uint32_t member);
    const typed::LinkedHmacHash* hmac_hash(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedBigInteger* bind_big_integer(const typed::Module& source, uint32_t member,
                                                    uint32_t constraint = 0);
    const typed::LinkedBigInteger* big_integer(const metadata::Image& source, uint32_t member,
                                               uint32_t constraint = 0) const;
    const typed::LinkedEnumParse* bind_enum_parse(const typed::Module& source, uint32_t member);
    const typed::LinkedEnumParse* enum_parse(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedStringFormat* bind_string_format(const typed::Module& source, uint32_t member);
    const typed::LinkedStringFormat* string_format(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedManifest* bind_manifest(const typed::Module& source, uint32_t member);
    const typed::LinkedManifest* manifest(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedJsonWriter* bind_json_writer(const typed::Module& source, uint32_t member);
    const typed::LinkedJsonWriter* json_writer(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedEncodingWide* bind_encoding_wide(const typed::Module& source, uint32_t member);
    const typed::LinkedEncodingWide* encoding_wide(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedTypeTest* bind_type_test(const typed::Module& source, uint32_t member);
    const typed::LinkedTypeTest* type_test(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedDecimalCalc* bind_decimal_calc(const typed::Module& source, uint32_t member);
    const typed::LinkedDecimalCalc* decimal_calc(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedListItem* bind_array_search(const typed::Module& source, uint32_t token);
    const typed::LinkedListItem* list_item(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedArrayFill* bind_array_fill(const typed::Module& source, uint32_t token);
    const typed::LinkedArrayFill* array_fill(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedBufferedStream* bind_buffered_stream(const typed::Module& source, uint32_t token);
    const typed::LinkedBufferedStream* buffered_stream(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedBufferedStream* buffered_stream_op(uint32_t kind) const;
    const typed::LinkedBufferedStream* ensure_buffered_stream_graph(const typed::Module& source);
    const typed::LinkedListAdd* list_add(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedStringReader* bind_string_reader(const typed::Module& source, uint32_t token);
    const typed::LinkedStringReader* string_reader(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedStringReader* string_reader_dispose() const;
    const typed::LinkedStack* bind_stack(const typed::Module& source, uint32_t member);
    const typed::LinkedStack* stack_call(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedQueue* bind_queue(const typed::Module& source, uint32_t token);
    const typed::LinkedQueue* queue(const metadata::Image& source, uint32_t member) const;
    const typed::LinkedSortedList* bind_sorted_list(const typed::Module& source, uint32_t token);
    const typed::LinkedSortedList* sorted_list(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedSortedList* bind_sorted_list_view(const typed::Module& source, uint32_t token);
    const typed::LinkedSortedList* sorted_list_view(const metadata::Image& source, uint32_t token) const;
    const typed::LinkedEncodingUtf32* bind_encoding_utf32(const typed::Module& source, uint32_t member);
    const typed::LinkedEncodingUtf32* encoding_utf32(const metadata::Image& source, uint32_t member) const;
    std::shared_ptr<const typed::LinkedGraph> bind_conversion(const typed::Module& source,
        const typed::Function& caller, const typed::Instruction& instruction);
    std::shared_ptr<const typed::LinkedGraph> bind_typed(const metadata::Image& source,
        const metadata::PeView& pe, const metadata::Tables& tables, uint32_t token,
        const typed::Function* caller = nullptr);

private:
    WideBridge compile_wide_graph(const metadata::Image& image, const metadata::Method& entry,
                                  const std::vector<const metadata::Image*>& dependencies,
                                  ir::Optimization optimization, ir::IntegerScope scope);
    bool list_cursor_images(uint32_t constraint) const;
    size_t link_interpolation(const typed::Module& source, uint32_t token, uint32_t member,
                              const typed::Call& call, uint32_t constraint, uint32_t specialization);
    std::pair<const typed::Module*, uint32_t> reflection_target(
        const typed::Module& caller, uint32_t token, const metadata::MemberIdentity& ref);
    ir::Program select(const metadata::Image& source, uint32_t token, const metadata::MemberIdentity& ref);
    enum class ClassUse { Instance, Array, StaticField, StaticOwner };
    const typed::Module* application_class(const typed::Module& caller, uint32_t token,
                                           uint32_t& definition, ClassUse use);
    struct Index;
    std::vector<const metadata::Image*> images_;
    std::unique_ptr<Index> index_;
};

}  // namespace novaclr::vm

#endif
