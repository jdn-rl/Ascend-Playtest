#pragma once
// HTTPS and WebSocket over Windows' own WinHTTP. Every failure to get an answer is a NetworkError, whose text never
// holds an address: signed links and tokens must not reach the log.

#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ascend::hub {

struct NetworkError : std::runtime_error { using std::runtime_error::runtime_error; };

using Headers = std::vector<std::pair<std::string, std::string>>;

struct Response {
    int status = 0;
    std::string body;
    bool ok() const { return status >= 200 && status < 300; }
};

std::wstring widen(std::string_view text);
std::string narrow(std::wstring_view text);
std::string base64(std::string_view bytes);
std::string urlEncode(std::string_view text);
std::string formBody(const std::vector<std::pair<std::string, std::string>>& fields);

Response request(const char* method, const std::string& url, const Headers& headers = {}, std::string_view body = {});
// Hands the body over piece by piece. The sink stops the download by throwing. Returns the status; other than 200 brings no body.
int download(const std::string& url, const std::function<void(std::string_view)>& sink);

class WebSocket {
public:
    WebSocket(const std::string& url, const Headers& headers);
    ~WebSocket();
    WebSocket(const WebSocket&) = delete;
    WebSocket& operator=(const WebSocket&) = delete;
    void send(std::string_view text);
    std::string receive(); // One whole message. Empty once the other side has closed.

private:
    void* session_ = nullptr;
    void* connection_ = nullptr;
    void* socket_ = nullptr;
};

} // namespace ascend::hub
