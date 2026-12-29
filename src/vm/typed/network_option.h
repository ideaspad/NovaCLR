#ifndef NOVACLR_VM_TYPED_NETWORK_OPTION_H
#define NOVACLR_VM_TYPED_NETWORK_OPTION_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/exception_catalog.h"

namespace novaclr::vm::typed::network_option {

// Keep these pure configuration records separate from streams and readers.
enum Owner : uint32_t {
    Linger = 100, Multicast, Multicast6, Ping, Product, Authentication, NameValue,
    Cache, ClientSsl, ServerSsl, ClientAuth, ServerAuth, Deflate, Creation,
    HostEntry, Jar, CookieValue, Reply, HttpClientConfig, SocketsConfig,
    SocketEvent, MimeContent, MimeDisposition, MailDraft,
    Mailbox = 400, Mailboxes, PartBase, MailAttachment, MailView, MailResource,
    MailAttachments, MailViews, MailResources
};

enum DataOwner : uint32_t {
    PacketElement = 200, WebSocketResult, CacheSettings,
};

enum HttpOwner : uint32_t {
    CookieList = 300, Request, BaseHeaders, RequestHeaders, ReplyHeaders,
    ProductInfo, Via, Warning, Media, Coding, EntityTag, Disposition, ContentRange, Quality,
    HeaderRange, HeaderRetry, HeaderCondition, HeaderPair, QualityMedia, QualityCoding
};

enum ContentOwner : uint32_t {
    Content = 320, BytesBody, TextBody, MemoryBody, Multipart, FormData, ContentHeaders, TransportContext
};

constexpr bool http_content(uint32_t token) { return token >= Content && token <= FormData; }
constexpr uint32_t header_group = 340;
constexpr uint32_t header_values = 359;
constexpr uint32_t receive_result = 361;
constexpr uint32_t header_element[] = {
    0, Product, Authentication, NameValue, ProductInfo, Via, Warning, Coding, EntityTag,
    Quality, QualityMedia, QualityCoding, HeaderPair
};
constexpr bool header_list(uint32_t token) {
    return token >= header_group && token - header_group < sizeof(header_element) / sizeof(header_element[0]);
}
constexpr bool http_owner(uint32_t token) {
    if (token == receive_result) return true;
    return token == header_values || header_list(token) || (token >= CookieList && token <= QualityCoding) ||
           (token >= Content && token <= TransportContext);
}
constexpr bool valid(uint32_t token) {
    return http_owner(token) || (token >= Mailbox && token <= MailResources) ||
           (token >= Linger && token <= MailDraft) ||
           (token >= PacketElement && token <= CacheSettings);
}

inline uint32_t identity(const Module& module, uint32_t row) {
    constexpr auto sockets = "System.Net.Sockets, Version=10.0.0.0, Culture=neutral, "
                             "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    constexpr auto ping = "System.Net.Ping, Version=10.0.0.0, Culture=neutral, "
                          "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    constexpr auto http = "System.Net.Http, Version=10.0.0.0, Culture=neutral, "
                          "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    constexpr auto headers = "System.Net.Http.Headers";
    if (assembly_type_ref(module, row, "LingerOption", "System.Net.Sockets", sockets)) return Linger;
    if (assembly_type_ref(module, row, "MulticastOption", "System.Net.Sockets", sockets)) return Multicast;
    if (assembly_type_ref(module, row, "IPv6MulticastOption", "System.Net.Sockets", sockets)) return Multicast6;
    if (assembly_type_ref(module, row, "PingOptions", "System.Net.NetworkInformation", ping)) return Ping;
    if (assembly_type_ref(module, row, "ProductHeaderValue", headers, http)) return Product;
    if (assembly_type_ref(module, row, "AuthenticationHeaderValue", headers, http)) return Authentication;
    if (assembly_type_ref(module, row, "NameValueHeaderValue", headers, http)) return NameValue;
    namespace scope = exception_catalog::Scope;
    if (assembly_type_ref(module, row, "SendPacketsElement", "System.Net.Sockets", sockets))
        return PacketElement;
    if (assembly_type_ref(module, row, "WebSocketReceiveResult", "System.Net.WebSockets", scope::WebSockets))
        return WebSocketResult;
    if (assembly_type_ref(module, row, "RequestCachePolicy", "System.Net.Cache", scope::NetPrimitives))
        return CacheSettings;
    constexpr auto resolution = "System.Net.NameResolution, Version=10.0.0.0, Culture=neutral, "
                                "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (assembly_type_ref(module, row, "CacheControlHeaderValue", "System.Net.Http.Headers",
                          http)) return Cache;
    if (assembly_type_ref(module, row, "SslClientAuthenticationOptions", "System.Net.Security",
                          scope::NetSecurity)) return ClientSsl;
    if (assembly_type_ref(module, row, "SslServerAuthenticationOptions", "System.Net.Security",
                          scope::NetSecurity)) return ServerSsl;
    if (assembly_type_ref(module, row, "NegotiateAuthenticationClientOptions", "System.Net.Security",
                          scope::NetSecurity)) return ClientAuth;
    if (assembly_type_ref(module, row, "NegotiateAuthenticationServerOptions", "System.Net.Security",
                          scope::NetSecurity)) return ServerAuth;
    if (assembly_type_ref(module, row, "WebSocketDeflateOptions", "System.Net.WebSockets",
                          scope::WebSockets)) return Deflate;
    if (assembly_type_ref(module, row, "WebSocketCreationOptions", "System.Net.WebSockets",
                          scope::WebSockets)) return Creation;
    if (assembly_type_ref(module, row, "WebSocketReceiveResult", "System.Net.WebSockets",
                          scope::WebSockets)) return receive_result;
    if (assembly_type_ref(module, row, "IPHostEntry", "System.Net",
                          resolution)) return HostEntry;
    if (assembly_type_ref(module, row, "CookieContainer", "System.Net",
                          scope::NetPrimitives)) return Jar;
    if (assembly_type_ref(module, row, "Cookie", "System.Net",
                          scope::NetPrimitives)) return CookieValue;
    if (assembly_type_ref(module, row, "HttpResponseMessage", "System.Net.Http",
                          http)) return Reply;
    if (assembly_type_ref(module, row, "HttpClientHandler", "System.Net.Http",
                          http)) return HttpClientConfig;
    if (assembly_type_ref(module, row, "SocketsHttpHandler", "System.Net.Http",
                          http)) return SocketsConfig;
    if (assembly_type_ref(module, row, "SocketAsyncEventArgs", "System.Net.Sockets",
                          sockets)) return SocketEvent;
    if (assembly_type_ref(module, row, "ContentType", "System.Net.Mime", scope::NetMail))
        return MimeContent;
    if (assembly_type_ref(module, row, "ContentDisposition", "System.Net.Mime", scope::NetMail))
        return MimeDisposition;
    if (assembly_type_ref(module, row, "MailMessage", "System.Net.Mail", scope::NetMail))
        return MailDraft;
    constexpr const char* mail_types[] = {"MailAddress", "MailAddressCollection", "AttachmentBase",
        "Attachment", "AlternateView", "LinkedResource", "AttachmentCollection",
        "AlternateViewCollection", "LinkedResourceCollection"};
    for (uint32_t i = 0; i < sizeof(mail_types) / sizeof(*mail_types); ++i)
        if (assembly_type_ref(module, row, mail_types[i], "System.Net.Mail", scope::NetMail))
            return Mailbox + i;
    if (assembly_type_ref(module, row, "CookieCollection", "System.Net", scope::NetPrimitives))
        return CookieList;
    if (assembly_type_ref(module, row, "HttpRequestMessage", "System.Net.Http", http)) return Request;
    if (assembly_type_ref(module, row, "HttpHeaders", headers, http)) return BaseHeaders;
    if (assembly_type_ref(module, row, "HttpRequestHeaders", headers, http)) return RequestHeaders;
    if (assembly_type_ref(module, row, "HttpResponseHeaders", headers, http)) return ReplyHeaders;
    if (assembly_type_ref(module, row, "ProductInfoHeaderValue", headers, http)) return ProductInfo;
    if (assembly_type_ref(module, row, "StringWithQualityHeaderValue", headers, http)) return Quality;
    if (assembly_type_ref(module, row, "RangeHeaderValue", headers, http)) return HeaderRange;
    if (assembly_type_ref(module, row, "RetryConditionHeaderValue", headers, http)) return HeaderRetry;
    if (assembly_type_ref(module, row, "RangeConditionHeaderValue", headers, http)) return HeaderCondition;
    if (assembly_type_ref(module, row, "NameValueWithParametersHeaderValue", headers, http)) return HeaderPair;
    if (assembly_type_ref(module, row, "MediaTypeWithQualityHeaderValue", headers, http)) return QualityMedia;
    if (assembly_type_ref(module, row, "TransferCodingWithQualityHeaderValue", headers, http)) return QualityCoding;
    if (assembly_type_ref(module, row, "ViaHeaderValue", headers, http)) return Via;
    if (assembly_type_ref(module, row, "WarningHeaderValue", headers, http)) return Warning;
    if (assembly_type_ref(module, row, "ContentRangeHeaderValue", headers, http)) return ContentRange;
    if (assembly_type_ref(module, row, "MediaTypeHeaderValue", headers, http)) return Media;
    if (assembly_type_ref(module, row, "TransferCodingHeaderValue", headers, http)) return Coding;
    if (assembly_type_ref(module, row, "EntityTagHeaderValue", headers, http)) return EntityTag;
    if (assembly_type_ref(module, row, "ContentDispositionHeaderValue", headers, http)) return Disposition;
    if (assembly_type_ref(module, row, "HttpContent", "System.Net.Http", http)) return Content;
    if (assembly_type_ref(module, row, "ByteArrayContent", "System.Net.Http", http)) return BytesBody;
    if (assembly_type_ref(module, row, "StringContent", "System.Net.Http", http)) return TextBody;
    if (assembly_type_ref(module, row, "ReadOnlyMemoryContent", "System.Net.Http", http)) return MemoryBody;
    if (assembly_type_ref(module, row, "MultipartContent", "System.Net.Http", http)) return Multipart;
    if (assembly_type_ref(module, row, "MultipartFormDataContent", "System.Net.Http", http)) return FormData;
    if (assembly_type_ref(module, row, "HttpContentHeaders", headers, http)) return ContentHeaders;
    if (assembly_type_ref(module, row, "TransportContext", "System.Net", scope::NetPrimitives))
        return TransportContext;
    return 0;
}

// Represent each supported closed HttpHeaderValueCollection<T> separately.
// The primitive string case is not a wildcard for arbitrary type arguments.

inline uint32_t header_collection(Shape& shape) {
    uint32_t token = 0;
    if (!shape.take({0x15, 0x12}) || !shape.type_ref(token) ||
        !assembly_type_ref(shape.module(), token & 0xffffffu, "HttpHeaderValueCollection`1",
                           "System.Net.Http.Headers", exception_catalog::Scope::NetHttp) ||
        !shape.take({1})) return 0;
    if (shape.take({14})) return header_group;
    if (!shape.take({0x12}) || !shape.type_ref(token)) return 0;
    const auto type = identity(shape.module(), token & 0xffffffu);
    for (uint32_t i = 1; header_list(header_group + i); ++i)
        if (header_element[i] == type) return header_group + i;
    return 0;
}

constexpr bool parsed_header(uint32_t owner) {
    return owner == Product || owner == NameValue || owner == Authentication || owner == Cache ||
           (owner >= ProductInfo && owner <= QualityCoding);
}
constexpr bool header_base(uint32_t expected, uint32_t actual) {
    return (expected == NameValue && actual == HeaderPair) ||
           (expected == Media && actual == QualityMedia) ||
           (expected == Coding && actual == QualityCoding);
}
constexpr bool header_text(uint32_t owner) {
    return parsed_header(owner);
}

}  // namespace novaclr::vm::typed::network_option
#endif
