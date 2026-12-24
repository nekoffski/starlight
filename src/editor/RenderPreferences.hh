#pragma once

#include <QString>

#include "RenderSettings.hh"

class QSettings;
class QVariant;

namespace sl::editor {

// Local rendering choices for one canonical project root.
class RenderPreferences final {
   public:
    RenderPreferences(QSettings& storage, const QString& projectRoot);

    RenderSettings load();
    void save(const RenderSettings& settings);
    const QString& warning() const { return m_warning; }

   private:
    static Result<RenderSettings> decode(
        const QVariant& record, bool nativeFormat
    );

    QSettings& m_storage;
    QString m_key;
    QString m_warning;
};

}  // namespace sl::editor
