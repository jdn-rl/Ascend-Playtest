#include "Http.h"

#include <windows.h>
#include <winhttp.h>

namespace ascend::hub {
namespace {

struct Handle {
    HINTERNET value = nullptr;
    Handle(HINTERNET handle = nullptr) : value(handle) {}
    ~Handle() { if (value) WinHttpCloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HINTERNET release() { return std::exchange(value, nullptr); }
};

[[noreturn]] void fail(const char* step) { throw NetworkError(std::string{step} + " failed, Windows error " + std::to_string(GetLastError())); }

struct Address {
    std::wstring host, path;
    INTERNET_PORT port = 0;
    bool secure = false;
};

Address split(std::string url)
{
    // WinHTTP opens a WebSocket from an ordinary request.
    if (url.starts_with("wss://")) url = "https://" + url.substr(6);
    else if (url.starts_with("ws://")) url = "http://" + url.substr(5);
    const auto wide = widen(url);
    URL_COMPONENTS parts{sizeof(parts)};
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts)) throw NetworkError("The address can't be read");
    Address out;
    out.host.assign(parts.lpszHostName, parts.dwHostNameLength);
    out.path.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
    out.path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    if (out.path.empty()) out.path = L"/";
    out.port = parts.nPort;
    out.secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    return out;
}

HINTERNET openSession()
{
    const auto session = WinHttpOpen(nullptr, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!session) fail("Opening WinHTTP");
    WinHttpSetTimeouts(session, 15000, 15000, 30000, 60000);
    return session;
}

// The session and connection have to outlive the request.
struct Exchange {
    Handle session, connection, request;
    int status = 0;

    Exchange(const char* method, const std::string& url, const Headers& headers, std::string_view body, bool socket = false)
        : session(openSession())
    {
        const auto address = split(url);
        connection.value = WinHttpConnect(session.value, address.host.c_str(), address.port, 0);
        if (!connection.value) fail("Connecting");
        request.value = WinHttpOpenRequest(connection.value, widen(method).c_str(), address.path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, address.secure ? WINHTTP_FLAG_SECURE : 0);
        if (!request.value) fail("Opening the request");
        DWORD off = WINHTTP_DISABLE_COOKIES;
        WinHttpSetOption(request.value, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof(off));
        if (socket && !WinHttpSetOption(request.value, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0)) fail("Opening the socket");
        std::wstring lines;
        for (const auto& [name, value] : headers) lines += widen(name) + L": " + widen(value) + L"\r\n";
        if (!lines.empty() && !WinHttpAddRequestHeaders(request.value, lines.c_str(), static_cast<DWORD>(-1),
                                                        WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)) fail("Adding headers");
        const auto size = static_cast<DWORD>(body.size());
        if (!WinHttpSendRequest(request.value, nullptr, 0, size ? const_cast<char*>(body.data()) : nullptr, size, size, 0)) fail("Sending");
        if (!WinHttpReceiveResponse(request.value, nullptr)) fail("Waiting for an answer");
        DWORD code = 0, bytes = sizeof(code);
        if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &bytes, nullptr))
            fail("Reading the answer");
        status = static_cast<int>(code);
    }

    void read(const std::function<void(std::string_view)>& sink)
    {
        std::vector<char> chunk(64 * 1024);
        for (DWORD got = 0;;) {
            if (!WinHttpReadData(request.value, chunk.data(), static_cast<DWORD>(chunk.size()), &got)) fail("Reading");
            if (!got) return;
            sink({chunk.data(), got});
        }
    }
};

} // namespace

std::wstring widen(std::string_view text)
{
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length);
    return out;
}

std::string narrow(std::wstring_view text)
{
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length, nullptr, nullptr);
    return out;
}

std::string base64(std::string_view bytes)
{
    constexpr char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const auto at = [&](std::size_t n) { return n < bytes.size() ? static_cast<unsigned char>(bytes[n]) : 0u; };
        const unsigned three = at(i) << 16 | at(i + 1) << 8 | at(i + 2);
        out += letters[three >> 18];
        out += letters[three >> 12 & 63];
        out += i + 1 < bytes.size() ? letters[three >> 6 & 63] : '=';
        out += i + 2 < bytes.size() ? letters[three & 63] : '=';
    }
    return out;
}

std::string urlEncode(std::string_view text)
{
    constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.' || c == '~') out += c;
        else { out += '%'; out += hex[byte >> 4]; out += hex[byte & 15]; }
    }
    return out;
}

std::string formBody(const std::vector<std::pair<std::string, std::string>>& fields)
{
    std::string out;
    for (const auto& [name, value] : fields) out += (out.empty() ? "" : "&") + urlEncode(name) + "=" + urlEncode(value);
    return out;
}

Response request(const char* method, const std::string& url, const Headers& headers, std::string_view body)
{
    Exchange exchange(method, url, headers, body);
    Response out{exchange.status, {}};
    exchange.read([&out](std::string_view piece) {
        if (out.body.size() + piece.size() > 64u * 1024 * 1024) throw NetworkError("The answer is too long");
        out.body += piece;
    });
    return out;
}

int download(const std::string& url, const std::function<void(std::string_view)>& sink)
{
    Exchange exchange("GET", url, {}, {});
    if (exchange.status == 200) exchange.read(sink);
    return exchange.status;
}

WebSocket::WebSocket(const std::string& url, const Headers& headers)
{
    Exchange exchange("GET", url, headers, {}, true);
    if (exchange.status != 101) throw NetworkError("The socket was refused with " + std::to_string(exchange.status));
    socket_ = WinHttpWebSocketCompleteUpgrade(exchange.request.value, 0);
    if (!socket_) fail("Opening the socket");
    DWORD wait = 20000;
    WinHttpSetOption(socket_, WINHTTP_OPTION_RECEIVE_TIMEOUT, &wait, sizeof(wait));
    session_ = exchange.session.release();
    connection_ = exchange.connection.release();
}

WebSocket::~WebSocket()
{
    WinHttpWebSocketShutdown(socket_, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
    WinHttpCloseHandle(socket_);
    WinHttpCloseHandle(connection_);
    WinHttpCloseHandle(session_);
}

void WebSocket::send(std::string_view text)
{
    if (const auto error = WinHttpWebSocketSend(socket_, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
            const_cast<char*>(text.data()), static_cast<DWORD>(text.size())))
        throw NetworkError("Sending failed, Windows error " + std::to_string(error));
}

std::string WebSocket::receive()
{
    std::string out;
    std::vector<char> chunk(64 * 1024);
    for (;;) {
        DWORD got = 0;
        WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
        if (const auto error = WinHttpWebSocketReceive(socket_, chunk.data(), static_cast<DWORD>(chunk.size()), &got, &type))
            throw NetworkError("Receiving failed, Windows error " + std::to_string(error));
        if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) return {};
        out.append(chunk.data(), got);
        if (out.size() > 64u * 1024 * 1024) throw NetworkError("The answer is too long");
        if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE || type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) return out;
    }
}

} // namespace ascend::hub
