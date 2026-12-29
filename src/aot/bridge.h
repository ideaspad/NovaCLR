#ifndef NOVACLR_AOT_BRIDGE_H
#define NOVACLR_AOT_BRIDGE_H

#include "interp/execute.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace novaclr::vm { class WideBridge; }

namespace novaclr::aot {

constexpr uint32_t scalar_ir_version = 2;

// A generated entry takes precisely the interpreter's frame and returns a
// status. The value travels through Frame::value. No managed references.
struct Method {
    uint32_t token;
    std::string type;
    std::string name;
    std::string signature;
    uint32_t parameter_count;
    uint32_t register_count;
    std::vector<ir::Instruction> code;
    interp::Entry entry;
    // Instruction.target on a Switch indexes this ordered set of tables.
    // Keep every destination, including repeated ones, for the binding check.
    std::vector<std::vector<uint32_t>> switches = {};
};

struct Package {
    std::array<uint8_t, 32> sha256;
    std::string target;
    uint32_t pointer_bits;
    uint32_t abi_version;
    uint32_t ir_version;
    uint32_t root_map_version;
    uint32_t return_version;
    std::vector<Method> methods;
    // Declares the generator's frame.call convention, not final link proof.
    // Legacy artifacts require explicit, verified final dependencies for DHE.
    bool stable_calls = false;
};

// Defined by the generated translation unit. Only trusted, statically
// linked code is accepted. This is not a package deserializer.
const Package& generated();
const char* target_name() noexcept;
bool compatible(const Package& package, const metadata::Image& image) noexcept;
// IR v2 carries only the argument and register counts. The immutable input
// and verified layout must independently establish the scalar root/return ABI.
bool supports_frame(const ir::Function& function) noexcept;
bool matches(const Method& method, const ir::Function& function) noexcept;
// For TASK-012 only. Independently verify assembly identity, method keys
// and all resolved call targets before allowing a token remap.
bool same_shape(const Method& method, const ir::Function& function) noexcept;

// If non-null, Options::user for generated code must point to this base.
struct Trace {
    void (*on_aot)(Trace*, uint32_t baseline_token) noexcept = nullptr;
};

enum class Reason { Compiled, InterpreterRequested, Missing, Incompatible, Ambiguous };

struct Slot {
    interp::Entry entry;
    Reason reason;
};

// Resolve once at startup. The verified program and its image are borrowed
// and immutable for the entire run. No re-selection on a failed return.
class Plan : public Trace {
public:
    Plan(const metadata::Image& image, const ir::Program& program, const Package& package,
         const std::vector<uint32_t>& interpret = {});
    // Opt in to the root and an explicit subset of its wide helpers' I4
    // callees. Tokens identify entire methods. Invalid edges throw ir::Error
    // before execution. An absent or stale package still selects interpretation.
    static Plan wide_callbacks(const metadata::Image& image, const ir::Program& program,
                               const Package& package, const std::vector<uint32_t>& tokens);
    const std::vector<Slot>& slots() const noexcept { return slots_; }
    interp::Options options() noexcept;

private:
    const ir::Program* program_;
    std::vector<Slot> slots_;
};

// The caller package alone is never valid for a linked graph. A separate
// manifest binds the dependency and each root's ordered target MethodDefs.
// The version is independent of the unchanged single-image IR protocol.
constexpr uint32_t wide_bridge_version = 1;
struct WidePackage {
    Package caller;
    std::array<uint8_t, 32> dependency;
    uint32_t version;
    std::vector<std::vector<uint32_t>> bindings;
};

const WidePackage& generated_wide();

// Borrows the immutable bridge and both images. Only the root may enter
// generated code. Observer callbacks receive this object's Trace base.
class WidePlan : public Trace {
public:
    WidePlan(const vm::WideBridge& bridge, const WidePackage& package, bool interpret = false);
    WidePlan(vm::WideBridge&&, const WidePackage&, bool = false) = delete;
    const Slot& root() const noexcept { return root_; }
    [[nodiscard]] interp::Result execute(const int32_t* args, uint32_t count,
                                          interp::Options options = {}) noexcept;
private:
    const ir::Program* program_;
    Slot root_{nullptr, Reason::Incompatible};
};

// A helper body has a null Method::entry. Its calls keep the source
// module's operands, never transient graph indices. Local calls use
// MethodDefs. A chain also records each MemberRef's binding per root.
constexpr uint32_t wide_helper_version = 1;
// Emitted beside the function. Swapping two descriptor references cannot
// authorize code for a different MethodDef with the same return width.
struct WideCode {
    uint32_t token;
    interp::WideEntry invoke;
};

struct WideMethod {
    Method body;
    uint32_t stack_capacity;
    uint32_t high_words;
    std::vector<uint8_t> signature;  // Return slot, then each parameter.
    const WideCode* entry;
};

struct MixedWidePackage {
    WidePackage bridge;
    uint32_t version;
    std::vector<WideMethod> helpers;
};

const MixedWidePackage& generated_mixed();

// Independent direct dependencies may have identical MethodDef tokens,
// signatures and verified bodies. Bind the generated descriptor itself to
// its owning image in addition to the root's ordered target manifest.
constexpr uint32_t wide_group_version = 1;
struct WideGroupCode {
    std::array<uint8_t, 32> image;
    WideCode method;
};

struct WideTarget {
    uint32_t dependency;
    uint32_t token;
};

struct WideGroupHelper {
    uint32_t dependency;
    const WideGroupCode* code;
    WideMethod method;
};

struct WideGroupPackage {
    Package caller;
    uint32_t version;
    std::vector<std::array<uint8_t, 32>> dependencies;
    std::vector<std::vector<WideTarget>> bindings;
    std::vector<WideGroupHelper> helpers;
};

const WideGroupPackage& generated_group();

// The source frame and PC are local to a verified root graph. The
// MemberRef belongs to that frame, the MethodDef to a different image.
constexpr uint32_t wide_chain_version = 2;
struct WideEdge {
    uint32_t source;
    uint32_t pc;
    uint32_t member;
    WideTarget target;
};

struct WideChainPackage {
    WideGroupPackage group;
    std::vector<std::vector<WideEdge>> edges;
};

const WideChainPackage& generated_chain();

// This protocol includes the root in each edge row. An I4-only
// signature is valid for a generated dependency, with no high result.
constexpr uint32_t integer_graph_version = 3;
struct IntegerGraphPackage {
    WideGroupPackage group;
    std::vector<std::vector<WideEdge>> edges;
};

const IntegerGraphPackage& generated_integer_graph();

// Opt-in floating-point graph protocol extending integer graphs with Single
// (R4) and Double (R8) helpers, locals and IEEE-754 operations.
constexpr uint32_t float_graph_version = 4;
struct FloatGraphPackage {
    WideGroupPackage group;
    std::vector<std::vector<WideEdge>> edges;
};

const FloatGraphPackage& generated_float_graph();

// Opt-in cross-assembly static field & type/module .cctor graph protocol.
// Owner slot equals dependencies.size() for the caller (root) image.
constexpr uint32_t static_graph_version = 5;
struct StaticFieldEdge {
    uint32_t source;
    uint32_t pc;
    uint32_t member;
    uint32_t owner;
    uint32_t declaring_type;
    uint32_t field_token;
    uint8_t element_type;
    bool write;
    bool init_only;
};

struct StaticInitEdge {
    uint32_t function;
    uint32_t initializer;
    uint32_t module_initializer;
    bool before_field_init;
};

struct StaticTypeEdge {
    uint32_t owner;
    uint32_t type_token;
    uint32_t cctor_function;
    uint32_t module_cctor_type;
    bool before_field_init;
    uint32_t word_count;
};

struct StaticGraphPackage {
    WideGroupPackage group;
    std::vector<std::vector<WideEdge>> edges;
    std::vector<std::vector<StaticFieldEdge>> fields;
    std::vector<std::vector<StaticInitEdge>> inits;
    std::vector<std::vector<StaticTypeEdge>> types;
};

const StaticGraphPackage& generated_static_graph();

// Opt-in cross-assembly managed reference (byref) graph protocol extending
// StaticGraph with checked ref/in/out parameters, ldloca/ldarga/ldsflda and
// ldind/stind operations.
constexpr uint32_t byref_graph_version = 6;
struct ByRefParamTag {
    uint8_t element_type;
    bool byref;
    bool read_only;
    bool out_param;
};

struct ByRefGraphPackage {
    StaticGraphPackage statics;
    std::vector<std::vector<ByRefParamTag>> helper_params;
    std::vector<std::vector<std::vector<ByRefParamTag>>> function_params;
};

const ByRefGraphPackage& generated_byref_graph();

// Borrows the same immutable graph and images as WidePlan. Root tokens and
// helper tokens belong to different images, even if the numbers coincide.
class MixedWidePlan : public Trace {
public:
    MixedWidePlan(const vm::WideBridge& bridge, const MixedWidePackage& package, bool interpret_root = false,
                  const std::vector<uint32_t>& interpret_helpers = {});
    MixedWidePlan(vm::WideBridge&&, const MixedWidePackage&, bool = false,
                  const std::vector<uint32_t>& = {}) = delete;
    MixedWidePlan(const vm::WideBridge& bridge, const WideGroupPackage& package, bool interpret_root = false,
                  const std::vector<const metadata::Method*>& interpret_helpers = {});
    MixedWidePlan(vm::WideBridge&&, const WideGroupPackage&, bool = false,
                  const std::vector<const metadata::Method*>& = {}) = delete;
    MixedWidePlan(const vm::WideBridge& bridge, const WideChainPackage& package, bool interpret_root = false,
                  const std::vector<const metadata::Method*>& interpret_helpers = {});
    MixedWidePlan(vm::WideBridge&&, const WideChainPackage&, bool = false,
                  const std::vector<const metadata::Method*>& = {}) = delete;
    MixedWidePlan(const vm::WideBridge& bridge, const IntegerGraphPackage& package, bool interpret_root = false,
                  const std::vector<const metadata::Method*>& interpret_helpers = {});
    MixedWidePlan(vm::WideBridge&&, const IntegerGraphPackage&, bool = false,
                  const std::vector<const metadata::Method*>& = {}) = delete;
    MixedWidePlan(const vm::WideBridge& bridge, const FloatGraphPackage& package, bool interpret_root = false,
                  const std::vector<const metadata::Method*>& interpret_helpers = {});
    MixedWidePlan(vm::WideBridge&&, const FloatGraphPackage&, bool = false,
                  const std::vector<const metadata::Method*>& = {}) = delete;
    MixedWidePlan(const vm::WideBridge& bridge, const StaticGraphPackage& package, bool interpret_root = false,
                  const std::vector<const metadata::Method*>& interpret_helpers = {});
    MixedWidePlan(vm::WideBridge&&, const StaticGraphPackage&, bool = false,
                  const std::vector<const metadata::Method*>& = {}) = delete;
    MixedWidePlan(const vm::WideBridge& bridge, const ByRefGraphPackage& package, bool interpret_root = false,
                  const std::vector<const metadata::Method*>& interpret_helpers = {});
    MixedWidePlan(vm::WideBridge&&, const ByRefGraphPackage&, bool = false,
                  const std::vector<const metadata::Method*>& = {}) = delete;
    const Slot& root() const noexcept { return root_; }
    Reason helper_reason(size_t index) const { return reasons_.at(index); }
    // Invoked only by the generated helper itself, never by dispatch.
    void (*on_helper_aot)(MixedWidePlan*, uint32_t token) noexcept = nullptr;
    [[nodiscard]] interp::Result execute(const int32_t* args, uint32_t count,
                                          interp::Options options = {}) noexcept;
    [[nodiscard]] interp::Result execute(const int32_t* args, uint32_t count,
                                          interp::StaticStore& store,
                                          interp::Options options = {}) noexcept;
private:
    friend class MixedWideTable;
    MixedWidePlan(const vm::WideBridge& bridge, const WideGroupPackage& package, ir::IntegerScope scope,
                  const std::vector<std::vector<WideEdge>>* edges,
                  bool interpret_root, const std::vector<const metadata::Method*>& interpret_helpers,
                  const StaticGraphPackage* static_package = nullptr,
                  const ByRefGraphPackage* byref_package = nullptr);
    const ir::Program* program_;
    const ir::StaticLayout* static_layout_ = nullptr;
    const ir::ByRefLayout* byref_layout_ = nullptr;
    Slot root_{nullptr, Reason::Incompatible};
    std::vector<interp::WideEntry> helpers_;
    std::vector<Reason> reasons_;
};

struct WideCounts {
    uint64_t generated_roots = 0;
    uint64_t generated_helpers = 0;
    uint64_t interpreted_roots = 0;
    uint64_t interpreted_helpers = 0;
};

struct WideRun {
    interp::Result result;
    WideCounts counts;
};

// One owner per dispatch table. The registered plans borrow immutable
// graphs and images. Lookup is by exact load and MethodDef, never by RID
// alone. An invocation cannot select a package or supply a callback.
class MixedWideTable {
public:
    explicit MixedWideTable(std::vector<MixedWidePlan> plans);
    [[nodiscard]] WideRun execute(const metadata::Image& caller, const metadata::Method& method,
                                   const metadata::Image& dependency, const int32_t* args, uint32_t count,
                                   uint64_t budget = interp::Options{}.budget,
                                   uint32_t max_depth = interp::depth_limit) noexcept;
    [[nodiscard]] WideRun execute(const metadata::Image& caller, const metadata::Method& method,
                                   const std::vector<const metadata::Image*>& dependencies,
                                   const int32_t* args, uint32_t count, uint64_t budget = interp::Options{}.budget,
                                   uint32_t max_depth = interp::depth_limit) noexcept;
    void reset_static() noexcept { static_store_.reset(); }

private:
    struct Route : MixedWidePlan {
        explicit Route(MixedWidePlan&& plan);
        std::vector<const metadata::Image*> dependencies;
        WideCounts counts;
    };
    WideRun dispatch(const metadata::Image& caller, const metadata::Method& method,
                     const metadata::Image* const* dependencies, size_t size,
                     const int32_t* args, uint32_t count, uint64_t budget, uint32_t max_depth) noexcept;
    std::vector<Route> routes_;
    interp::StaticStore static_store_;
};

}  // namespace novaclr::aot

#endif
