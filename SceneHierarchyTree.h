#pragma once

#include <QTreeWidget>
#include <functional>

class QDragEnterEvent;
class QDragMoveEvent;
class QDropEvent;

namespace AssetDragDrop
{
inline constexpr char StaticMeshAssetMimeType[] = "application/x-aether-static-mesh-asset";
}

class SceneHierarchyTree final : public QTreeWidget
{
public:
    explicit SceneHierarchyTree(QWidget* parent = nullptr);

    void setStaticMeshDropCallback(std::function<void(const QString&)> callback);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    std::function<void(const QString&)> m_staticMeshDropCallback;
};
