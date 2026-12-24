#include "RenderPreferences.hh"

#include <QByteArray>
#include <QMetaType>
#include <QSettings>
#include <QVariant>
#include <QVariantMap>
#include <cmath>
#include <concepts>
#include <limits>

namespace sl::editor {
namespace {

bool isIntegerType(const QVariant& value) {
    switch (value.typeId()) {
        case QMetaType::Int:
        case QMetaType::UInt:
        case QMetaType::LongLong:
        case QMetaType::ULongLong:
            return true;
        default:
            return false;
    }
}

struct NumericBounds {
    double minimum;
    double maximum;
};

// Validate stored doubles before narrowing to renderer floats. Values just
// beyond an endpoint could otherwise round to that endpoint.
constexpr NumericBounds exposureBounds{1.0 / 16.0, 16.0};
constexpr NumericBounds bloomStrengthBounds{0.0, 1.0};

template <typename T>
    requires(
        std::same_as<T, bool> || std::same_as<T, f32> || std::same_as<T, u32>
    )
bool readField(
    const QVariantMap& fields, const QString& key, T& result,
    NumericBounds bounds = {0.0, std::numeric_limits<T>::max()}
) {
    const auto entry = fields.constFind(key);
    if (entry == fields.cend()) {
        return true;
    }
    const auto& value = entry.value();

    if constexpr (std::same_as<T, bool>) {
        if (value.typeId() != QMetaType::Bool) {
            return false;
        }
        result = value.toBool();
    } else {
        const bool numeric =
            isIntegerType(value) ||
            (std::same_as<T, f32> && (value.typeId() == QMetaType::Float ||
                                      value.typeId() == QMetaType::Double));
        if (not numeric) {
            return false;
        }
        const auto number = value.toDouble();
        if (not std::isfinite(number) || number < bounds.minimum ||
            number > bounds.maximum) {
            return false;
        }
        result = static_cast<T>(number);
    }
    return true;
}

#ifdef Q_OS_MACOS
void normalizeNativeFloats(QVariantMap& fields) {
    // Older native QSettings records store float variants as strings.
    for (const QString key :
         {"exposure", "bloomStrength", "shadowDistance", "casterReach",
          "pointReceiverBias"}) {
        auto field = fields.find(key);
        if (field == fields.end() || field->typeId() != QMetaType::QString) {
            continue;
        }

        bool parsed = false;
        const auto number = field->toString().toDouble(&parsed);
        if (parsed) {
            *field = number;
        }
    }
}
#endif

}  // namespace

Result<RenderSettings> RenderPreferences::decode(
    const QVariant& record, bool nativeFormat
) {
    if (record.typeId() != QMetaType::QVariantMap) {
        return Error::unexpected(
            kc::ErrorCode::invalidConfig, "Expected a render preferences map"
        );
    }
    auto fields = record.toMap();
#ifdef Q_OS_MACOS
    if (nativeFormat) {
        normalizeNativeFloats(fields);
    }
#else
    (void)nativeFormat;
#endif

    RenderSettings settings;
    const bool valid =
        readField(fields, "hdrEnabled", settings.hdrEnabled) &&
        readField(fields, "exposure", settings.exposure, exposureBounds) &&
        readField(fields, "bloomEnabled", settings.bloomEnabled) &&
        readField(
            fields, "bloomStrength", settings.bloomStrength, bloomStrengthBounds
        ) &&
        readField(fields, "shadowsEnabled", settings.shadowsEnabled) &&
        readField(
            fields, "directionalResolution", settings.directionalResolution
        ) &&
        readField(fields, "shadowDistance", settings.shadowDistance) &&
        readField(fields, "casterReach", settings.casterReach) &&
        readField(
            fields, "pointShadowsEnabled", settings.pointShadowsEnabled
        ) &&
        readField(fields, "pointResolution", settings.pointResolution) &&
        readField(fields, "pointReceiverBias", settings.pointReceiverBias) &&
        readField(
            fields, "boundingBoxesEnabled", settings.boundingBoxesEnabled
        );
    if (not valid) {
        return Error::unexpected(
            kc::ErrorCode::invalidConfig, "Invalid render preference field"
        );
    }
    if (const auto checked = settings.validate(); not checked) {
        return Error::unexpected(checked.error());
    }
    return settings;
}

RenderPreferences::RenderPreferences(
    QSettings& storage, const QString& projectRoot
)
    : m_storage(storage),
      m_key(QStringLiteral("render/%1")
                .arg(QString::fromLatin1(projectRoot.toUtf8().toHex()))) {}

RenderSettings RenderPreferences::load() {
    m_warning.clear();
    m_storage.sync();

    if (m_storage.status() != QSettings::NoError) {
        m_warning = QStringLiteral(
            "Could not read render preferences. Using defaults."
        );
        return {};
    }
    if (not m_storage.contains(m_key)) {
        return {};
    }

    const auto decoded = decode(
        m_storage.value(m_key), m_storage.format() == QSettings::NativeFormat
    );
    if (not decoded) {
        m_warning =
            QStringLiteral("Invalid render preferences. Using defaults. %1")
                .arg(QString::fromStdString(decoded.error().message()));
        return {};
    }
    return *decoded;
}

void RenderPreferences::save(const RenderSettings& settings) {
    if (const auto valid = settings.validate(); not valid) {
        m_warning = QString::fromStdString(valid.error().message());
        return;
    }
    const QVariantMap fields{
        {"hdrEnabled", settings.hdrEnabled},
        {"exposure", double(settings.exposure)},
        {"bloomEnabled", settings.bloomEnabled},
        {"bloomStrength", double(settings.bloomStrength)},
        {"shadowsEnabled", settings.shadowsEnabled},
        {"directionalResolution", settings.directionalResolution},
        {"shadowDistance", double(settings.shadowDistance)},
        {"casterReach", double(settings.casterReach)},
        {"pointShadowsEnabled", settings.pointShadowsEnabled},
        {"pointResolution", settings.pointResolution},
        {"pointReceiverBias", double(settings.pointReceiverBias)},
        {"boundingBoxesEnabled", settings.boundingBoxesEnabled},
    };
    m_storage.setValue(m_key, fields);
    m_storage.sync();

    m_warning =
        m_storage.status() == QSettings::NoError
            ? QString{}
            : QStringLiteral(
                  "Could not save render preferences. Changes are session-only."
              );
}

}  // namespace sl::editor
