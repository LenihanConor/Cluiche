#include "TestWorldRecipes.h"

namespace CoW {

namespace {
    namespace Bake = Draoi::HexWorld::SimRunner::Bake;
    using Dia::Core::StringCRC;

    constexpr unsigned kRecipeCount = 2;

    const char* const kNames[kRecipeCount] = { "coast_range", "dry_interior" };

    struct Table
    {
        Bake::Recipe recipes[kRecipeCount];

        Table()
        {
            // Display names match the shipped Global/Worlds/*.cowworld bundles.
            Bake::Recipe& coast = recipes[0];
            coast.id          = StringCRC("coast_range");
            coast.displayName = "Coast Range";
            coast.preset      = "highlands";
            coast.seed        = 7;
            coast.size        = Bake::kRecipeSizeSmall;
            Bake::AddPrecheck(coast, Bake::kOceanPresent);
            Bake::AddPrecheck(coast, Bake::kCoastBand);
            Bake::AddPrecheck(coast, Bake::kRidgeCrossesWind);
            Bake::AddPrecheck(coast, Bake::kLowlandsDownstream);

            Bake::Recipe& dry = recipes[1];
            dry.id          = StringCRC("dry_interior");
            dry.displayName = "Dry Interior";
            dry.preset      = "continental";
            dry.seed        = 11;
            dry.size        = Bake::kRecipeSizeSmall;
            Bake::AddPrecheck(dry, Bake::kInteriorFarFromWater);
        }
    };

    const Table& GetTable()
    {
        static const Table table;
        return table;
    }
}

unsigned TestWorldRecipeCount() { return kRecipeCount; }

const Draoi::HexWorld::SimRunner::Bake::Recipe& TestWorldRecipeAt(unsigned index)
{
    return GetTable().recipes[index < kRecipeCount ? index : 0];
}

const Draoi::HexWorld::SimRunner::Bake::Recipe* FindTestWorldRecipe(const std::string& id)
{
    if (id.empty()) return nullptr;
    const Dia::Core::StringCRC crc(id.c_str());
    for (unsigned i = 0; i < kRecipeCount; ++i)
        if (GetTable().recipes[i].id == crc) return &GetTable().recipes[i];
    return nullptr;
}

const char* TestWorldRecipeName(unsigned index) { return kNames[index < kRecipeCount ? index : 0]; }

std::string TestWorldRecipeIds()
{
    std::string out;
    for (unsigned i = 0; i < kRecipeCount; ++i)
    {
        if (i != 0) out += ", ";
        out += kNames[i];
    }
    return out;
}

} // namespace CoW
