// Execution-local, one-based handles. Values may alias a codec or buffer,
// but no invocation-local state can be stored in an image field.
    struct FallbackCursor {
        uint32_t text = 0;
        bool best_fit = false;
        char16_t mapped = 0;
        int32_t index = -1;
        int32_t remaining = -1;

        void reset() { index = remaining = -1; }
    };

    using ConversionStatus = bcl::net10::encoding::Status;
    using ConversionResult = bcl::net10::encoding::Conversion;
    using CodecFallback = bcl::net10::encoding::Fallback;
    using CodecOrder = bcl::net10::encoding::ByteOrder;

    struct CodecStream {
        CodecFormat format;
        Value policy;
        uint32_t cursor = 0;
        std::array<uint8_t, 4> carry{};
        uint32_t buffered_bytes = 0;
        uint32_t high_unit = 0;
        bool pending = false;
        bcl::net10::encoding::Encoder encoder;
        bcl::net10::encoding::Decoder decoder;
        bcl::net10::encoding::Utf16Encoder encoder16;
        bcl::net10::encoding::Utf16Decoder decoder16;

        static CodecOrder order(CodecFormat format) {
            return format == CodecFormat::Little16 ? CodecOrder::Little : CodecOrder::Big;
        }
        static CodecFallback mode(Value policy) {
            return policy.index ? CodecFallback::Replace : CodecFallback::Strict;
        }
        CodecStream(CodecFormat kind, Value fallback)
            : format(kind), policy(fallback), encoder(mode(fallback)), decoder(mode(fallback)),
              encoder16(order(kind), mode(fallback)), decoder16(order(kind), mode(fallback)) {}

        ConversionResult encode(std::u16string_view input, std::vector<uint8_t>& output, bool flush) {
            return format == CodecFormat::Utf8
                ? encoder.convert(input.data(), input.size(), output.data(), output.size(), flush)
                : encoder16.convert(input.data(), input.size(), output.data(), output.size(), flush);
        }

        ConversionResult decode(const std::vector<uint8_t>& input, std::u16string& output, bool flush) {
            return format == CodecFormat::Utf8
                ? decoder.convert(input.data(), input.size(), output.data(), output.size(), flush)
                : decoder16.convert(input.data(), input.size(), output.data(), output.size(), flush);
        }

        bool buffered(bool encode_input) const {
            auto probe = *this;
            if (encode_input) {
                std::vector<uint8_t> output(8);
                const auto result = probe.encode({}, output, true);
                return result.written || result.status != ConversionStatus::Ok;
            }
            std::u16string output(8, 0);
            const auto result = probe.decode({}, output, true);
            return result.written || result.status != ConversionStatus::Ok;
        }
    };

    std::vector<FallbackCursor> codec_cursors_;
    std::vector<CodecStream> codec_streams_;

    Value codec_cursor(Value policy, Location site) {
        if (codec_cursors_.size() >= 16384) site.error(7, "fallback cursor budget exhausted");
        codec_cursors_.push_back({policy.index, policy.bits == 3});
        const auto kind = policy.kind == Kind::EncoderFallback ? Kind::EncoderBuffer : Kind::DecoderBuffer;
        return {static_cast<uint32_t>(codec_cursors_.size()), kind};
    }

    [[noreturn]] void codec_fault(bool encode, uint32_t index, uint32_t first, uint32_t low, Location site) {
        const auto reason = encode ? "System.Text.EncoderFallbackException" : "System.Text.DecoderFallbackException";
        const auto id = exception_id(reason, site);
        auto& record = exception_types_.at(id - 1);
        record.fallback_index = index;
        if (encode) {
            record.unknown_unit = first;
            record.unknown_low = low;
        } else {
            record.unknown_bytes = first;
        }
        throw Raised{{6, site.token, site.il, reason}, id};
    }

    Value cursor_operation(CodecStreamOp op, bool encode, uint32_t id,
                           const std::vector<Value>& args, Location site) {
        using S = CodecStreamOp;
        auto& state = codec_cursors_.at(id - 1);
        if (op == S::Remaining) return Value::number(std::max(0, state.remaining));
        if (op == S::Reset) {
            state.reset();
            return {};
        }
        if (op == S::Previous) {
            if (state.remaining < -1 || state.index < 0) return {0};
            --state.index;
            ++state.remaining;
            return {1};
        }
        if (op == S::Next) {
            // One read after the last character can still be undone.
            if (state.remaining <= -2 || (!state.text && !state.best_fit)) return {0};
            ++state.index;
            if (--state.remaining < 0) return {0};
            if (state.best_fit) return {state.mapped};
            const auto& replacement = strings_.text(state.text);
            return {replacement.at(static_cast<size_t>(state.index) % replacement.size())};
        }
        if (op != S::Fallback) site.error(3, "invalid fallback cursor operation");
        const bool pair = args.size() == 3;
        const auto first = encode ? args.at(0).bits & 0xffffu : args.at(0).bits;
        const auto low = pair ? args.at(1).bits & 0xffffu : 0u;
        if (pair && (first - 0xd800u >= 1024 || low - 0xdc00u >= 1024))
            site.error(6, "System.ArgumentOutOfRangeException");
        if (!state.text && !state.best_fit) codec_fault(encode, args.back().bits, first, low, site);
        if (state.remaining > 0) site.error(6, "System.ArgumentException");
        if (state.best_fit) state.mapped = encoding_latin_byte(static_cast<char16_t>(first));
        const auto length = state.best_fit ? 1u : strings_.text(state.text).size();
        if (!length && !encode) return {0};
        if (length > INT32_MAX / 2) site.error(7, "fallback replacement too long");
        state.index = -1;
        state.remaining = static_cast<int32_t>(length) * (pair ? 2 : 1);
        return {state.remaining != 0};
    }

    // Single-byte encodings do not split scalars on strict fallback. A
    // replacement for a pair can leave one or both bytes in the cursor.
    Value single_byte_stream(bool encode, CodecStream& stream, Value source, Value dest, bool flush,
                             bool count, bool convert, const std::vector<Value>& args, Location site) {
        const bool latin = stream.format == CodecFormat::Latin1;
        const bool best_fit = stream.policy.bits == 3;
        const bool strict = !stream.policy.index && !best_fit;
        const auto max_unit = latin ? 255u : 127u;
        uint32_t substitute = '?';
        if (stream.policy.index) {
            const auto& text = strings_.text(stream.policy.index);
            if (text.size() != 1 || (encode && text[0] > max_unit))
                site.error(5, "single-byte stream requires a one-unit fallback");
            substitute = text[0];
        }
        const auto input = encode ? chars_.view(source.bits, source.index, source.count, strings_)
                                  : std::u16string_view{};
        uint32_t read = 0, written = 0;
        const auto capacity = count ? UINT32_MAX : dest.count;
        const auto emit = [&](uint32_t unit) {
            if (!count) {
                if (encode) bytes_.write(dest.bits, dest.index + written, static_cast<uint8_t>(unit));
                else chars_.write(dest.bits, dest.index + written, static_cast<uint16_t>(unit));
            }
            ++written;
        };
        if (stream.cursor && codec_cursors_.at(stream.cursor - 1).remaining > 0) {
            if (!convert || !encode) site.error(5, "single-byte fallback cursor still active");
            auto& cursor = codec_cursors_.at(stream.cursor - 1);
            while (cursor.remaining > 0 && written < capacity) {
                const auto c = cursor_operation(CodecStreamOp::Next, true, stream.cursor, {}, site).bits;
                if (c > max_unit) site.error(6, "System.ArgumentException");
                emit(c);
            }
            if (cursor.remaining && !written) site.error(6, "System.ArgumentException");
        }
        auto high = stream.high_unit;
        while (high || read < source.count) {
            const auto index = high ? UINT32_MAX : read;
            const uint32_t unit = high ? high : encode ? input[read] : bytes_.read(source.bits, source.index + read);
            if (unit <= max_unit) {
                if (written == capacity) break;
                emit(unit);
                ++read;
                continue;
            }
            const auto next = read + (high ? 0 : 1);
            uint32_t low = 0;
            if (encode && unit - 0xd800u < 1024) {
                if (next == source.count && !flush && (strict || (latin && !count))) {
                    high = unit;
                    read = next;
                    break;
                }
                if (next < source.count && input[next] - 0xdc00u < 1024) low = input[next];
            }
            if (strict) {
                if (encode) codec_fault(true, index, unit, low, site);
                const auto invalid = bytes_.create(1);
                bytes_.write(invalid, 0, static_cast<uint8_t>(unit));
                codec_fault(false, index, invalid, 0, site);
            }
            if (written == capacity && (!encode || !convert || !written)) break;
            const auto replacement = best_fit ? encoding_latin_byte(static_cast<char16_t>(unit)) : substitute;
            read = next + (low ? 1 : 0);
            high = 0;
            const auto size = low ? 2u : 1u;
            const auto produced = std::min(size, capacity - written);
            for (uint32_t i = 0; i < produced; ++i) emit(replacement);
            if (produced < size) {
                if (!convert) site.error(6, "System.ArgumentException");
                if (!stream.cursor) stream.cursor = codec_cursor(stream.policy, site).bits;
                auto& cursor = codec_cursors_.at(stream.cursor - 1);
                cursor.index = static_cast<int32_t>(produced) - 1;
                cursor.remaining = static_cast<int32_t>(size - produced);
                cursor.mapped = static_cast<char16_t>(replacement);
                break;
            }
        }
        if (count) return {written};
        const bool completed = read == source.count &&
            (!stream.cursor || codec_cursors_.at(stream.cursor - 1).remaining <= 0);
        if (!completed && (!convert || !written)) site.error(6, "System.ArgumentException");
        stream.high_unit = high;
        stream.pending = high != 0;
        if (!convert) return {written};
        const auto output = args.size() - 3;
        write(args.at(output), {read}, site);
        write(args.at(output + 1), {written}, site);
        write(args.at(output + 2), {completed}, site);
        return {};
    }

    // UTF-32 and explicit single-unit replacement policies use a scalar
    // converter. An incomplete scalar never consumes destination capacity.
    Value scalar_stream(bool encode, CodecStream& stream, Value source, Value dest, bool flush,
                        bool count, bool convert, const std::vector<Value>& args, Location site) {
        const bool strict = !stream.policy.index;
        uint32_t replace = 0;
        if (!strict) {
            const auto& text = strings_.text(stream.policy.index);
            if (text.size() != 1) site.error(5, "stream replacement must be one unit");
            replace = text[0];
        }
        auto high = stream.high_unit;
        auto carry = stream.carry;
        auto buffered = stream.buffered_bytes;
        uint32_t read = 0, written = 0;
        const auto capacity = count ? UINT32_MAX : dest.count;
        if (encode) {
            const auto input = chars_.view(source.bits, source.index, source.count, strings_);
            while (high || read < source.count) {
                const uint32_t current = high ? high : input[read];
                auto next = read + (high ? 0u : 1u);
                uint32_t scalar = current;
                if (current - 0xd800u < 2048) {
                    if (current < 0xdc00 && next == source.count && !flush) {
                        high = current;
                        read = next;
                        break;
                    }
                    if (current < 0xdc00 && next < source.count && input[next] - 0xdc00u < 1024) {
                        scalar = 0x10000u + ((current - 0xd800u) << 10) + (input[next++] - 0xdc00u);
                    } else {
                        if (strict) codec_fault(true, high ? UINT32_MAX : read, current, 0, site);
                        scalar = replace;
                    }
                }
                uint8_t units[4]{};
                const auto size = codec_encode(stream.format, scalar, units);
                if (size > capacity - written) break;
                if (!count) {
                    for (uint32_t i = 0; i < size; ++i)
                        bytes_.write(dest.bits, dest.index + written + i, units[i]);
                }
                high = 0;
                read = next;
                written += size;
            }
        } else {
            while (buffered || read < source.count) {
                const auto size = std::min(4u, buffered + (source.count - read));
                for (uint32_t i = buffered; i < size; ++i)
                    carry[i] = bytes_.read(source.bits, source.index + read + i - buffered);
                const auto item = codec_scalar(stream.format, carry.data(), size, flush);
                if (!item.consumed) {
                    read += size - buffered;
                    buffered = size;
                    break;
                }
                if (item.malformed && strict) {
                    const auto invalid = bytes_.create(static_cast<int32_t>(item.consumed));
                    for (uint32_t i = 0; i < item.consumed; ++i) bytes_.write(invalid, i, carry[i]);
                    codec_fault(false, read - buffered, invalid, 0, site);
                }
                const auto cp = item.malformed ? replace : item.scalar;
                const uint32_t length = cp < 65536 ? 1u : 2u;
                if (length > capacity - written) break;
                if (!count) {
                    const auto start = dest.index + written;
                    if (length == 1) chars_.write(dest.bits, start, static_cast<uint16_t>(cp));
                    else {
                        chars_.write(dest.bits, start, static_cast<uint16_t>(0xd800u + ((cp - 0x10000u) >> 10)));
                        chars_.write(dest.bits, start + 1, static_cast<uint16_t>(0xdc00u + (cp & 1023u)));
                    }
                }
                if (item.consumed < buffered) {
                    buffered -= item.consumed;
                    for (uint32_t i = 0; i < buffered; ++i) carry[i] = carry[item.consumed + i];
                } else {
                    read += item.consumed - buffered;
                    buffered = 0;
                }
                written += length;
            }
        }
        if (count) return {written};
        const bool complete = read == source.count && (!flush || (!high && !buffered));
        if (!complete && (!convert || !written)) site.error(6, "System.ArgumentException");
        stream.high_unit = high;
        stream.buffered_bytes = buffered;
        stream.carry = carry;
        stream.pending = high || buffered;
        if (!convert) return {written};
        const auto output = args.size() - 3;
        write(args.at(output), {read}, site);
        write(args.at(output + 1), {written}, site);
        write(args.at(output + 2), {complete}, site);
        return {};
    }

    // A count call observes buffered input but must not consume it. Convert
    // commits partial progress; GetBytes/GetChars require the entire result.
    Value stream_convert(CodecStreamOp op, bool encode, CodecStream& stream,
                         const std::vector<Value>& args, Location site) {
        using S = CodecStreamOp;
        const bool count = op == S::Count;
        const bool convert = op == S::Convert;
        auto source = args.at(0);
        Value dest;
        bool flush = false;
        const bool array = source.kind == Kind::CharArray || source.kind == Kind::ByteArray ||
                           source.kind == Kind::Null;
        if (array) {
            if (!source.bits || (!count && !args.at(3).bits)) site.error(6, "System.ArgumentNullException");
            source.index = args.at(1).bits;
            source.count = args.at(2).bits;
            const auto size = encode ? chars_.size(source.bits) : bytes_.size(source.bits);
            if (source.index > size || source.count > size - source.index)
                site.error(6, "System.ArgumentOutOfRangeException");
            if (count) flush = args.size() == 4 && args.at(3).bits;
            else {
                dest = args.at(3);
                dest.index = args.at(4).bits;
                const auto capacity = encode ? bytes_.size(dest.bits) : chars_.size(dest.bits);
                if (dest.index > capacity) site.error(6, "System.ArgumentOutOfRangeException");
                dest.count = convert ? args.at(5).bits : capacity - dest.index;
                if (dest.count > capacity - dest.index) site.error(6, "System.ArgumentOutOfRangeException");
                if (convert) flush = args.at(6).bits != 0;
                else flush = args.size() == 6 && args.at(5).bits;
            }
        } else {
            if (!count) dest = args.at(1);
            flush = args.at(count ? 1 : 2).bits != 0;
        }
        if (source.count > 1024 * 1024) site.error(7, "codec input budget exhausted");
        if (source.stack_backed || dest.stack_backed) site.error(5, "codec requires managed spans");
        if (stream.format == CodecFormat::Ascii || stream.format == CodecFormat::Latin1)
            return single_byte_stream(encode, stream, source, dest, flush, count, convert, args, site);
        if (stream.cursor && codec_cursors_.at(stream.cursor - 1).remaining > 0)
            site.error(5, "active user fallback cursor during conversion");
        if (stream.format == CodecFormat::Little32 || stream.format == CodecFormat::Big32 ||
            (stream.policy.index && strings_.text(stream.policy.index) != u"\ufffd"))
            return scalar_stream(encode, stream, source, dest, flush, count, convert, args, site);

        auto trial = stream;
        const auto bound = encode ? 3u * source.count + 6u : source.count + 4u;
        const auto limit = count ? bound : std::min(bound, dest.count);
        ConversionResult result;
        if (encode) {
            const auto input = chars_.view(source.bits, source.index, source.count, strings_);
            std::vector<uint8_t> output(limit);
            result = trial.encode(input, output, flush);
            if (!count) {
                for (uint32_t i = 0; i < result.written; ++i) bytes_.write(dest.bits, dest.index + i, output[i]);
            }
        } else {
            std::vector<uint8_t> input(source.count);
            for (uint32_t i = 0; i < source.count; ++i) input[i] = bytes_.read(source.bits, source.index + i);
            std::u16string output(limit, 0);
            result = trial.decode(input, output, flush);
            if (!count && result.written) chars_.copy(dest.bits, dest.index,
                std::u16string_view(output).substr(0, result.written));
        }
        if (result.status == ConversionStatus::InvalidData) {
            const auto at = static_cast<uint32_t>(result.index);
            if (encode) codec_fault(true, at, result.invalid[0], 0, site);
            const auto invalid = bytes_.create(static_cast<int32_t>(result.invalid_count));
            for (uint32_t i = 0; i < result.invalid_count; ++i)
                bytes_.write(invalid, i, static_cast<uint8_t>(result.invalid.at(i)));
            codec_fault(false, at, invalid, 0, site);
        }
        if (result.status != ConversionStatus::Ok || (!convert && !result.completed))
            site.error(6, "System.ArgumentException");
        if (!count) {
            trial.pending = !result.completed || (!flush && trial.buffered(encode));
            stream = trial;
        }
        if (!convert) return {static_cast<uint32_t>(result.written)};
        const auto output = args.size() - 3;
        write(args.at(output), Value::number(result.reported_consumed()), site);
        write(args.at(output + 1), {static_cast<uint32_t>(result.written)}, site);
        write(args.at(output + 2), {result.completed}, site);
        return {};
    }

    Value stream_operation(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using S = CodecStreamOp;
        const auto op = static_cast<S>(call.id);
        const auto owner = call.owner.kind;
        const bool encode = owner == Kind::TextEncoder || owner == Kind::EncoderBuffer;
        if (op == S::ConstructBuffer) {
            if (args.empty()) return codec_cursor({1, encode ? Kind::EncoderFallback : Kind::DecoderFallback}, site);
            site.nonnull(args.at(0));
            if (!args[0].index) site.error(3, "replacement fallback required");
            return codec_cursor(args[0], site);
        }
        site.nonnull(receiver);
        if (op == S::CreateBuffer) return codec_cursor(receiver, site);
        if (owner == Kind::EncoderBuffer || owner == Kind::DecoderBuffer)
            return cursor_operation(op, encode, receiver.bits, args, site);
        if (op == S::NewEncoder || op == S::NewDecoder) {
            const auto format = codec_format(receiver.bits);
            if (format == CodecFormat::Unsupported) site.error(5, "unsupported streaming encoding");
            if (codec_streams_.size() >= 4096) site.error(7, "encoding stream budget exhausted");
            const auto policy = encoding_policy(receiver.bits, op == S::NewEncoder, site);
            codec_streams_.emplace_back(format, policy);
            return {static_cast<uint32_t>(codec_streams_.size()), call.signature.result.kind};
        }
        auto& stream = codec_streams_.at(receiver.bits - 1);
        switch (op) {
        case S::Reset: {
            if (stream.cursor) codec_cursors_.at(stream.cursor - 1).reset();
            const auto cursor = stream.cursor;
            stream = CodecStream(stream.format, stream.policy);
            stream.cursor = cursor;
            return {};
        }
        case S::Buffer:
            if (!stream.cursor) stream.cursor = codec_cursor(stream.policy, site).bits;
            return {stream.cursor, call.signature.result.kind};
        case S::Policy: return stream.policy;
        case S::SetPolicy:
            if (!args.at(0).bits) site.error(6, "System.ArgumentNullException");
            if (stream.cursor && codec_cursors_.at(stream.cursor - 1).remaining > 0)
                site.error(6, "System.ArgumentException");
            if (stream.pending) site.error(5, "fallback change with buffered input");
            if (args[0].bits == 3) site.error(5, "unsupported stream best fit");
            stream = CodecStream(stream.format, args[0]);
            return {};
        case S::Count: case S::Transcode: case S::Convert:
            return stream_convert(op, encode, stream, args, site);
        default: site.error(3, "invalid stream operation");
        }
    }
