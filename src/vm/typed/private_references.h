#ifndef NOVACLR_VM_TYPED_PRIVATE_REFERENCES_H
#define NOVACLR_VM_TYPED_PRIVATE_REFERENCES_H

#include "metadata/tables.h"

#include <set>
#include <string>

namespace novaclr::vm::typed {

// The failed bind belongs to the requesting loader and the complete
// AssemblyRef identity. Neither a row number nor an image pointer is a key.
class PrivateReferences final {
public:
    void miss(const std::string& identity) {
        if (missing_.count(identity)) return;
        if (missing_.size() == 65536 || identity.size() > remaining_)
            throw metadata::ParseError{7, 0, "private reference cache limit"};
        missing_.insert(identity);
        remaining_ -= identity.size();
    }

    // Name, culture, key and flags are checked by the caller. A previously
    // missed request can still be satisfied by loading its exact version.
    bool accepts(const metadata::Tables& source, uint32_t row, const metadata::Tables& target,
                 const std::string& identity) const {
        for (uint32_t i = 0; i < 4; ++i) {
            const auto expected = source.get(35, row, i);
            const auto actual = target.get(32, 1, i + 1);
            if (actual != expected) return actual > expected && !missing_.count(identity);
        }
        return true;
    }

private:
    std::set<std::string> missing_;
    size_t remaining_ = 1024 * 1024;
};

}  // namespace novaclr::vm::typed

#endif
