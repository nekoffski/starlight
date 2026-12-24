#include "RenderPreferences.hh"

#include <gtest/gtest.h>

#include <QSettings>
#include <QTemporaryDir>
#include <QVariant>
#include <QVariantMap>
#include <limits>

namespace sl::editor {
namespace {

TEST(RenderPreferences, RoundTripsInactiveValuesByProjectRoot) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QString file = directory.filePath("editor.ini");
    const auto first = directory.filePath("a/Same");
    const auto second = directory.filePath("b/Same");
    const RenderSettings edited{
        .hdrEnabled = false,
        .exposure = 1.25f,
        .bloomEnabled = true,
        .bloomStrength = 0.3f,
        .shadowsEnabled = false,
        .directionalResolution = 512,
        .shadowDistance = 7.0f,
        .casterReach = 0.0f,
        .pointShadowsEnabled = false,
        .pointResolution = 1024,
        .pointReceiverBias = 0.0f,
        .boundingBoxesEnabled = true
    };
    {
        QSettings storage{file, QSettings::IniFormat};
        RenderPreferences preferences{storage, first};
        EXPECT_EQ(preferences.load(), RenderSettings{});
        EXPECT_TRUE(preferences.warning().isEmpty());
        preferences.save(edited);
        EXPECT_TRUE(preferences.warning().isEmpty());
        EXPECT_EQ(storage.allKeys().size(), 1);
    }
    {
        QSettings storage{file, QSettings::IniFormat};
        RenderPreferences preferences{storage, first};
        EXPECT_EQ(preferences.load(), edited);
        EXPECT_TRUE(preferences.warning().isEmpty());
        RenderPreferences other{storage, second};
        EXPECT_EQ(other.load(), RenderSettings{});
        EXPECT_TRUE(other.warning().isEmpty());
    }
}

TEST(
    RenderPreferences, UsesDefaultsForMissingFieldsAndRejectsMalformedRecords
) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    QSettings storage{directory.filePath("editor.ini"), QSettings::IniFormat};
    RenderPreferences preferences{storage, directory.filePath("project")};
    preferences.save({});
    ASSERT_EQ(storage.allKeys().size(), 1);
    const auto key = storage.allKeys().front();
    storage.setValue(key, QVariantMap{{"exposure", 2.0}});
    auto expected = RenderSettings{};
    expected.exposure = 2.0f;
    EXPECT_EQ(preferences.load(), expected);

    for (const QVariant& invalid :
         {QVariant{"invalid"},
          QVariant{QVariantMap{{"hdrEnabled", "true"}, {"exposure", 2.0}}},
          QVariant{QVariantMap{{"exposure", 16.0000001}}},
          QVariant{
              QVariantMap{{"exposure", std::numeric_limits<double>::infinity()}}
          },
          QVariant{QVariantMap{{"pointResolution", -512}}},
          QVariant{QVariantMap{{"pointResolution", 4294967808ULL}}},
          QVariant{QVariantMap{{"directionalResolution", 1024.5}}},
          QVariant{QVariantMap{{"bloomStrength", -0.01}}},
          QVariant{QVariantMap{{"shadowDistance", 0.0}}}}) {
        storage.setValue(key, invalid);
        EXPECT_EQ(preferences.load(), RenderSettings{});
        EXPECT_FALSE(preferences.warning().isEmpty());
        EXPECT_EQ(storage.value(key), invalid);
    }
}

#ifdef Q_OS_MACOS
TEST(RenderPreferences, RestoresNativeFloatRecordsAndWritesDoubles) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    QSettings storage{
        directory.filePath("render.plist"), QSettings::NativeFormat
    };
    RenderPreferences preferences{storage, directory.filePath("project")};
    preferences.save({});
    ASSERT_EQ(storage.allKeys().size(), 1);
    const auto key = storage.allKeys().front();
    auto fields = storage.value(key).toMap();
    fields["exposure"] = QStringLiteral("1.5");
    fields["shadowDistance"] = QStringLiteral("11");
    fields["boundingBoxesEnabled"] = true;
    storage.setValue(key, fields);

    const auto restored = preferences.load();
    EXPECT_TRUE(restored.boundingBoxesEnabled);
    EXPECT_FLOAT_EQ(restored.exposure, 1.5f);
    EXPECT_TRUE(preferences.warning().isEmpty());

    preferences.save(restored);
    fields = storage.value(key).toMap();
    EXPECT_EQ(fields["exposure"].typeId(), QMetaType::Double);
    EXPECT_EQ(fields["shadowDistance"].typeId(), QMetaType::Double);
    EXPECT_EQ(preferences.load(), restored);

    fields["exposure"] = QStringLiteral("invalid");
    storage.setValue(key, fields);
    EXPECT_EQ(preferences.load(), RenderSettings{});
    EXPECT_FALSE(preferences.warning().isEmpty());
}
#endif

TEST(RenderPreferences, WarnsWhenStorageCannotWrite) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    QSettings storage{directory.path(), QSettings::IniFormat};
    RenderPreferences preferences{storage, directory.filePath("project")};
    preferences.save(RenderSettings{.exposure = 2.0f});
    EXPECT_TRUE(preferences.warning().contains("session-only"));
}

}  // namespace
}  // namespace sl::editor
