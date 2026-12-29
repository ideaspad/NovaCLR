#ifndef NOVACLR_METADATA_NUMERIC_INTERFACES_H
#define NOVACLR_METADATA_NUMERIC_INTERFACES_H

#include <string_view>

namespace novaclr::metadata {

// Supported System.Numerics interfaces on scalar types. The caller also checks
// the System.Runtime assembly, closed arguments, and the MemberRef signature.
inline bool floating_interface(std::string_view name) {
    return name == "IFloatingPoint`1" || name == "IFloatingPointIeee754`1" ||
           name == "IFloatingPointConstants`1" || name == "IExponentialFunctions`1" ||
           name == "IHyperbolicFunctions`1" || name == "ILogarithmicFunctions`1" ||
           name == "IPowerFunctions`1" || name == "IRootFunctions`1" ||
           name == "ITrigonometricFunctions`1";
}

inline bool numeric_supports(std::string_view name, bool floating) {
    if (!floating) return !floating_interface(name);
    return name != "IBinaryInteger`1" && name != "IShiftOperators`3";
}

inline unsigned numeric_interface_arity(std::string_view name) {
    if (floating_interface(name)) return 1;
    if (name == "IBinaryInteger`1" || name == "IBinaryNumber`1" || name == "INumber`1" ||
        name == "INumberBase`1" || name == "ISignedNumber`1" || name == "IMinMaxValue`1" ||
        name == "IIncrementOperators`1" || name == "IDecrementOperators`1") return 1;
    if (name == "IAdditiveIdentity`2" || name == "IMultiplicativeIdentity`2" ||
        name == "IUnaryPlusOperators`2" || name == "IUnaryNegationOperators`2") return 2;
    if (name == "IAdditionOperators`3" || name == "ISubtractionOperators`3" ||
        name == "IMultiplyOperators`3" || name == "IDivisionOperators`3" ||
        name == "IModulusOperators`3" || name == "IBitwiseOperators`3" ||
        name == "IShiftOperators`3" || name == "IComparisonOperators`3" ||
        name == "IEqualityOperators`3") return 3;
    return 0;
}

inline bool parsing_interface(std::string_view name) {
    return name == "IParsable`1" || name == "ISpanParsable`1" || name == "IUtf8SpanParsable`1";
}

inline unsigned scalar_interface_arity(std::string_view name) {
    return parsing_interface(name) ? 1u : numeric_interface_arity(name);
}

inline bool numeric_comparison(std::string_view name) {
    return name == "IComparisonOperators`3" || name == "IEqualityOperators`3";
}

}  // namespace novaclr::metadata

#endif
