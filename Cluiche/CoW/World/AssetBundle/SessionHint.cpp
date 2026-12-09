#include "SessionHint.h"

#include <DiaCore/Json/external/json/json.h>

#include <utility>

namespace CoW {

SessionHint::SessionHint(ISessionFiles& files, Clock clock, Log log, std::string path)
    : mFiles(files), mClock(std::move(clock)), mLog(std::move(log)), mPath(std::move(path)) {}

bool SessionHint::Write(const std::string& bundle, const std::string& fromStage)
{
    Json::Value v(Json::objectValue);
    v["bundle"] = bundle;
    v["from_stage"] = fromStage;
    v["written_at"] = mClock ? mClock() : 0.0;
    Json::StreamWriterBuilder b;
    b["indentation"] = "  ";
    const bool ok = mFiles.Write(mPath, Json::writeString(b, v));
    if (!ok && mLog) mLog(true, "cannot write session hint '" + mPath + "'");
    return ok;
}

bool SessionHint::ReadFresh(SessionHintData& out)
{
    std::string text;
    if (!mFiles.Read(mPath, text)) return false;   // absent: nothing to do

    // From here the file exists; every path deletes it.
    mFiles.Remove(mPath);

    Json::Value v;
    Json::Reader reader;
    if (!reader.parse(text, v) || !v.isObject() || !v["bundle"].isString() || v["bundle"].asString().empty()
        || !v["from_stage"].isString() || !v["written_at"].isNumeric())
    {
        if (mLog) mLog(true, "session hint '" + mPath + "' is unreadable: ignored and deleted");
        return false;
    }
    const double age = (mClock ? mClock() : 0.0) - v["written_at"].asDouble();
    if (age < 0.0 || age > kSessionHintMaxAgeSeconds) return false;

    out.bundle = v["bundle"].asString();
    out.fromStage = v["from_stage"].asString();
    return true;
}

} // namespace CoW
