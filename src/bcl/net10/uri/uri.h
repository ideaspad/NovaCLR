#ifndef NOVACLR_BCL_NET10_URI_H
#define NOVACLR_BCL_NET10_URI_H

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace novaclr::bcl::net10 {

enum class UriStatus { Success, ArgumentNull, Format, Unsupported };

// Internal HTTP(S) value, independent of the managed System.Uri object layout.
// Properties use escaped ASCII, including '?' and '#' when present. A default
// constructed value is a destination only. Both operations commit on success.
class HttpUri final {
public:
    using Text = std::optional<std::u16string_view>;
    static UriStatus parse(Text text, HttpUri& result);
    static UriStatus resolve(const HttpUri& base, Text relative, HttpUri& result);
    static std::optional<HttpUri> try_create(Text text);
    static std::optional<HttpUri> try_create(const HttpUri& base, Text relative);

    const std::string& scheme() const { return scheme_; }
    const std::string& host() const { return host_; }
    const std::string& user_info() const { return user_info_; }
    uint16_t port() const { return port_; }
    bool is_default_port() const;
    std::string authority() const;
    const std::string& absolute_path() const { return path_; }
    const std::string& query() const { return query_; }
    const std::string& fragment() const { return fragment_; }
    std::string path_and_query() const { return path_ + query_; }
    std::string absolute_uri() const;

private:
    static UriStatus absolute(std::string_view text, HttpUri& result);
    void set_tail(std::string_view text);
    std::string origin() const;

    std::string scheme_, host_, user_info_, path_, query_, fragment_;
    uint16_t port_ = 0;
    bool has_user_info_ = false;
};

}  // namespace novaclr::bcl::net10
#endif
