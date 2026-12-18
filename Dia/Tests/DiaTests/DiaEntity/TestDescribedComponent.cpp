#include <gtest/gtest.h>
#include <cstddef>
#include <cstring>
#include <new>
#include <DiaEntity/Testing/TestDescribedComponent.h>
#include <DiaEntity/ComponentTypeDesc.h>
#include <DiaCore/Reflect/FieldAttributes.h>

using namespace Dia::Entity;
using DiaEntityTesting::TestDescribedComponent;
using DiaEntityTesting::TestDescribedNested;

// ============================================================
// ConstructDefault
// ============================================================

TEST(DiaEntityConstructDefault, MacroRegisteredComponentHasConstructDefault) {
    EXPECT_NE(TestDescribedComponent::GetDesc().constructDefault, nullptr);
}

TEST(DiaEntityConstructDefault, ConstructedInstanceCarriesFieldDefaultsNotZero) {
    const ComponentTypeDesc& desc = TestDescribedComponent::GetDesc();
    ASSERT_NE(desc.constructDefault, nullptr);

    alignas(std::max_align_t) unsigned char buffer[256];
    ASSERT_LE(desc.size, sizeof(buffer));
    std::memset(buffer, 0, sizeof(buffer));
    desc.constructDefault(buffer);
    IComponent* comp = reinterpret_cast<IComponent*>(buffer);

    Json::Value out;
    desc.saveToJson(comp, out);
    comp->~IComponent();

    EXPECT_FLOAT_EQ(out["speed"].asFloat(), 3.5f);
    EXPECT_EQ(out["hitPoints"].asInt(), 7);
    EXPECT_TRUE(out["active"].asBool());
    EXPECT_FLOAT_EQ(out["nested"]["gain"].asFloat(), 2.0f);
    EXPECT_EQ(out["nested"]["count"].asInt(), 4);
    EXPECT_TRUE(out.isMember("tag"));
}

TEST(DiaEntityConstructDefault, HandBuiltDescWithoutConstructDefaultReportsNone) {
    ComponentTypeDesc desc {
        Dia::Core::StringCRC("hand-built"), "HandBuilt", 0u, 0u, 1u, 0u,
        nullptr, 0u, nullptr, 0u, nullptr, 0u, nullptr, nullptr
    };
    EXPECT_EQ(desc.constructDefault, nullptr);
    EXPECT_EQ(desc.description, nullptr);
}
