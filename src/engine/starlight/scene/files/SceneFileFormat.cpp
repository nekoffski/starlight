#include "SceneFileFormat.hh"

#include <kcore/Random.hh>

#include "JsonSceneFile.hh"

namespace sl::details {

Result<SceneFileFormat> SceneFileFormat::forPath(const kc::Path& path) {
    static const SceneFileFormat formats[] = {
        {.extension = ".scene",
         .decode = JsonSceneFile::decode,
         .encode = JsonSceneFile::encode}
    };
    const auto filename = path.filenameWithExtension();
    const auto stem = path.filename();
    auto extension = filename.substr(stem.size());
    for (auto& c : extension) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    Str supported;
    for (const auto& format : formats) {
        if (extension == format.extension &&
            path.str().find('\0') == Str::npos) {
            return format;
        }
        supported += " " + format.extension;
    }
    return Error::unexpected(
        kc::ErrorCode::invalidArgument,
        "Unsupported scene path '{}'. Expected:{}", path.str(), supported
    );
}

Result<SceneValue> SceneFileFormat::read(const kc::Path& path) const {
    auto bytes = kc::FileSystem{}.readFile(path);
    if (not bytes) {
        return Error::unexpected(bytes.error());
    }
    return decode(*bytes);
}

Result<void> SceneFileFormat::write(
    const kc::Path& path, const SceneValue& value, SceneWriteMode mode
) const {
    const auto bytes = encode(value);
    if (not bytes) {
        return Error::unexpected(bytes.error());
    }

    // Rename is the commit point. FileSystem::writeFileAtomic can report
    // directory sync errors after replacing the destination.
    const kc::FileSystem fs;
    const auto temporary =
        path + ("." + kc::RandomEngine::get().uuid() + ".tmp");
    auto file = fs.openFile(temporary, kc::FileMode::createNew);
    if (not file) {
        return Error::unexpected(file.error());
    }

    auto result = (*file)->write(
        {reinterpret_cast<const Byte*>(bytes->data()), bytes->size()}
    );
    const auto closed = (*file)->close();
    if (result) {
        result = closed;
    }

    if (result) {
        result = mode == SceneWriteMode::createNew
                     ? fs.renameNoReplace(temporary, path)
                     : fs.rename(temporary, path);
    }
    if (not result) {
        if (const auto removed = fs.remove(temporary); not removed) {
            log::warn(
                "Cannot remove temporary scene file '{}': {}", temporary.str(),
                removed.error().message()
            );
        }
    }
    return result;
}

}  // namespace sl::details
