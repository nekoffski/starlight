#pragma once

#include <QDialog>

#include "models/ModelSource.hh"
#include "starlight/core/Core.hh"

class QTreeWidget;

namespace sl::editor {

class ProjectAssets;

class ModelPickerDialog final : public QDialog {
   public:
    explicit ModelPickerDialog(
        const ProjectAssets& assets, Opt<ModelSource> selected = {},
        QWidget* parent = nullptr
    );
    Opt<ModelSource> selectedSource() const;

   private:
    QTreeWidget* m_models;
};

}  // namespace sl::editor
