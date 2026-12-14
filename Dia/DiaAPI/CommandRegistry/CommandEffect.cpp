#include <DiaAPI/CommandRegistry/CommandEffect.h>

namespace Dia
{
	namespace API
	{
		const char* CommandEffectToString(CommandEffect e)
		{
			switch (e)
			{
			case CommandEffect::kObserve:     return "observe";
			case CommandEffect::kControl:     return "control";
			case CommandEffect::kDestructive: return "destructive";
			case CommandEffect::kUnspecified:
			default:                          return "unspecified";
			}
		}
	} // namespace API
} // namespace Dia
