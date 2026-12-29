#pragma once
// Epic's sign-in and Rocket League's match history. Used by the saver's worker thread only.

#include "Http.h"
#include "Saver.h"

#include <functional>
#include <map>
#include <memory>
#include <stdexcept>

namespace ascend::hub {

// The message is fit to show.
struct AuthError : std::runtime_error {
    std::string code;
    AuthError(const std::string& message, std::string code = {}) : std::runtime_error(message), code(std::move(code)) {}
};
struct SignInRequired : AuthError { using AuthError::AuthError; };
struct RefusedError : std::runtime_error {
    std::string kind;
    RefusedError(std::string kind, const std::string& message = {})
        : std::runtime_error(message.empty() ? kind : kind + ": " + message), kind(std::move(kind)) {}
};
// The server answered, but not with a usable replay.
struct DownloadError : std::runtime_error { using std::runtime_error::runtime_error; };
struct DiskError : std::runtime_error { using std::runtime_error::runtime_error; };

std::string readFile(const std::filesystem::path& path);
// Written beside it first, so a crash never leaves half a file.
bool replaceFile(const std::filesystem::path& path, const std::string& bytes);
std::string systemMessage(unsigned long error);

using Log = std::function<void(const std::string&)>;

struct Session { std::string token, account; };

// The browser signs in on Epic's own site and shows a one-time code. The code buys a refresh token, kept encrypted for
// this Windows account. Each session then goes refresh token, Epic access token, exchange code, and a token for Rocket
// League's online service. The app never sees the password.
class EpicAuth {
public:
    EpicAuth(std::filesystem::path file, const Endpoints& endpoints, std::function<long long()> now, Log log);
    bool signedIn() const { return !refresh_.empty(); }
    const std::string& name() const { return name_; }
    void signIn(const std::string& code);
    void signOut();
    Session session();  // A valid Rocket League session, renewed only when needed.
    void dropSession(); // Forgets the short-lived tokens, so the next check builds new ones.

private:
    Headers bearer() const;
    Json epicToken(std::vector<std::pair<std::string, std::string>> fields);
    void refresh();
    void accept(const Json& token);
    void forget();
    Json answer(const Response& response);

    std::filesystem::path file_;
    const Endpoints& endpoints_;
    std::function<long long()> now_;
    Log log_;
    std::string refresh_, name_, access_;
    long long accessEnds_ = 0, sessionEnds_ = 0;
    Session session_;
};

// Rocket League's own online service (PsyNet), which keeps the match history. Follows the protocol documented by the
// open source dank/rlapi (MIT). One signed call opens a session, then one WebSocket request returns the history. The
// session is closed straight away.
class History {
public:
    History(std::filesystem::path versionFile, const Endpoints& endpoints, Log log);
    std::vector<Match> matches(const Session& session);
    // Each player's skill tier by playlist, now. Players are "Platform|id|0". One who isn't known is left out.
    std::map<std::string, std::map<int, int>> skills(const Session& session, const std::vector<std::string>& players);

private:
    // Opens a session and its socket, after a newer game version when the service asks for one.
    std::unique_ptr<WebSocket> connect(const Session& session, std::string* name = nullptr);
    std::string nextId() { return "PsyNetMessage_X_" + std::to_string(nextId_++); }
    Json logIn(const Session& session);
    Json ask(WebSocket& socket, const std::string& service, const std::string& body);
    bool findNewerVersion();

    std::filesystem::path versionFile_;
    const Endpoints& endpoints_;
    Log log_;
    GameVersion version_;
    int nextId_ = 0;
};

} // namespace ascend::hub
