#pragma once

#include <array>
#include <QMainWindow>
#include <QVector>
#include <QVector3D>
#include <functional>

class QLabel;
class QDoubleSpinBox;
class QPushButton;
class QWidget;
class PivotPreviewWidget;

struct PivotToolItem
{
    int objectId = -1;
    bool isGround = false;
    bool isStaticMesh = false;
    QString displayName;
    QVector3D position {0.0f, 0.0f, 0.0f};
    QVector3D rotation {0.0f, 0.0f, 0.0f};
    QVector3D scale {1.0f, 1.0f, 1.0f};
    QVector3D pivotOffset {0.0f, 0.0f, 0.0f};
    QVector3D localCenter {0.0f, 0.0f, 0.0f};
    QVector3D color {1.0f, 1.0f, 1.0f};
    QString sourcePath;
    QString texturePath;
};

class PivotPointChangerWindow final : public QMainWindow
{
public:
    explicit PivotPointChangerWindow(QWidget* parent = nullptr);

    void setSceneItems(const QVector<PivotToolItem>& items);
    void setApplyPivotCallback(std::function<void(int, const QVector3D&)> callback);

private:
    PivotToolItem makePreviewItem(const PivotToolItem& sourceItem, const QVector3D& pivotOffset) const;
    void updateEditorFromSelection();
    void updatePreviewFromEditors();
    void openItemMenu();
    void selectItem(int objectId);
    void applyPivotPoint();
    void applyTheme();

    QVector<PivotToolItem> m_sceneItems;
    PivotToolItem m_previewItem;
    int m_selectedObjectId = -1;
    QPushButton* m_selectItemButton = nullptr;
    QLabel* m_selectedItemLabel = nullptr;
    PivotPreviewWidget* m_previewWidget = nullptr;
    QWidget* m_pivotEditorPanel = nullptr;
    QPushButton* m_applyButton = nullptr;
    QLabel* m_applyStatusLabel = nullptr;
    std::array<QDoubleSpinBox*, 3> m_pivotEditors {};
    std::function<void(int, const QVector3D&)> m_applyPivotCallback;
    bool m_updatingEditors = false;
};
