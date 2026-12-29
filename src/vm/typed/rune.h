#ifndef NOVACLR_VM_TYPED_RUNE_H
#define NOVACLR_VM_TYPED_RUNE_H

#include "vm/typed/char_bind.h"

#include <vector>

namespace novaclr::vm::typed {

class Bytes;
class Chars;
class StringPool;
struct TextSlice {
    Kind kind;
    uint32_t owner;
    uint32_t index;
    uint32_t count;
};
struct TextResult {
    uint32_t value;
    uint32_t consumed = 0;
    uint32_t written = 0;
};

TextResult text_codec(uint32_t id, TextSlice source, TextSlice target, bool replace, bool final_block,
                      Bytes& bytes, Chars& chars, const StringPool& strings);

inline constexpr std::string_view unicode_range_identity =
    "System.Text.Encodings.Web, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
enum class UnicodeRangeOp : uint32_t { Construct = 0x300, Create, First, Length, Block };
struct UnicodeBlock {
    std::string_view getter;
    uint32_t first;
    uint32_t length;
};
const UnicodeBlock& unicode_block(uint32_t id);

// Concrete base dispatch is restricted to a direct call on a sealed local
// subclass. The ordinary Encoding projection retains its descriptor receiver.
bool concrete_encoding(const Module& module, uint32_t token);
uint32_t encoding_member_base(const Module& module, uint32_t method);

constexpr uint32_t encoding_base = 0x100;
uint32_t shared_utf8_encoding();
uint32_t encode_string_bytes(uint32_t encoding, std::u16string_view value, Bytes& bytes);
std::u16string_view encoding_web_name(uint32_t encoding);
uint32_t stream_writer_encoding();
std::vector<uint8_t> stream_preamble(uint32_t encoding);
void stream_detect(uint32_t& encoding, bool detect, std::vector<uint8_t>& bytes);
size_t stream_pending(uint32_t encoding, const std::vector<uint8_t>& bytes);
uint32_t writer_encoding(uint32_t& serial, bool null_writer);
// Binary protocols use the same Encoding descriptors and fallback policies,
// without introducing an implicit BOM at each write.
std::vector<uint8_t> encode_io_text(uint32_t encoding, std::u16string_view units);
std::u16string decode_io_text(uint32_t encoding, const std::vector<uint8_t>& bytes, bool final);
uint32_t shared_utf16_encoding();
uint32_t xml_decode_text(Bytes& bytes, uint32_t source, uint32_t offset, uint32_t count, StringPool& strings);
uint32_t xml_encode_text(Bytes& bytes, std::u16string_view input, uint32_t encoding, bool preamble);
std::u16string_view xml_encoding_name(uint32_t encoding);
enum class FallbackOp : uint32_t {
    NewException = 0x180, NewReplacement, SharedException, SharedReplacement,
    FromEncoding, DefaultString, MaxChars
};
enum class CodecStreamOp : uint32_t {
    ConstructBuffer = 0x190, CreateBuffer, Fallback, Next, Previous, Remaining, Reset,
    NewEncoder, NewDecoder, Policy, SetPolicy, Buffer, Count, Transcode, Convert
};
enum class CodecFormat { Utf8, Little16, Big16, Ascii, Latin1, Little32, Big32, Unsupported };
struct CodecScalar {
    uint32_t scalar = 0, consumed = 0;
    bool malformed = false;
};
uint32_t codec_encode(CodecFormat format, uint32_t scalar, uint8_t (&output)[4]);
CodecScalar codec_scalar(CodecFormat format, const uint8_t* input, uint32_t length, bool flush);
uint8_t encoding_latin_byte(char16_t unit);
CodecFormat codec_format(uint32_t descriptor);
enum class EncodingFallback { Exception, Replacement, BestFit, Unicode };
EncodingFallback encoding_fallback(uint32_t descriptor, bool encoder);
// A strict fallback keeps its input-relative offset and either one/two
// UTF-16 units or the first malformed byte sequence until the call site
// can construct the managed exception.
struct CodecFault {
    bool encode;
    uint32_t index, count;
    uint32_t invalid[4];
};
TextResult encoding_call(const Call& call, uint32_t receiver, const TextSlice* args,
                         Bytes& bytes, Chars& chars, StringPool& strings, uint32_t& serial);

bool bind_rune(const BindingRequest& request, Call& result);
bool bind_constrained_rune(const Module& module, uint32_t token, uint32_t constraint,
                           Call& result);

struct RuneResult {
    uint32_t bits = 0;   // scalar, Boolean or Int32 result
    std::u16string string;
};

// Throws CharError on managed failures, before writing any destination.
RuneResult rune_call(uint32_t id, uint32_t receiver, uint32_t x);

struct RuneConversion {
    uint32_t result; // OperationStatus
    uint32_t scalar;
    uint32_t count;  // input units consumed
};

// For UTF-8, present the first (or last) at most four bytes in original order.
// The managed Rune decoders have no native binding.
RuneConversion codec_decode_utf8(const uint8_t (&bytes)[4], uint32_t length, bool from_end);

// Shared text codec scratch buffer. A short destination is unchanged.
// Rune.EncodeToUtf8 and TryEncodeToUtf8 run their own CoreLib IL.
uint32_t codec_encode_utf8(uint32_t scalar, uint8_t (&bytes)[4], uint32_t capacity);

}  // namespace novaclr::vm::typed
#endif
