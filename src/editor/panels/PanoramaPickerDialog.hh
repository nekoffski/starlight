#pragma once

#include <QDialog>

#include "starlight/asset/AssetGuid.hh"

class QLabel;
class QPushButton;
class QTreeWidget;

namespace sl::editor {

class ProjectAssets;

class PanoramaPickerDialog final : public QDialog {
   public:
    explicit PanoramaPickerDialog(
        const ProjectAssets& assets, Opt<AssetGuid> selected = {},
        QWidget* parent = nullptr
    );
    Opt<AssetGuid> selectedSource() const;

   private:
    void rebuild(Opt<AssetGuid> selected);
    void updateActions();

    const ProjectAssets& m_assets;
    QTreeWidget* m_panoramas;
    QLabel* m_empty;
    QPushButton* m_choose;
};

}  // namespace sl::editor
