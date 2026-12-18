#pragma once

#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QIODevice>
#include <QImage>
#include <array>
#include <bit>
#include <kcore/Concepts.hh>
#include <kcore/io/FileSystem.hh>
#include <kcore/serialization/Json.hh>

#include "starlight/core/Error.hh"

namespace sl::editor::test {

class ModelFixture final : public kc::StaticClass {
   public:
    static Result<void> write(const kc::Path& path) {
        auto document = kc::Json::parse(R"({
            "asset":{"version":"2.0"}, "scene":0,
            "scenes":[{"nodes":[0]}],
            "nodes":[{"children":[1]}, {"mesh":0,"translation":[0.1,0.2,0]}],
            "meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"material":0}]}],
            "materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0},"metallicFactor":0,"roughnessFactor":1}}],
            "textures":[{"source":0}], "images":[{}],
            "buffers":[{"byteLength":96}],
            "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":96,"byteStride":32}],
            "accessors":[
                {"bufferView":0,"byteOffset":0,"componentType":5126,"count":3,"type":"VEC3","min":[-0.7,-0.5,0],"max":[0.8,0.9,0]},
                {"bufferView":0,"byteOffset":12,"componentType":5126,"count":3,"type":"VEC3"},
                {"bufferView":0,"byteOffset":24,"componentType":5126,"count":3,"type":"VEC2"}
            ]
        })");
        constexpr std::array<f32, 24> vertices{
            -0.7f, -0.5f, 0, 0, 0,     1,    0, 0, 0.8f, -0.35f, 0, 0,
            0,     1,     1, 0, -0.3f, 0.9f, 0, 0, 0,    1,      0, 1,
        };
        Str binary;
        for (auto value : vertices) {
            appendWord(binary, std::bit_cast<u32>(value));
        }

        QImage image(2, 2, QImage::Format_RGBA8888);
        image.fill(QColor{220, 40, 30});
        image.setPixelColor(1, 1, QColor{30, 180, 90});
        QByteArray imageBytes;
        QBuffer buffer(&imageBytes);
        if (not buffer.open(QIODevice::WriteOnly) ||
            not image.save(&buffer, "PNG")) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Cannot encode test image"
            );
        }

        const kc::FileSystem files;
        if (auto result = files.createDirectory(path.parent()); not result) {
            return result;
        }
        if (path.endsWith(".gltf")) {
            document["buffers"][0]["uri"] = "mesh.bin";
            document["images"][0]["uri"] = "color.png";
            if (auto result = files.writeFile(
                    kc::Path::join(path.parent(), "mesh.bin"), binary
                );
                not result) {
                return result;
            }
            if (auto result = files.writeFile(
                    kc::Path::join(path.parent(), "color.png"),
                    Str{imageBytes.constData(),
                        static_cast<size_t>(imageBytes.size())}
                );
                not result) {
                return result;
            }
            return files.writeFile(path, document.dump());
        }

        document["images"][0] = {{"bufferView", 1}, {"mimeType", "image/png"}};
        document["bufferViews"].push_back(
            {{"buffer", 0},
             {"byteOffset", binary.size()},
             {"byteLength", imageBytes.size()}}
        );
        binary.append(
            imageBytes.constData(), static_cast<size_t>(imageBytes.size())
        );
        constexpr size_t chunkAlignment = sizeof(u32);
        binary.resize(
            (binary.size() + chunkAlignment - 1) & ~(chunkAlignment - 1), '\0'
        );
        document["buffers"][0]["byteLength"] = binary.size();
        auto json = document.dump();
        json.resize(
            (json.size() + chunkAlignment - 1) & ~(chunkAlignment - 1), ' '
        );

        constexpr size_t glbHeaderBytes = 3 * sizeof(u32);
        constexpr size_t chunkHeaderBytes = 2 * sizeof(u32);
        constexpr size_t headerBytes = glbHeaderBytes + 2 * chunkHeaderBytes;
        Str glb{"glTF"};
        appendWord(glb, 2);
        appendWord(
            glb, static_cast<u32>(headerBytes + json.size() + binary.size())
        );
        appendWord(glb, static_cast<u32>(json.size()));
        glb.append("JSON");
        glb.append(json);
        appendWord(glb, static_cast<u32>(binary.size()));
        glb.append("BIN\0", 4);
        glb.append(binary);
        return files.writeFile(path, glb);
    }

   private:
    static void appendWord(Str& data, u32 word) {
        for (u32 byte = 0; byte < sizeof(word); ++byte) {
            data.push_back(static_cast<char>(word >> (8 * byte)));
        }
    }
};

}  // namespace sl::editor::test
