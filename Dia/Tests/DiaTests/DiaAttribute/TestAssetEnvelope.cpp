#include <gtest/gtest.h>

#include <DiaAttribute/AssetEnvelope.h>
#include <DiaAttribute/Testing/EnvelopeTestHelpers.h>

using namespace Dia::Attribute;

namespace
{
    EnvelopeSpec Spec() { return EnvelopeSpec{ Dia::Core::StringCRC("test.format"), 2 }; }
    EnvelopeResult Check(const char* json) { return CheckEnvelope(ParseJsonLiteral(json), Spec()); }
}

TEST(AssetEnvelope, CurrentVersionIsOk)
{
    const EnvelopeResult r = Check(R"({"format":"test.format","version":2})");
    EXPECT_EQ(r.status, EnvelopeStatus::Ok);
    EXPECT_EQ(r.fileVersion, 2);
    EXPECT_TRUE(EnvelopeLoads(r.status));
    EXPECT_NE(r.message, nullptr);
}

TEST(AssetEnvelope, OlderVersionLoads)
{
    const EnvelopeResult r = Check(R"({"format":"test.format","version":1})");
    EXPECT_EQ(r.status, EnvelopeStatus::Older);
    EXPECT_EQ(r.fileVersion, 1);
    EXPECT_TRUE(EnvelopeLoads(r.status));
}

TEST(AssetEnvelope, NewerVersionIsTooNew)
{
    const EnvelopeResult r = Check(R"({"format":"test.format","version":3})");
    EXPECT_EQ(r.status, EnvelopeStatus::TooNew);
    EXPECT_EQ(r.fileVersion, 3);
    EXPECT_FALSE(EnvelopeLoads(r.status));
}

TEST(AssetEnvelope, MissingFormat)
{
    EXPECT_EQ(Check(R"({"version":2})").status, EnvelopeStatus::MissingFormat);
    EXPECT_EQ(Check(R"({"format":5,"version":2})").status, EnvelopeStatus::MissingFormat);
    EXPECT_EQ(Check(R"([1,2])").status, EnvelopeStatus::MissingFormat);
    EXPECT_EQ(Check(R"("text")").status, EnvelopeStatus::MissingFormat);
    EXPECT_EQ(Check("null").status, EnvelopeStatus::MissingFormat);
    EXPECT_FALSE(EnvelopeLoads(EnvelopeStatus::MissingFormat));
}

TEST(AssetEnvelope, WrongFormat)
{
    const EnvelopeResult r = Check(R"({"format":"other.format","version":2})");
    EXPECT_EQ(r.status, EnvelopeStatus::WrongFormat);
    EXPECT_FALSE(EnvelopeLoads(r.status));
}

TEST(AssetEnvelope, MissingVersion)
{
    const EnvelopeResult r = Check(R"({"format":"test.format"})");
    EXPECT_EQ(r.status, EnvelopeStatus::MissingVersion);
    EXPECT_FALSE(EnvelopeLoads(r.status));
}

TEST(AssetEnvelope, VersionAsRealIsBad)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":2.5})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelope, VersionAsStringIsBad)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":"2"})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelope, VersionAsBoolIsBad)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":true})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelope, VersionAsNullIsBad)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":null})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelope, VersionOutsideInt32IsBad)
{
    EXPECT_EQ(Check(R"({"format":"test.format","version":4294967296})").status, EnvelopeStatus::BadVersion);
    EXPECT_EQ(Check(R"({"format":"test.format","version":-4294967296})").status, EnvelopeStatus::BadVersion);
}

TEST(AssetEnvelope, OnlyOkAndOlderLoad)
{
    EXPECT_TRUE(EnvelopeLoads(EnvelopeStatus::Ok));
    EXPECT_TRUE(EnvelopeLoads(EnvelopeStatus::Older));
    EXPECT_FALSE(EnvelopeLoads(EnvelopeStatus::TooNew));
    EXPECT_FALSE(EnvelopeLoads(EnvelopeStatus::MissingFormat));
    EXPECT_FALSE(EnvelopeLoads(EnvelopeStatus::WrongFormat));
    EXPECT_FALSE(EnvelopeLoads(EnvelopeStatus::MissingVersion));
    EXPECT_FALSE(EnvelopeLoads(EnvelopeStatus::BadVersion));
}
