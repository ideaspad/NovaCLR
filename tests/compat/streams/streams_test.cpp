#include "bcl/net10/streams/memory_stream.h"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

using namespace novaclr::bcl::net10::streams;

std::string hex(const std::uint8_t* bytes, std::size_t size) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string text;
    text.reserve(size * 2);
    for (std::size_t i = 0; i < size; ++i) {
        text += digits[bytes[i] >> 4];
        text += digits[bytes[i] & 15];
    }
    return text;
}

std::string hex(const Buffer& buffer) {
    return hex(buffer->data(), static_cast<std::size_t>(buffer->size()));
}

const char* exception_type(StreamError error) {
    switch (error) {
        case StreamError::Null: return "ArgumentNullException";
        case StreamError::Range: return "ArgumentOutOfRangeException";
        case StreamError::Argument: return "ArgumentException";
        case StreamError::Closed: return "ObjectDisposedException";
        case StreamError::Unsupported: return "NotSupportedException";
        case StreamError::Access: return "UnauthorizedAccessException";
        case StreamError::Io: return "IOException";
        case StreamError::Index: return "IndexOutOfRangeException";
        case StreamError::EndOfStream: return "EndOfStreamException";
    }
    throw std::logic_error("unknown stream error");
}

Buffer pattern(std::int32_t size, int start) {
    auto bytes = std::make_shared<ByteArray>(size);
    for (std::int32_t i = 0; i < size; ++i) {
        bytes->data()[i] = static_cast<std::uint8_t>(i + start);
    }
    return bytes;
}

struct Fixture {
    std::unique_ptr<MemoryStream> stream = std::make_unique<MemoryStream>();
    std::unique_ptr<MemoryStream> peer;
    Buffer external = pattern(32, 1);
    Buffer scratch = pattern(16, 129);

    MemoryStream* destination(std::int32_t index) const {
        if (index == 0) {
            return nullptr;
        }
        if (index == 1 && peer) {
            return peer.get();
        }
        if (index == 2) {
            return stream.get();
        }
        throw std::invalid_argument("bad destination");
    }

    std::string apply(std::istringstream& input) {
        std::string op;
        input >> op;
        std::int32_t first = 0, second = 0;
        std::int64_t wide = 0;
        if (op == "reset") {
            *this = Fixture{};
        } else if (op == "grow") {
            input >> first;
            stream = std::make_unique<MemoryStream>(first);
        } else if (op == "fixed" || op == "null") {
            input >> first >> second;
            int writable = 1, visible = 0;
            if (op == "fixed") {
                input >> writable >> visible;
            }
            stream = std::make_unique<MemoryStream>(op == "null" ? nullptr : external,
                                                    first, second, writable != 0, visible != 0);
        } else if (op == "position") {
            input >> wide;
            stream->set_position(wide);
        } else if (op == "size") {
            input >> wide;
            stream->set_length(wide);
        } else if (op == "capacity") {
            input >> first;
            stream->set_capacity(first);
        } else if (op == "seek") {
            input >> wide >> second;
            return std::to_string(stream->seek(wide, static_cast<SeekOrigin>(second)));
        } else if (op == "getpos") {
            return std::to_string(stream->position());
        } else if (op == "getsize") {
            return std::to_string(stream->length());
        } else if (op == "getcap") {
            return std::to_string(stream->capacity());
        } else if (op == "byte") {
            input >> first;
            stream->write_byte(static_cast<std::uint8_t>(first));
        } else if (op == "next") {
            return std::to_string(stream->read_byte());
        } else if (op == "read" || op == "read-null" || op == "read-own") {
            input >> first >> second;
            const auto array = op == "read" ? scratch : op == "read-own" ? external : nullptr;
            return std::to_string(stream->read(array, first, second));
        } else if (op == "exact" || op == "exact-null" || op == "exact-own") {
            input >> first >> second;
            const auto array = op == "exact" ? scratch : op == "exact-own" ? external : nullptr;
            stream->read_exactly(array, first, second);
        } else if (op == "minimum" || op == "minimum-own") {
            std::int32_t minimum, strict;
            input >> first >> second >> minimum >> strict;
            const auto array = op == "minimum" ? scratch : external;
            return std::to_string(stream->read_at_least({array, first, second}, minimum, strict != 0));
        } else if (op == "write" || op == "write-null" || op == "write-own") {
            input >> first >> second;
            const auto array = op == "write" ? scratch : op == "write-own" ? external : nullptr;
            stream->write(array, first, second);
        } else if (op == "split") {
            peer = std::move(stream);
            stream = std::make_unique<MemoryStream>();
        } else if (op == "swap") {
            if (!peer) {
                throw std::invalid_argument("missing peer");
            }
            stream.swap(peer);
        } else if (op == "copy") {
            input >> first >> second;
            stream->copy_to(destination(first), second);
        } else if (op == "copy-default") {
            input >> first;
            stream->copy_to(destination(first));
        } else if (op == "transfer") {
            input >> first;
            stream->write_to(destination(first));
        } else if (op == "buffer") {
            return hex(stream->get_buffer());
        } else if (op == "segment") {
            const auto view = stream->try_get_buffer();
            return view ? std::to_string(view->offset) + "," + std::to_string(view->count) : "hidden";
        } else if (op == "close") {
            stream->close();
        } else if (op == "flush") {
            stream->flush();
        } else {
            throw std::invalid_argument("unknown operation");
        }
        return "ok";
    }

    static void snapshot(const MemoryStream& item) {
        std::cout << '|' << item.can_read() << item.can_seek() << item.can_write() << '|';
        if (item.can_seek()) {
            std::cout << item.position() << ',' << item.length() << ',' << item.capacity();
        } else {
            std::cout << '-';
        }
        const auto bytes = item.to_array();
        std::cout << '|' << hex(bytes.data(), bytes.size());
    }

    void step(const std::string& line) {
        std::istringstream input(line);
        input.exceptions(std::ios::failbit | std::ios::badbit);
        std::string value;
        try {
            value = apply(input);
        } catch (const StreamFailure& error) {
            value = std::string(exception_type(error.error)) + ":" + error.parameter;
        }
        if (!input.eof()) {
            throw std::invalid_argument("unexpected operand");
        }
        std::cout << value;
        snapshot(*stream);
        std::cout << '|' << hex(external) << '|' << hex(scratch);
        if (peer) {
            snapshot(*peer);
        }
        std::cout << '\n';
    }
};

void check_alias_lifetime() {
    MemoryStream stream(2);
    stream.write_byte(31);
    stream.write_byte(32);
    auto original = stream.get_buffer();
    stream.write(original, 0, 2);
    original->data()[0] = 100;
    auto segment = stream.try_get_buffer();
    stream.close();
    if (!segment || segment->buffer == original || segment->count != 4 ||
        segment->buffer->data()[0] != 31 || stream.to_array() != std::vector<std::uint8_t>{31, 32, 31, 32}) {
        throw std::logic_error("growth did not detach exposed buffer");
    }
}

}  // namespace

int main() {
    try {
        check_alias_lifetime();
        Fixture fixture;
        std::string line;
        std::size_t rows = 0;
        while (std::getline(std::cin, line)) {
            fixture.step(line);
            ++rows;
        }
        return rows == 0 ? 2 : 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
