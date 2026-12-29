#ifndef NOVACLR_METADATA_FIELD_DATA_H
#define NOVACLR_METADATA_FIELD_DATA_H

#include "metadata/tables.h"

#include <cstdint>
#include <vector>

namespace novaclr::metadata {

// Borrow one immutable image. The caller binds the helper and its element
// type. Return an independent copy of the checked static i32 initializer.
// Throws ParseError on bad metadata (3), unsupported layout (5) or limit (7).
std::vector<int32_t> read_i32_data(const PeView& pe, const Tables& tables, uint32_t field_token);

// CoreLib owns System.ValueType locally. The caller verifies the runtime
// image's provenance and binds CreateSpan<UInt32> before reading its field.
// A matching assembly identity is not proof of provenance.
std::vector<uint32_t> read_core_u32_data(const PeView& pe, const Tables& tables, uint32_t field_token);

// A readonly span of 64-bit elements. Require explicit eight-byte packing,
// proper RVA alignment and the full expected extent. Preserve PE byte order.
std::vector<uint8_t> read_core_u64_bytes(const PeView& pe, const Tables& tables,
                                        uint32_t field_token, uint32_t element_count);

// Source for a readonly byte span over CoreLib static storage. The caller
// supplies the element count and verifies the image's provenance. Reject
// truncated or oversized views instead of exposing adjacent initializer data.
std::vector<uint8_t> read_core_byte_data(const PeView& pe, const Tables& tables,
                                         uint32_t field_token, uint32_t byte_count);

// CoreLib CreateSpan<short> requires two-byte packing, alignment and an integral extent.
std::vector<uint16_t> read_core_u16_data(const PeView& pe, const Tables& tables, uint32_t field_token);

// The exact static storage extent, with no alignment padding appended.
std::vector<uint8_t> read_byte_data(const PeView& pe, const Tables& tables, uint32_t field_token);

}  // namespace novaclr::metadata

#endif
