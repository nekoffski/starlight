#pragma once

#include <QString>
#include <QWidget>
#include <span>

#include "starlight/core/Core.hh"

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QVBoxLayout;

namespace sl::editor {

class EditorRenderResources;
class NumericField;
class RenderPreferences;
struct RenderSettings;

class RenderSettingsWidget final : public QWidget {
   public:
    // The session owns preferences and any available render resources.
    RenderSettingsWidget(
        EditorRenderResources* resources, RenderPreferences& preferences,
        QWidget* parent = nullptr
    );

   private:
    enum class EditMode { preview, commit };

    template <typename T>
    struct FieldBinding {
        QString label;
        QString objectName;
        T RenderSettings::* member;
    };

    void buildOutput(QVBoxLayout& layout);
    void buildBloom(QVBoxLayout& layout);
    void buildShadows(QVBoxLayout& layout);
    void buildDebug(QVBoxLayout& layout);

    QFormLayout& addSection(QVBoxLayout& layout, const QString& title);
    static void addRow(QFormLayout& form, const QString& label, QWidget& field);
    static void setFieldEnabled(QWidget& field, bool enabled);

    QCheckBox* addToggle(QFormLayout& form, const FieldBinding<bool>& binding);
    NumericField* addNumber(
        QFormLayout& form, const FieldBinding<f32>& binding,
        double unitsPerPixel
    );
    QComboBox* addResolution(
        QFormLayout& form, const FieldBinding<u32>& binding,
        std::span<const u32> choices
    );

    void applyEdit(const RenderSettings& candidate, EditMode mode);
    void refresh();
    void refreshWarning();
    void reportError(const QString& message);

    EditorRenderResources* m_resources;
    RenderPreferences& m_preferences;

    QLabel* m_warning{};
    QLabel* m_error{};
    QWidget* m_controls{};

    QCheckBox* m_hdr{};
    QLabel* m_toneMappingOperator{};
    NumericField* m_exposure{};

    QCheckBox* m_bloom{};
    NumericField* m_bloomStrength{};

    QCheckBox* m_shadows{};
    QComboBox* m_directionalResolution{};
    NumericField* m_shadowDistance{};
    NumericField* m_casterReach{};
    QCheckBox* m_pointShadows{};
    QComboBox* m_pointResolution{};
    NumericField* m_pointReceiverBias{};

    QCheckBox* m_boundingBoxes{};

    Opt<f32> m_dragStartValue;
};

}  // namespace sl::editor
