#include <gtest/gtest.h>
#include <DiaEditor/EditorActions/EditorActionManifest.h>
#include <DiaCore/CRC/StringCRC.h>

using namespace Dia::Editor;
using namespace Dia::Core;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

namespace
{
    EditorActionEntry MakeEntry(const char* name, const char* owner = "OwnerA")
    {
        EditorActionEntry entry;
        entry.name  = StringCRC(name);
        entry.meta.owner = owner;
        entry.dispatchThread = DispatchThread::kMainThread;
        return entry;
    }
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

TEST(EditorActionManifest, AddAndGetCount)
{
    EditorActionManifest manifest;
    manifest.Add(MakeEntry("project.open_path"));
    manifest.Add(MakeEntry("project.close"));

    EXPECT_EQ(manifest.GetCount(), 2u);
}

TEST(EditorActionManifest, FindByName_Found)
{
    EditorActionManifest manifest;
    manifest.Add(MakeEntry("project.open_path"));

    const EditorActionEntry* result = manifest.FindByName(StringCRC("project.open_path"));

    ASSERT_NE(result, nullptr);
    EXPECT_TRUE(result->name == StringCRC("project.open_path"));
}

TEST(EditorActionManifest, FindByName_NotFound)
{
    EditorActionManifest manifest;
    manifest.Add(MakeEntry("project.open_path"));

    const EditorActionEntry* result = manifest.FindByName(StringCRC("unknown"));

    EXPECT_EQ(result, nullptr);
}

TEST(EditorActionManifest, RemoveByOwner)
{
    EditorActionManifest manifest;
    manifest.Add(MakeEntry("action.a1", "A"));
    manifest.Add(MakeEntry("action.a2", "A"));
    manifest.Add(MakeEntry("action.b1", "B"));

    manifest.RemoveByOwner(StringCRC("A"));

    EXPECT_EQ(manifest.GetCount(), 1u);

    const EditorActionEntry* remaining = manifest.FindByName(StringCRC("action.b1"));
    ASSERT_NE(remaining, nullptr);
    EXPECT_STREQ(remaining->meta.owner, "B");
}

TEST(EditorActionManifest, GetAt)
{
    EditorActionManifest manifest;
    manifest.Add(MakeEntry("plugin.reload"));

    const EditorActionEntry& entry = manifest.GetAt(0);

    EXPECT_TRUE(entry.name == StringCRC("plugin.reload"));
}

TEST(EditorActionManifest, EntryCopy_GetMetaPointsIntoCopyNotSource)
{
    EditorActionEntry* source = new EditorActionEntry();
    source->name = StringCRC("copy.test");
    source->meta.effect = Dia::API::CommandEffect::kControl;
    EditorActionParam p;
    p.name = "x"; p.type = "string"; p.required = true;
    source->params.params.Add(p);

    EditorActionEntry copy = *source;
    delete source;   // source storage gone; copy must stay valid

    const CommandMeta m = copy.GetMeta();
    ASSERT_EQ(m.paramCount, 1u);
    EXPECT_EQ(m.params, &copy.params.params[0u]);
    EXPECT_STREQ(m.params[0].name, "x");
    EXPECT_EQ(m.effect, Dia::API::CommandEffect::kControl);

    EditorActionEntry assigned;
    assigned = copy;
    EXPECT_EQ(assigned.GetMeta().params, &assigned.params.params[0u]);
    EXPECT_NE(assigned.GetMeta().params, copy.GetMeta().params);
}

TEST(EditorActionManifest, GetMeta_NoParams_NullPointer)
{
    EditorActionEntry entry = MakeEntry("empty.params");
    const CommandMeta m = entry.GetMeta();
    EXPECT_EQ(m.paramCount, 0u);
    EXPECT_EQ(m.params, nullptr);
}
