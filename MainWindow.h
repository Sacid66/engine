#pragma once

#include <array>
#include <QColor>
#include <QHash>
#include <QMainWindow>
#include <QVector3D>

#include "PivotPointChangerWindow.h"

class QDockWidget;
class QLabel;
class QDoubleSpinBox;
class QPushButton;
class QFrame;
class QResizeEvent;
class SceneViewport;
class AssetBrowserWidget;
class SceneHierarchyTree;
struct ImportedStaticMeshData;

enum class SceneObjectKind
{
    Ground,
    Cube,
    StaticMesh
};

struct SceneObject
{
    SceneObjectKind kind = SceneObjectKind::Cube;
    QString baseName;
    QString displayName;
    int viewportCubeIndex = -1;
    int viewportStaticMeshIndex = -1;
    QVector3D position {0.0f, 0.5f, 0.0f};
    QVector3D rotation {0.0f, 0.0f, 0.0f};
    QVector3D scale {1.0f, 1.0f, 1.0f};
    QVector3D pivotOffset {0.0f, 0.0f, 0.0f};
    QVector3D staticMeshLocalCenter {0.0f, 0.0f, 0.0f};
    QVector3D color {0.82f, 0.55f, 0.28f};
    QString sourcePath;
    QString texturePath;
};

class MainWindow final : public QMainWindow
{
public:
    explicit MainWindow(QWidget* parent = nullptr);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    QWidget* createTransformEditorRow(std::array<QDoubleSpinBox*, 3>& editors, const QVector3D& initialValue);
    void createMeshAddPanel();
    void openMeshAddPanel();
    void openStaticMeshImportDialog();
    void positionMeshAddPanel();
    int addStaticMeshSceneObject(const QString& sourcePath, const ImportedStaticMeshData& meshData,
        const QVector3D& position, const QVector3D& rotation, const QVector3D& scale, bool selectInHierarchy = true);
    void addStaticMeshSceneObjectFromAsset(const QString& sourcePath);
    int addSceneObject(const QString& baseName, const QVector3D& position,
        const QVector3D& rotation, const QVector3D& scale, SceneObjectKind kind = SceneObjectKind::Cube,
        bool selectInHierarchy = true);
    void addSceneObjectEntry(int objectId, bool selectItem = true);
    void selectSceneObjectInHierarchy(int objectId);
    void updateInspectorFromSelection();
    void applyInspectorTransform();
    void openInspectorColorDialog();
    void openInspectorImageDialog();
    void openPivotPointChangerWindow();
    void applyPivotPointFromTool(int objectId, const QVector3D& pivotOffset);
    QVector<PivotToolItem> buildPivotToolItems() const;
    void updateInspectorColorButton(const QColor& color);
    void setupMenuBar();
    QDockWidget* createDock(const QString& name, QWidget* content);
    QWidget* createHierarchyPanel();
    QWidget* createInspectorPanel();
    QWidget* createAssetsPanel();
    QWidget* createSceneCenter();
    void applyTheme();

    SceneViewport* m_sceneViewport = nullptr;
    SceneHierarchyTree* m_sceneHierarchy = nullptr;
    QLabel* m_inspectorSelectionLabel = nullptr;
    QWidget* m_inspectorDetailsPanel = nullptr;
    QWidget* m_inspectorTransformSection = nullptr;
    QWidget* m_inspectorColorPanel = nullptr;
    QPushButton* m_inspectorColorButton = nullptr;
    QPushButton* m_inspectorImageButton = nullptr;
    std::array<QDoubleSpinBox*, 3> m_positionEditors {};
    std::array<QDoubleSpinBox*, 3> m_rotationEditors {};
    std::array<QDoubleSpinBox*, 3> m_scaleEditors {};
    AssetBrowserWidget* m_assetBrowser = nullptr;
    QFrame* m_meshAddPanel = nullptr;
    QHash<QString, int> m_sceneObjectCounts;
    QHash<int, SceneObject> m_sceneObjects;
    PivotPointChangerWindow* m_pivotPointChangerWindow = nullptr;
    int m_nextSceneObjectId = 0;
    int m_selectedSceneObjectId = -1;
    bool m_updatingInspector = false;
};
