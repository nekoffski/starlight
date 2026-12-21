#pragma once

#include <QWidget>

class QTreeWidget;
class QPlainTextEdit;

namespace sl::editor {
class ProjectAssets;

class AssetsWidget final : public QWidget {
   public:
    explicit AssetsWidget(ProjectAssets& assets, QWidget* parent = nullptr);

   private:
    struct Selection;

    Selection selection() const;
    void rebuildTree(const Selection& selected);
    void showErrors(const QString& error = {});
    void importAsset();

    ProjectAssets& m_assets;
    QTreeWidget* m_tree;
    QPlainTextEdit* m_errors;
};
}  // namespace sl::editor
