////////////////////////////////////////////////////////////////////////////////
// Filename: PaletteIndex.cpp
// Description: Palette snapshot, search and action resolution.
// Feature spec: docs/specs/applications/dia/systems/diadebugdomain/panel-palette.md
////////////////////////////////////////////////////////////////////////////////
#include <DiaVisualDebugger/Console/PaletteIndex.h>

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Console/FuzzyMatcher.h>
#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaObservation/Log/DiaLog.h>

#include <algorithm>
#include <cstring>
#include <cctype>
#include <string>

namespace Dia
{
	namespace VisualDebugger
	{
		namespace Console
		{
			namespace
			{
				const int kMaxCommands = 256;
				const int kMaxDomains = 256;
				const int kCapacity = kMaxCommands + kMaxDomains;

				void CopyStr(char* dst, unsigned size, const char* src)
				{
					if (!src) src = "";
					std::strncpy(dst, src, size - 1);
					dst[size - 1] = '\0';
				}

				int CompareNoCase(const char* a, const char* b)
				{
					for (; *a && *b; ++a, ++b)
					{
						const int ca = std::tolower(static_cast<unsigned char>(*a));
						const int cb = std::tolower(static_cast<unsigned char>(*b));
						if (ca != cb) return ca < cb ? -1 : 1;
					}
					return (*a ? 1 : 0) - (*b ? 1 : 0);
				}

				struct Scored
				{
					int index;
					int nameRank;	// MatchRank of name, 0 if none
					int otherRank;	// best MatchRank of description/category (Contains or better)
				};
			}

			struct PaletteIndex::SimBlock
			{
				Dia::DebugServer::SimHelpStored help;
				Dia::API::ValueParam params[Dia::DebugServer::kSimHelpMaxParams];
			};

			namespace { const unsigned kMaxSimBlocks = 32; }	// the sim host's name cap

			PaletteIndex::PaletteIndex() : mItems(new PaletteItem[kCapacity]), mCount(0), mSim(nullptr), mSimBlocks(nullptr) {}

			PaletteIndex::~PaletteIndex() { delete[] mItems; delete[] mSimBlocks; }

			void PaletteIndex::SetSimHostedCatalogue(const Dia::DebugServer::ISimHostedCatalogue* catalogue)
			{
				mSim = catalogue;
			}

			const Dia::API::ValueParam* PaletteIndex::OwnParams(const Dia::API::ValueParam* src, unsigned count)
			{
				if (src == nullptr || count == 0)
					return nullptr;

				mOwnedParams.emplace_back();
				OwnedParams& block = mOwnedParams.back();
				block.strings.reserve(static_cast<size_t>(count) * 5);	// name, type, description, unit, enumValues
				block.params.reserve(count);

				auto own = [&block](const char* s) -> const char*
				{
					if (s == nullptr)
						return nullptr;
					block.strings.emplace_back(s);
					return block.strings.back().c_str();
				};

				for (unsigned i = 0; i < count; ++i)
				{
					Dia::API::ValueParam p = src[i];	// scalars (required, hasRange, min, max) copy as-is
					p.name = own(src[i].name);
					p.type = own(src[i].type);
					p.description = own(src[i].description);
					p.unit = own(src[i].unit);
					p.enumValues = own(src[i].enumValues);
					block.params.push_back(p);
				}
				return block.params.data();
			}

			void PaletteIndex::AddCommands()
			{
				mOwnedParams.clear();	// items from the previous Build are dropped with mCount = 0 by the caller
				Dia::Core::Containers::DynamicArrayC<Dia::API::CommandInfo, 256> infos;
				Dia::API::ListCommandInfos(infos);
				for (int i = 0; i < static_cast<int>(infos.Size()) && mCount < kMaxCommands; ++i)
				{
					PaletteItem& it = mItems[mCount++];
					std::memset(&it, 0, sizeof(it));
					it.type = PaletteItemType::Command;
					CopyStr(it.name, sizeof(it.name), infos[i].name.AsChar());
					CopyStr(it.description, sizeof(it.description), infos[i].meta.description);
					CopyStr(it.category, sizeof(it.category), infos[i].meta.category);
					CopyStr(it.example, sizeof(it.example), infos[i].example);
					it.params = OwnParams(infos[i].meta.params, infos[i].meta.paramCount);
					it.paramCount = it.params != nullptr ? infos[i].meta.paramCount : 0;
				}
				AddSimHostedCommands(infos);
			}

			void PaletteIndex::AddSimHostedCommands(const Dia::Core::Containers::DynamicArrayC<Dia::API::CommandInfo, 256>& apiInfos)
			{
				if (mSim == nullptr)
					return;
				unsigned block = 0;
				for (uint32_t s = 0; s < mSim->SimHostedCount() && mCount < kMaxCommands && block < kMaxSimBlocks; ++s)
				{
					Dia::DebugServer::SimHostedEntryView view;
					if (!mSim->GetSimHostedEntry(s, view) || view.help == nullptr)
						continue;
					const char* name = view.name.AsChar();

					bool duplicate = false;
					for (unsigned i = 0; i < apiInfos.Size() && !duplicate; ++i)
						duplicate = (apiInfos[i].name == view.name);
					if (duplicate)
					{
						DIA_LOG_WARNING("Debug", "Palette: '%s' is both a DiaAPI command and sim-hosted; listing the Main-hosted entry only", name);
						continue;
					}

					if (mSimBlocks == nullptr)
						mSimBlocks = new SimBlock[kMaxSimBlocks];
					SimBlock& b = mSimBlocks[block++];
					b.help = *view.help;	// own the strings: the catalogue may change before this snapshot is dropped
					const uint32_t paramCount = Dia::DebugServer::SimHelpToParams(b.help, b.params);

					PaletteItem& it = mItems[mCount++];
					std::memset(&it, 0, sizeof(it));
					it.type = PaletteItemType::Command;
					CopyStr(it.name, sizeof(it.name), name);
					CopyStr(it.description, sizeof(it.description), b.help.description);
					CopyStr(it.category, sizeof(it.category), b.help.category);
					it.params = paramCount > 0 ? b.params : nullptr;
					it.paramCount = paramCount;
				}
			}

			void PaletteIndex::AddDomain(const char* name, const char* description, const char* category, const char* domainId)
			{
				PaletteItem& it = mItems[mCount++];
				std::memset(&it, 0, sizeof(it));
				it.type = PaletteItemType::Domain;
				CopyStr(it.name, sizeof(it.name), name);
				CopyStr(it.description, sizeof(it.description), description);
				CopyStr(it.category, sizeof(it.category), category);
				CopyStr(it.domainId, sizeof(it.domainId), domainId);
			}

			void PaletteIndex::Build(const DiaDebugDomainRegistry& domains)
			{
				mCount = 0;
				AddCommands();

				int domainCount = 0;
				domains.VisitAll([&](IDebugDomain& d)
				{
					if (domainCount >= kMaxDomains) return;
					++domainCount;
					AddDomain(d.GetDisplayName(), d.GetDescription(), d.GetGroup().AsChar(), d.GetDomainId().AsChar());
				});
			}

			void PaletteIndex::Build(const Json::Value& domainStatesRoot)
			{
				mCount = 0;
				AddCommands();

				if (!domainStatesRoot.isObject())
					return;

				int domainCount = 0;
				for (const std::string& key : domainStatesRoot.getMemberNames())
				{
					const Json::Value& d = domainStatesRoot[key];
					if (!d.isObject() || domainCount >= kMaxDomains)
						continue;
					++domainCount;
					auto text = [&d](const char* member) { return d.isMember(member) && d[member].isString() ? d[member].asCString() : ""; };
					AddDomain(d.isMember("_displayName") && d["_displayName"].isString() ? d["_displayName"].asCString() : key.c_str(),
							  text("_description"), text("_group"), text("_id"));
				}
			}

			int PaletteIndex::Search(const char* query, int typeFilterMask,
									 Dia::Core::Containers::DynamicArrayC<int, 50>& out) const
			{
				out.RemoveAll();
				if (!query) query = "";

				Scored scored[kCapacity];
				int n = 0;
				for (int i = 0; i < mCount; ++i)
				{
					const PaletteItem& it = mItems[i];
					const int bit = it.type == PaletteItemType::Command ? kTypeCommands : kTypeDomains;
					if ((typeFilterMask & bit) == 0) continue;

					int nameRank = static_cast<int>(FuzzyMatcher::Match(query, it.name, nullptr, 0));
					int otherRank = 0;
					if (nameRank == 0)
					{
						const int d = static_cast<int>(FuzzyMatcher::Match(query, it.description, nullptr, 0));
						const int c = static_cast<int>(FuzzyMatcher::Match(query, it.category, nullptr, 0));
						otherRank = std::max(d, c);
						if (otherRank < static_cast<int>(MatchRank::Contains)) continue;
					}
					scored[n++] = Scored{ i, nameRank, otherRank };
				}

				std::stable_sort(scored, scored + n, [this](const Scored& a, const Scored& b)
				{
					if (a.nameRank != b.nameRank) return a.nameRank > b.nameRank;
					if (a.otherRank != b.otherRank) return a.otherRank > b.otherRank;
					return CompareNoCase(mItems[a.index].name, mItems[b.index].name) < 0;
				});

				for (int i = 0; i < n && i < kMaxResults; ++i)
				{
					out.Add(scored[i].index);
				}
				return n;
			}

			const PaletteItem& PaletteIndex::GetItem(int index) const { return mItems[index]; }

			int PaletteIndex::GetItemCount() const { return mCount; }

			int PaletteIndex::CountByType(PaletteItemType type) const
			{
				int c = 0;
				for (int i = 0; i < mCount; ++i)
				{
					if (mItems[i].type == type) ++c;
				}
				return c;
			}

			PaletteAction ResolvePaletteAction(const PaletteItem& item)
			{
				PaletteAction a;
				std::memset(&a, 0, sizeof(a));
				if (item.type == PaletteItemType::Domain)
				{
					a.kind = PaletteAction::RevealDomain;
					// The panel page keys domain cards by display name (the panel JSON is rooted at
					// GetDisplayName()), which differs from GetDomainId() for some domains (e.g.
					// "MessageBus" vs "Message Bus"). Reveal by the key the page actually uses.
					CopyStr(a.text, sizeof(a.text), item.name);
					return a;
				}

				a.kind = PaletteAction::FillConsole;
				CopyStr(a.text, sizeof(a.text), item.name);
				const size_t nameLen = std::strlen(item.name);
				if (item.example[0] != '\0' && std::strncmp(item.example, item.name, nameLen) == 0)
				{
					const char* rest = item.example + nameLen;
					if (*rest == ' ')
					{
						while (*rest == ' ') ++rest;
						if (*rest != 0)
						{
							std::strncat(a.text, " ", sizeof(a.text) - std::strlen(a.text) - 1);
							std::strncat(a.text, rest, sizeof(a.text) - std::strlen(a.text) - 1);
						}
					}
				}
				return a;
			}
		}
	}
}

#endif // DIA_DEBUG
