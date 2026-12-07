#pragma once
#include <functional>
#include <string>

namespace CoW {

inline constexpr const char* kSessionHintPath = "out/CoW/session/next_bundle.json";
inline constexpr double kSessionHintMaxAgeSeconds = 60.0;

// File seam for the session hint.
class ISessionFiles
{
public:
    virtual ~ISessionFiles() = default;
    virtual bool Read(const std::string& path, std::string& text) = 0;
    virtual bool Write(const std::string& path, const std::string& text) = 0;
    virtual bool Remove(const std::string& path) = 0;
};

struct SessionHintData
{
    std::string bundle;
    std::string fromStage;
};

// Read-and-delete / write of out/CoW/session/next_bundle.json = {bundle, from_stage, written_at}.
class SessionHint
{
public:
    using Clock = std::function<double()>;                       // seconds since epoch
    using Log = std::function<void(bool warning, const std::string&)>;

    SessionHint(ISessionFiles& files, Clock clock, Log log = {}, std::string path = kSessionHintPath);

    bool Write(const std::string& bundle, const std::string& fromStage);
    // True and fills `out` for a fresh hint (and deletes it). Absent: false. Unreadable, bad JSON, wrong
    // types, older than 60 s or written in the future: deleted unread/unused, false.
    bool ReadFresh(SessionHintData& out);

private:
    ISessionFiles& mFiles;
    Clock mClock;
    Log mLog;
    std::string mPath;
};

} // namespace CoW
