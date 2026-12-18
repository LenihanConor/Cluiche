#pragma once
// The shipped shared test-world recipes (CoW content: which worlds exist and which prechecks each must pass).
// The library types (Recipe, prechecks) are Draoi; the table is data and stays here (bake-test-worlds spec, AC 1).
#include <DraoiHexWorldSimRunner/Bake/Recipe.h>

#include <string>

namespace CoW {

// Number of shipped recipes (coast_range, dry_interior).
unsigned TestWorldRecipeCount();
// Recipe by index (0 <= index < TestWorldRecipeCount()).
const Draoi::HexWorld::SimRunner::Bake::Recipe& TestWorldRecipeAt(unsigned index);
// Plain-text id of recipe `index` (the same name the recipe's StringCRC id hashes).
const char* TestWorldRecipeName(unsigned index);
// Recipe by id, or nullptr when the id is not shipped.
const Draoi::HexWorld::SimRunner::Bake::Recipe* FindTestWorldRecipe(const std::string& id);
// "coast_range, dry_interior" (for refusal text).
std::string TestWorldRecipeIds();

} // namespace CoW
