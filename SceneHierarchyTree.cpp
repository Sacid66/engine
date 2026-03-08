#include "SceneHierarchyTree.h"

#include <QDragEnterEvent>
#include <QMimeData>

SceneHierarchyTree::SceneHierarchyTree(QWidget* parent)
    : QTreeWidget(parent)
{
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);
    setDropIndicatorShown(true);
}

void SceneHierarchyTree::setStaticMeshDropCallback(std::function<void(const QString&)> callback)
{
    m_staticMeshDropCallback = std::move(callback);
}

void SceneHierarchyTree::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasFormat(AssetDragDrop::StaticMeshAssetMimeType)) {
        event->acceptProposedAction();
        return;
    }

    QTreeWidget::dragEnterEvent(event);
}

void SceneHierarchyTree::dragMoveEvent(QDragMoveEvent* event)
{
    if (event->mimeData()->hasFormat(AssetDragDrop::StaticMeshAssetMimeType)) {
        event->acceptProposedAction();
        return;
    }

    QTreeWidget::dragMoveEvent(event);
}

void SceneHierarchyTree::dropEvent(QDropEvent* event)
{
    if (event->mimeData()->hasFormat(AssetDragDrop::StaticMeshAssetMimeType)) {
        const QString sourcePath = QString::fromUtf8(
            event->mimeData()->data(AssetDragDrop::StaticMeshAssetMimeType));
        if (!sourcePath.isEmpty() && m_staticMeshDropCallback) {
            m_staticMeshDropCallback(sourcePath);
        }
        event->acceptProposedAction();
        return;
    }

    QTreeWidget::dropEvent(event);
}
