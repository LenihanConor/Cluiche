// Definition of the DiaEntityTesting::TestDescribedComponent fixture (serialization, registration, field attributes).
// Compiled into each test exe that registers or reads it. Its header is TestDescribedComponent.h beside this file.
#include <cstddef>
#include <cstring>
#include <new>
#include <DiaEntity/Testing/TestDescribedComponent.h>
#include <DiaEntity/ComponentTypeDesc.h>
#include <DiaCore/Reflect/FieldAttributes.h>

using namespace Dia::Entity;
using DiaEntityTesting::TestDescribedComponent;
using DiaEntityTesting::TestDescribedNested;

// Nested serialize must live in the type's namespace so ADL finds it from the archive.
namespace DiaEntityTesting {
DIA_SERIALIZE(TestDescribedNested, 1)
    DIA_FIELD(gain)
    DIA_FIELD(count)
DIA_SERIALIZE_END

DIA_SERIALIZE(TestDescribedComponent, TestDescribedComponent::kVersion)
    DIA_FIELD(speed)
    DIA_FIELD(hitPoints)
    DIA_FIELD(active)
    DIA_FIELD(tag)
    DIA_FIELD(nested)
    DIA_FIELD(armor)
DIA_SERIALIZE_END

#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif

static Dia::Entity::FieldDesc s_TestDescribedComponent_fields[] = {
    DIA_FIELD_ENTRY(float,   speed,     TestDescribedComponent)
    DIA_FIELD_ENTRY(int32_t, hitPoints, TestDescribedComponent)
    DIA_FIELD_ENTRY(bool,    active,    TestDescribedComponent)
    DIA_FIELD_ENTRY(Dia::Core::StringCRC, tag, TestDescribedComponent)
    DIA_FIELD_ENTRY(TestDescribedNested,  nested, TestDescribedComponent)
    DIA_FIELD_ENTRY(float,   armor,     TestDescribedComponent)
};

#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

DIA_COMPONENT_REGISTER(TestDescribedComponent, "test-described-component", false, false,
    s_TestDescribedComponent_fields, DIA_ARRAY_COUNT(s_TestDescribedComponent_fields),
    nullptr, 0,
    nullptr, 0)

// Field attributes (keyed by class name + member name).
DIA_ATTR_DESCRIBE(TestDescribedComponent, speed, "Speed", "m/s", "Movement speed")
DIA_ATTR_DESCRIBE_HINT(TestDescribedComponent, hitPoints, "Hit Points", nullptr, "Starting health", "Whole numbers only")
DIA_ATTR_DESCRIBE(TestDescribedComponent, nested, "Nested", nullptr, "Nested value struct")
DIA_ATTR_RANGE(TestDescribedComponent, speed, 0.0f, 20.0f)
DIA_ATTR_RANGE(TestDescribedComponent, hitPoints, 1, 100)
DIA_ATTR_RANGE(TestDescribedComponent, armor, -1.0f, 5.0f)

} // namespace DiaEntityTesting
