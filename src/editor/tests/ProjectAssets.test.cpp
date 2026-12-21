#include "project/ProjectAssets.hh"

#include <gtest/gtest.h>

#include <kcore/Random.hh>
#include <kcore/io/FileSystem.hh>
#include <kcore/serialization/Json.hh>
#include <vector>

namespace sl::editor {
namespace {

class ProjectAssetsTest : public testing::Test {
   protected:
    const kc::FileSystem files;
    const kc::Path root =
        kc::Path::join(kc::Path::cwd(), kc::RandomEngine::get().uuid());
    ProjectAssets project{root};

    kc::Path path(const Str& name) const { return kc::Path::join(root, name); }
    void SetUp() override {
        ASSERT_TRUE(files.createDirectory(path("nested")));
    }
    void TearDown() override { EXPECT_TRUE(files.removeAll(root)); }
};

TEST_F(
    ProjectAssetsTest, PublishesCatalogChangesAfterCommittedRefreshAndImport
) {
    std::vector<size_t> entryCounts;
    QObject::connect(&project, &ProjectAssets::catalogChanged, &project, [&] {
        entryCounts.push_back(project.entries().size());
    });
    ASSERT_TRUE(files.writeFile(path("one.glb"), "source"));
    project.refresh();
    EXPECT_EQ(entryCounts, (std::vector<size_t>{1}));

    ASSERT_TRUE(files.writeFile(path("two.glb"), "source"));
    ASSERT_TRUE(project.importAsset(path("two.glb"), ""));
    EXPECT_EQ(entryCounts, (std::vector<size_t>{1, 2}));
}

TEST_F(ProjectAssetsTest, DiscoversWithoutDecodingAndPreservesIdentity) {
    ASSERT_TRUE(files.writeFile(path("a.glb"), "invalid"));
    ASSERT_TRUE(files.touch(path("nested/a.glb")));
    ASSERT_TRUE(files.touch(path("x.bin")));
    project.refresh();

    ASSERT_TRUE(project.issues().empty()) << project.issues().front();
    ASSERT_EQ(project.entries().size(), 2u);
    ASSERT_EQ(project.folders().size(), 1u);
    const auto id = project.entries().front().guid;
    EXPECT_NE(id, project.entries().back().guid);

    const auto metadata = path("a.glb.meta");
    const auto before = files.info(metadata);
    ASSERT_TRUE(before);
    project.refresh();
    const auto after = files.info(metadata);
    ASSERT_TRUE(after);
    EXPECT_EQ(before->modified, after->modified);

    ASSERT_TRUE(files.rename(path("a.glb"), path("b.glb")));
    ASSERT_TRUE(files.rename(metadata, path("b.glb.meta")));
    ProjectAssets reopened{root};
    reopened.refresh();
    ASSERT_TRUE(reopened.findByGuid(id));
    EXPECT_EQ(reopened.findByGuid(id)->path, "b.glb");

    ProjectAssets other{path("nested")};
    other.refresh();
    EXPECT_FALSE(other.findByGuid(id));

    ASSERT_TRUE(files.remove(path("b.glb.meta")));
    EXPECT_FALSE(reopened.resolve(id, AssetKind::model));
    EXPECT_FALSE(files.exists(path("b.glb.meta")));
    ASSERT_TRUE(files.remove(path("b.glb")));
    reopened.refresh();
    EXPECT_FALSE(reopened.findByGuid(id));
}

TEST_F(ProjectAssetsTest, ResolvesPanoramasByKindAndIdentity) {
    ASSERT_TRUE(files.writeFile(path("sky.hdr"), "undecoded"));
    ASSERT_TRUE(files.touch(path("model.glb")));
    project.refresh();

    const auto sky = project.findByPath("sky.hdr");
    const auto model = project.findByPath("model.glb");
    ASSERT_TRUE(sky && model);
    EXPECT_EQ(sky->kind, AssetKind::panorama);
    EXPECT_EQ(model->kind, AssetKind::model);
    EXPECT_TRUE(project.resolve(sky->guid, AssetKind::panorama));
    EXPECT_FALSE(project.resolve(sky->guid, AssetKind::model));
    EXPECT_FALSE(project.resolve(model->guid, AssetKind::panorama));

    ASSERT_TRUE(files.rename(path("sky.hdr"), path("nested/sky.hdr")));
    ASSERT_TRUE(
        files.rename(path("sky.hdr.meta"), path("nested/sky.hdr.meta"))
    );
    project.refresh();
    const auto moved = project.resolve(sky->guid, AssetKind::panorama);
    ASSERT_TRUE(moved);
    EXPECT_EQ(moved->str(), path("nested/sky.hdr").str());

    auto metadata = files.readFile(path("nested/sky.hdr.meta"));
    ASSERT_TRUE(metadata);
    const auto importer = metadata->find("hdr");
    ASSERT_NE(importer, Str::npos);
    metadata->replace(importer, 3, "gltf");
    ASSERT_TRUE(files.writeFile(path("nested/sky.hdr.meta"), *metadata));
    EXPECT_FALSE(project.resolve(sky->guid, AssetKind::panorama));
    project.refresh();
    EXPECT_FALSE(project.findByGuid(sky->guid));
    EXPECT_FALSE(project.issues().empty());
}

TEST_F(ProjectAssetsTest, RejectsDuplicateGuidsAcrossAssetKinds) {
    ASSERT_TRUE(files.touch(path("model.glb")));
    ASSERT_TRUE(files.touch(path("sky.hdr")));
    project.refresh();
    const auto metadata = files.readFile(path("model.glb.meta"));
    ASSERT_TRUE(metadata);
    auto json = kc::Json::parse(*metadata);
    json["importer"] = "hdr";
    ASSERT_TRUE(files.writeFile(path("sky.hdr.meta"), json.dump()));
    project.refresh();
    EXPECT_TRUE(project.entries().empty());
    EXPECT_EQ(project.issues().size(), 2u);
}

TEST_F(ProjectAssetsTest, ImportsPanoramaWithoutOverwritingFilesOrMetadata) {
    ASSERT_TRUE(files.writeFile(path("sky.hdr"), "panorama bytes"));
    ProjectAssets destination{path("nested")};
    ASSERT_TRUE(files.touch(path("unsupported.png")));
    const auto unsupported =
        destination.importAsset(path("unsupported.png"), "");
    ASSERT_FALSE(unsupported);
    EXPECT_EQ(unsupported.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_FALSE(files.exists(path("nested/unsupported.png")));

    const auto target = path("nested/sky.hdr");
    ASSERT_TRUE(files.writeFile(target + ".meta", "occupied"));
    EXPECT_FALSE(destination.importAsset(path("sky.hdr"), ""));
    EXPECT_FALSE(files.exists(target));
    EXPECT_EQ(files.readFile(target + ".meta"), "occupied");
    ASSERT_TRUE(files.remove(target + ".meta"));

    EXPECT_FALSE(destination.importAsset(path("sky.hdr"), ".."));
    const auto guid = destination.importAsset(path("sky.hdr"), "");
    ASSERT_TRUE(guid) << guid.error().message();
    EXPECT_EQ(files.readFile(target), "panorama bytes");
    EXPECT_FALSE(destination.importAsset(path("sky.hdr"), ""));
    const auto again = destination.importAsset(target, "");
    ASSERT_TRUE(again);
    EXPECT_EQ(*again, *guid);
    const auto resolved = destination.resolve(*guid, AssetKind::panorama);
    ASSERT_TRUE(resolved);
    EXPECT_EQ(resolved->str(), target.str());
}

TEST_F(ProjectAssetsTest, IsolatesConflictsAndRecovers) {
    for (auto name : {"a.glb", "b.glb", "c.gltf", "d.glb", "ok.glb"}) {
        ASSERT_TRUE(files.touch(path(name)));
    }
    ASSERT_TRUE(files.writeFile(path("c.gltf.meta"), "bad"));
    ASSERT_TRUE(files.createDirectory(path("d.glb.meta")));
    project.refresh();

    ASSERT_TRUE(files.remove(path("b.glb.meta")));
    ASSERT_TRUE(files.copyFile(path("a.glb.meta"), path("b.glb.meta")));
    ASSERT_TRUE(files.createSymlink(root.str(), path("nested/link")));
    project.refresh();
    EXPECT_EQ(project.issues().size(), 4u);
    ASSERT_EQ(project.entries().size(), 1u);
    EXPECT_EQ(project.entries().front().path, "ok.glb");

    for (auto name : {"b.glb.meta", "c.gltf.meta", "d.glb.meta"}) {
        ASSERT_TRUE(files.remove(path(name)));
    }
    project.refresh();
    EXPECT_EQ(project.entries().size(), 5u);
    EXPECT_TRUE(project.issues().empty());
}

TEST_F(ProjectAssetsTest, ImportsDependenciesWithoutOverwritingExistingFiles) {
    ASSERT_TRUE(files.createDirectory(path("source/data")));
    const auto model = path("source/sample.gltf");
    ASSERT_TRUE(files.writeFile(
        model,
        R"({"asset":{"version":"2.0"},"buffers":[{"uri":"data/b.bin","byteLength":4}],"images":[{"uri":"data/c.png"}]})"
    ));
    ProjectAssets destination{path("nested")};
    ASSERT_TRUE(files.writeFile(path("source/data/b.bin"), "123"));
    EXPECT_FALSE(destination.importAsset(model, ""));
    ASSERT_TRUE(files.writeFile(path("source/data/b.bin"), "1234"));
    EXPECT_FALSE(destination.importAsset(model, ""));
    EXPECT_FALSE(files.exists(path("nested/sample")));

    ASSERT_TRUE(files.writeFile(path("source/data/c.png"), "png"));
    const auto id = destination.importAsset(model, "");
    ASSERT_TRUE(id) << id.error().message();
    EXPECT_FALSE(destination.importAsset(model, ""));
    EXPECT_FALSE(destination.importAsset(model, ".."));

    ASSERT_TRUE(files.removeAll(path("source")));
    const auto imported = destination.resolve(*id, AssetKind::model);
    ASSERT_TRUE(imported);
    const auto buffer = files.readFile(path("nested/sample/data/b.bin"));
    const auto image = files.readFile(path("nested/sample/data/c.png"));
    ASSERT_TRUE(buffer && image);
    EXPECT_EQ(*buffer, "1234");
    EXPECT_EQ(*image, "png");

    const auto again = destination.importAsset(*imported, "");
    ASSERT_TRUE(again);
    EXPECT_EQ(*again, *id);
}

TEST_F(ProjectAssetsTest, RejectsExistingDestinationsBeforeParsing) {
    const auto model = path("occupied.gltf");
    ASSERT_TRUE(files.writeFile(model, "invalid"));
    const auto target = path("nested/occupied");
    ProjectAssets destination{path("nested")};

    ASSERT_TRUE(files.createDirectory(target));
    auto result = destination.importAsset(model, "");
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code(), kc::ErrorCode::fileSystemError);
    EXPECT_TRUE(result.error().message().contains(target.str()));
    EXPECT_TRUE(files.isDirectory(target));

    ASSERT_TRUE(files.remove(target));
    ASSERT_TRUE(files.createSymlink(path("missing").str(), target));
    EXPECT_FALSE(destination.importAsset(model, ""));
    const auto info = files.info(target);
    ASSERT_TRUE(info);
    EXPECT_EQ(info->type, kc::FileInfo::Type::symlink);
}

TEST_F(ProjectAssetsTest, RollsBackWhenDependencyOccupiesMetadataPath) {
    const auto model = path("a.gltf");
    ASSERT_TRUE(files.writeFile(
        model, R"({"asset":{"version":"2.0"},"images":[{"uri":"a.gltf.meta"}]})"
    ));
    ASSERT_TRUE(files.writeFile(path("a.gltf.meta"), "image"));

    ProjectAssets destination{path("nested")};
    int notifications = 0;
    QObject::connect(
        &destination, &ProjectAssets::catalogChanged, &destination, [&] {
            ++notifications;
            EXPECT_TRUE(destination.entries().empty());
            EXPECT_FALSE(files.exists(path("nested/a")));
        }
    );
    const auto rejected = destination.importAsset(model, "");
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::fileSystemError);
    EXPECT_EQ(notifications, 1);
    EXPECT_FALSE(files.exists(path("nested/a")));
    EXPECT_TRUE(destination.entries().empty());
}

TEST_F(ProjectAssetsTest, ImportsBinaryModelAndRejectsDirectoryLinks) {
    const auto file = path("car.glb");
    Str json = R"({"asset":{"version":"2.0"}})";
    while (json.size() % sizeof(u32)) {
        json += ' ';
    }
    constexpr u32 magic = 0x46546c67;
    constexpr u32 jsonChunk = 0x4e4f534a;
    constexpr u32 headerBytes = 5 * sizeof(u32);
    const u32 header[] = {
        magic, 2, static_cast<u32>(headerBytes + json.size()),
        static_cast<u32>(json.size()), jsonChunk
    };
    const Str binary{reinterpret_cast<const char*>(header), sizeof(header)};
    ASSERT_TRUE(files.writeFile(file, binary + json));

    ProjectAssets destination{path("nested")};
    ASSERT_TRUE(files.createSymlink(root.str(), path("nested/link")));
    EXPECT_FALSE(destination.importAsset(file, "link"));
    auto id = destination.importAsset(file, "");
    ASSERT_TRUE(id) << id.error().message();
    ASSERT_TRUE(files.remove(file));
    EXPECT_TRUE(destination.resolve(*id, AssetKind::model));
}
}  // namespace
}  // namespace sl::editor
