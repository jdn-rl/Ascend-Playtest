#include "Services.h"

#include <windows.h>
#include <bcrypt.h>
#include <dpapi.h>

#include <chrono>
#include <fstream>
#include <regex>

namespace ascend::hub {
namespace fs = std::filesystem;
namespace {

// Public credentials that ship inside the Epic Games Launcher and Rocket League. They name the app, not a player.
constexpr const char* epicClient = "34a02cf8f4414e29b15921876da36f9a";
constexpr const char* epicSecret = "daafbccc737745039dffe53d94fc76cf";
constexpr const char* onlineClient = "xyza7891p5D7s9R6Gm6moTHWGloerp7B";
constexpr const char* onlineSecret = "Knh18du4NVlFs+3uQ+ZPpDCVto0WYf4yXP8+OcwVt1o";
constexpr const char* deployment = "da32ae9c12ae40e8a112c52e1f17f3ba"; // Rocket League.
constexpr const char* epicAgent = "UELauncher/11.0.1-14907503+++Portal+Release-Live Windows/10.0.19041.1.256.64bit";
constexpr const char* signingKey = "c338bd36fb8c42b1a431d30add939fc7";
constexpr int renewEarly = 10 * 60;

const GameVersion bundled{"261215.33795.537503", "PrimeUpdate61_FD47A7FCEE3748DC1C12691FB9E6E99A",
                          "e7d7c4d132aabb2d49aa1cdc89bea2023ef1506c98b32a6f635b9a04952c0be5"};

using Header = std::pair<std::string, std::string>;
Header agent() { return {"User-Agent", epicAgent}; }
Header form() { return {"Content-Type", "application/x-www-form-urlencoded"}; }
Header basic(const std::string& user, const std::string& password) { return {"Authorization", "Basic " + base64(user + ":" + password)}; }

DATA_BLOB blob(const std::string& bytes)
{
    return {static_cast<DWORD>(bytes.size()), reinterpret_cast<BYTE*>(const_cast<char*>(bytes.data()))};
}

std::string take(DATA_BLOB& out)
{
    const std::string result{reinterpret_cast<char*>(out.pbData), out.cbData};
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return result;
}

Json result(std::string_view payload)
{
    const auto parsed = readJson(payload);
    if (!parsed || !parsed->object()) throw RefusedError("BadResponse", "Rocket League sent something unreadable");
    if (const auto& error = (*parsed)["Error"]; error.object()) {
        const auto kind = error["Type"].text();
        throw RefusedError(kind.empty() ? "Unknown" : kind, error["Message"].text());
    }
    if (!(*parsed)["Result"].object()) throw RefusedError("BadResponse", "Rocket League sent no result");
    return (*parsed)["Result"];
}

} // namespace

// ---- Files and Windows ------------------------------------------------------------------

std::string readFile(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

bool replaceFile(const fs::path& path, const std::string& bytes)
{
    auto temporary = path;
    temporary += L".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) return false;
    }
    return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

std::string systemMessage(unsigned long error)
{
    wchar_t text[256]{};
    const auto length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0, text, 256, nullptr);
    auto out = narrow({text, length});
    while (!out.empty() && (static_cast<unsigned char>(out.back()) <= ' ' || out.back() == '.')) out.pop_back();
    return out.empty() ? "error " + std::to_string(error) : out;
}

std::string protect(const std::string& bytes)
{
    auto in = blob(bytes);
    DATA_BLOB out{};
    if (!CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) throw DiskError(systemMessage(GetLastError()));
    return take(out);
}

std::string unprotect(const std::string& bytes)
{
    auto in = blob(bytes);
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) throw DiskError(systemMessage(GetLastError()));
    return take(out);
}

// ---- Epic -------------------------------------------------------------------------------

std::string loginPage()
{
    return "https://www.epicgames.com/id/login?redirectUrl="
        + urlEncode(std::string{"https://www.epicgames.com/id/api/redirect?clientId="} + epicClient + "&responseType=code");
}

EpicAuth::EpicAuth(fs::path file, const Endpoints& endpoints, std::function<long long()> now, Log log)
    : file_(std::move(file)), endpoints_(endpoints), now_(std::move(now)), log_(std::move(log))
{
    std::error_code error;
    if (!fs::exists(file_, error)) return;
    try {
        if (const auto kept = readJson(unprotect(readFile(file_)))) {
            refresh_ = (*kept)["refresh_token"].text();
            name_ = (*kept)["name"].text();
        }
    } catch (const std::exception&) {
        log_("The saved sign-in can't be read on this Windows account");
    }
}

Headers EpicAuth::bearer() const { return {{"Authorization", "bearer " + access_}, agent()}; }

void EpicAuth::signIn(const std::string& code) { accept(epicToken({{"grant_type", "authorization_code"}, {"code", code}})); }
void EpicAuth::refresh() { accept(epicToken({{"grant_type", "refresh_token"}, {"refresh_token", refresh_}})); }

void EpicAuth::signOut()
{
    try {
        // After a restart there is only the saved key, so open a session to end.
        if (signedIn() && access_.empty()) refresh();
        if (!access_.empty()) request("DELETE", endpoints_.epic + "/sessions/kill/" + access_, bearer());
    } catch (const std::exception&) {
        log_("Epic could not be told about the sign-out");
    }
    forget();
}

Session EpicAuth::session()
{
    if (!signedIn()) throw SignInRequired("Log in to Epic Games to save your replays.");
    if (!session_.token.empty() && now_() < sessionEnds_ - renewEarly) return session_;
    if (access_.empty() || now_() >= accessEnds_ - renewEarly) {
        try {
            refresh();
        } catch (const AuthError& error) {
            if (error.code.find("refresh_token") == std::string::npos && error.code.find("invalid_grant") == std::string::npos) throw;
            forget();
            throw SignInRequired("Your Epic Games login ran out. Log in again to keep saving replays.");
        }
    }
    const auto exchange = answer(request("GET", endpoints_.epic + "/exchange", bearer()));
    const auto token = answer(request("POST", endpoints_.online, {basic(onlineClient, onlineSecret), agent(), form()}, formBody({
        {"grant_type", "exchange_code"}, {"exchange_code", exchange["code"].text()}, {"deployment_id", deployment}, {"scope", "basic_profile"}})));
    session_ = {token["access_token"].text(), token["account_id"].text()};
    sessionEnds_ = now_() + static_cast<long long>(token["expires_in"].real());
    return session_;
}

void EpicAuth::dropSession()
{
    access_.clear();
    session_ = {};
}

Json EpicAuth::epicToken(std::vector<std::pair<std::string, std::string>> fields)
{
    fields.emplace_back("token_type", "eg1");
    return answer(request("POST", endpoints_.epic + "/token", {basic(epicClient, epicSecret), agent(), form()}, formBody(fields)));
}

// Epic replaces the refresh token on every use, so it is saved before anything else can fail.
void EpicAuth::accept(const Json& token)
{
    const auto refresh = token["refresh_token"].text();
    if (refresh.empty()) throw AuthError("Epic Games sent an answer Ascend can't read. Try again later.");
    refresh_ = refresh;
    if (const auto name = token["displayName"].text(); !name.empty()) name_ = name;
    if (!replaceFile(file_, protect("{\"refresh_token\": " + jsonText(refresh_) + ", \"name\": " + jsonText(name_) + "}")))
        throw DiskError("the login couldn't be kept");
    access_ = token["access_token"].text();
    accessEnds_ = now_() + static_cast<long long>(token["expires_in"].real());
    session_ = {};
}

void EpicAuth::forget()
{
    refresh_.clear();
    name_.clear();
    dropSession();
    std::error_code error;
    fs::remove(file_, error);
}

Json EpicAuth::answer(const Response& response)
{
    const auto body = readJson(response.body).value_or(Json{});
    if (response.ok() && body.object()) return body;
    auto code = body["errorCode"].text(), message = body["errorMessage"].text();
    if (code.empty()) code = body["error"].text();
    if (message.empty()) message = body["error_description"].text();
    log_("Epic answered " + std::to_string(response.status) + " " + code); // Never the body: it can hold tokens.
    if (code.find("authorization_code") != std::string::npos) throw AuthError("That key was already used or ran out. Get a new one.", code);
    throw AuthError(message.empty() ? "Epic Games answered with error " + std::to_string(response.status) + ". Try again later." : message, code);
}

// ---- Rocket League ----------------------------------------------------------------------

std::string signBody(std::string_view body)
{
    const std::string message = "-" + std::string{body};
    UCHAR hash[32]{};
    BCryptHash(BCRYPT_HMAC_SHA256_ALG_HANDLE, reinterpret_cast<PUCHAR>(const_cast<char*>(signingKey)), 32,
        reinterpret_cast<PUCHAR>(const_cast<char*>(message.data())), static_cast<ULONG>(message.size()), hash, sizeof(hash));
    return base64({reinterpret_cast<const char*>(hash), sizeof(hash)});
}

// CRC-32, not reflected, of the version in UTF-16.
int buildId(std::string_view version)
{
    std::uint32_t crc = 0xFFFFFFFF;
    const auto add = [&crc](unsigned char byte) {
        crc ^= static_cast<std::uint32_t>(byte) << 24;
        for (int bit = 0; bit < 8; ++bit) crc = crc & 0x80000000 ? crc << 1 ^ 0x04C11DB7 : crc << 1;
    };
    for (const char c : version) {
        add(static_cast<unsigned char>(c));
        add(0);
    }
    return static_cast<int>(crc ^ 0xFFFFFFFF);
}

std::optional<GameVersion> parseVersions(const std::string& source)
{
    const auto find = [&source](const char* name, const char* value) {
        std::smatch found;
        const std::regex pattern(std::string{"(?:^|\\n)\\s*(?:const\\s+)?"} + name + "\\s*=\\s*\"(" + value + ")\"");
        return std::regex_search(source, found, pattern) ? found[1].str() : std::string{};
    };
    GameVersion out{find("gameVersion", "\\d+\\.\\d+\\.\\d+"), find("featureSet", "\\w+"), find("buildSecret", "[0-9a-fA-F]+")};
    if (out.version.empty() || out.features.empty() || out.secret.empty()) return std::nullopt;
    return out;
}

History::History(fs::path versionFile, const Endpoints& endpoints, Log log)
    : versionFile_(std::move(versionFile)), endpoints_(endpoints), log_(std::move(log)), version_(bundled)
{
    const auto kept = readJson(readFile(versionFile_));
    if (!kept) return;
    const GameVersion found{(*kept)["game_version"].text(), (*kept)["feature_set"].text(), (*kept)["build_secret"].text()};
    // Versions start with a yymmdd date. After an app update the bundled one can be the newer.
    if (!found.features.empty() && !found.secret.empty() && found.version >= version_.version) version_ = found;
}

std::unique_ptr<WebSocket> History::connect(const Session& session, std::string* name)
{
    Json login;
    try {
        login = logIn(session);
    } catch (const RefusedError& error) {
        // A game update shows up as VersionMismatch. PlatformAuthError is about the sign-in instead.
        if (error.kind == "PlatformAuthError" || !findNewerVersion()) throw;
        log_("Retrying with game version " + version_.version + " after: " + error.what());
        login = logIn(session);
    }
    if (name) *name = login["VerifiedPlayerName"].text();
    return std::make_unique<WebSocket>(login["PerConURLv2"].text(), Headers{{"PsyBuildID", std::to_string(buildId(version_.version))},
        {"User-Agent", "RL Win/" + version_.version + " gzip"}, {"PsyEnvironment", "Prod"},
        {"PsyToken", login["PsyToken"].text()}, {"PsySessionID", login["SessionID"].text()}});
}

std::map<std::string, std::map<int, int>> History::skills(const Session& session, const std::vector<std::string>& players)
{
    std::map<std::string, std::map<int, int>> out;
    if (players.empty()) return out;
    const auto socket = connect(session);
    const auto lookUp = [&](std::size_t from, std::size_t count) {
        std::string ids;
        for (std::size_t i = from; i < from + count; ++i) ids += (ids.empty() ? "" : ",") + jsonText(players[i]);
        const auto answer = ask(*socket, "Skills/GetPlayersSkills v1", "{\"PlayerIDs\":[" + ids + "]}");
        for (const auto& player : answer["Players"].items())
            for (const auto& skill : player["Skills"].items())
                if (const int tier = skill["Tier"].number(); tier > 0 && tier <= 22)
                    out[player["PlayerID"].text()][skill["Playlist"].number()] = tier;
    };
    const auto lost = [](const RefusedError& error) { return error.kind == "Timeout" || error.kind == "ConnectionClosed"; };
    constexpr std::size_t batch = 8; // The service refuses nine or more.
    for (std::size_t from = 0; from < players.size(); from += batch) {
        const auto count = std::min(batch, players.size() - from);
        try {
            lookUp(from, count);
        } catch (const RefusedError& error) {
            if (lost(error)) throw;
            // One player it won't answer for fails the whole request, so the others are asked for alone.
            for (std::size_t i = from; i < from + count; ++i)
                try {
                    lookUp(i, 1);
                } catch (const RefusedError& alone) {
                    if (lost(alone)) throw;
                }
        }
    }
    return out;
}

std::vector<Match> History::matches(const Session& session)
{
    std::string name;
    const auto socket = connect(session, &name);
    const auto answer = ask(*socket, "Matches/GetMatchHistory v1", "{\"PlayerID\":" + jsonText("Epic|" + session.account + "|0") + "}");
    const auto& entries = answer["Matches"].items();
    std::set<int> ranked;
    if (std::ranges::any_of(entries, [](const Json& entry) { return !knownPlaylist(static_cast<int>(entry["Match"]["Playlist"].real(-1))); })) {
        try {
            const auto active = ask(*socket, "Playlists/GetActivePlaylists v1", "{}");
            for (const auto& item : active["RankedPlaylists"].items()) ranked.insert(item["Playlist"].number());
        } catch (const std::exception& error) {
            log_(std::string{"Couldn't look up a new playlist: "} + error.what());
        }
    }
    std::vector<Match> out;
    for (const auto& entry : entries)
        if (auto match = readMatch(entry, session.account, name, ranked)) out.push_back(std::move(*match));
    return out;
}

Json History::logIn(const Session& session)
{
    const auto token = jsonText(session.token), account = jsonText(session.account);
    const std::string body = "{\"Platform\":\"Epic\",\"PlayerName\":\"\",\"PlayerID\":" + account + ",\"Language\":\"INT\",\"AuthTicket\":" + token
        + ",\"BuildRegion\":\"\",\"FeatureSet\":" + jsonText(version_.features) + ",\"Device\":\"PC\",\"LocalFirstPlayerID\":"
        + jsonText("Epic|" + session.account + "|0") + ",\"bSkipAuth\":false,\"bSetAsPrimaryAccount\":true,\"EpicAuthTicket\":" + token
        + ",\"EpicAccountID\":" + account + "}";
    const auto response = request("POST", endpoints_.game + "/Auth/AuthPlayer/v2", {
        form(), {"User-Agent", "RL Win/" + version_.version + " gzip (x86_64-pc-win32) curl-7.67.0 Schannel"},
        {"PsyBuildID", std::to_string(buildId(version_.version))}, {"PsyEnvironment", "Prod"}, {"PsyRequestID", nextId()},
        {"PsySig", signBody(body)}, {"PsyBuildSecret", version_.secret}}, body);
    if (response.status != 200) throw RefusedError("HTTP " + std::to_string(response.status));
    return result(response.body);
}

Json History::ask(WebSocket& socket, const std::string& service, const std::string& body)
{
    const auto id = nextId();
    socket.send("PsyService: " + service + "\r\nPsyRequestID: " + id + "\r\nPsySig: " + signBody(body) + "\r\n\r\n" + body);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < until) { // Other messages can arrive first.
        const auto message = socket.receive();
        if (message.empty()) throw RefusedError("ConnectionClosed", "Rocket League closed the connection");
        const auto split = message.find("\r\n\r\n");
        if (split == std::string::npos) continue;
        constexpr std::string_view name = "\r\nPsyResponseID:";
        const auto headers = "\r\n" + message.substr(0, split) + "\r\n";
        const auto at = headers.find(name);
        if (at == std::string::npos) continue;
        const auto from = headers.find_first_not_of(' ', at + name.size());
        if (headers.substr(from, headers.find("\r\n", from) - from) == id) return result(std::string_view{message}.substr(split + 4));
    }
    throw RefusedError("Timeout", "No answer to " + service);
}

// Reads the three version values from the public rlapi source. Nothing about the player is sent.
bool History::findNewerVersion()
{
    try {
        const auto response = request("GET", endpoints_.versions, {{"User-Agent", "Ascend"}});
        const auto found = response.ok() ? parseVersions(response.body) : std::nullopt;
        if (!found || *found == version_) return false;
        version_ = *found;
    } catch (const NetworkError& error) {
        log_(std::string{"Couldn't look up the game version: "} + error.what());
        return false;
    }
    replaceFile(versionFile_, "{\"game_version\": " + jsonText(version_.version) + ", \"feature_set\": " + jsonText(version_.features)
        + ", \"build_secret\": " + jsonText(version_.secret) + "}");
    return true;
}

} // namespace ascend::hub
