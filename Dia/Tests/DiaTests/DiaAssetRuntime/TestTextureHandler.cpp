#include <gtest/gtest.h>

#include <DiaAssetRuntime/Handlers/TextureHandler.h>
#include <DiaAsset/IAssetTypeHandler.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String512.h>

TEST(TextureHandlerTest, LookupTexture_UnknownAsset_ReturnsNull)
{
    Dia::AssetRuntime::TextureHandler handler;

    Dia::Core::StringCRC assetId("texture.unknown");
    EXPECT_EQ(handler.LookupTexture(assetId), nullptr);
}

TEST(TextureHandlerTest, Unload_UnknownAsset_DoesNotCrash)
{
    Dia::AssetRuntime::TextureHandler handler;

    Dia::Core::StringCRC assetId("texture.unknown");
    handler.Unload(assetId);
}

TEST(TextureHandlerTest, GetLoadedCount_Empty_ReturnsZero)
{
    Dia::AssetRuntime::TextureHandler handler;
    EXPECT_EQ(handler.GetLoadedCount(), 0u);
}

TEST(TextureHandlerTest, SequenceSource_InstalledThenCleared_Roundtrips)
{
    Dia::AssetRuntime::TextureHandler handler;
    handler.SetFrameSequenceSource([] { return Dia::Core::FrameRetireQueue::Sequences{1, 2}; });
    handler.DrainRetired(0, 10);   // nothing retired: no-op
    handler.SetFrameSequenceSource(nullptr);
    EXPECT_EQ(handler.GetRetiredCount(), 0u);
}

TEST(TextureHandlerTest, Tick_WithoutSequenceSource_LeavesNothingRetired)
{
    Dia::AssetRuntime::TextureHandler handler;
    handler.Tick();
    EXPECT_EQ(handler.GetRetiredCount(), 0u);
}
