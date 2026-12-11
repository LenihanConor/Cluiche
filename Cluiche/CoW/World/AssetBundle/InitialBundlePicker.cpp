#include "InitialBundlePicker.h"

namespace CoW {

std::string InitialBundlePicker::Pick(SessionHint& hint, const std::string& stageWorldBundle, const std::string& defaultWorld)
{
    SessionHintData data;
    if (hint.ReadFresh(data)) return data.bundle;
    if (stageWorldBundle == "@default") return defaultWorld;
    return stageWorldBundle;
}

} // namespace CoW
