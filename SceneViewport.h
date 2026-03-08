#pragma once

#include "StaticMeshImporter.h"

#include <QElapsedTimer>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMatrix4x4>
#include <QMouseEvent>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions_4_1_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QString>
#include <QTimer>
#include <QVector>
#include <QVector3D>
#include <functional>

struct CubeInstance
{
    int objectId = -1;
    QVector3D position {0.0f, 0.5f, 0.0f};
    QVector3D rotation {0.0f, 0.0f, 0.0f};
    QVector3D scale {1.0f, 1.0f, 1.0f};
    QVector3D pivotOffset {0.0f, 0.0f, 0.0f};
    QVector3D color {0.82f, 0.55f, 0.28f};
};

struct StaticMeshInstance
{
    int objectId = -1;
    QVector3D position {0.0f, 0.0f, 0.0f};
    QVector3D rotation {0.0f, 0.0f, 0.0f};
    QVector3D scale {1.0f, 1.0f, 1.0f};
    QVector3D pivotOffset {0.0f, 0.0f, 0.0f};
    QVector3D color {1.0f, 1.0f, 1.0f};
    QVector<ImportedStaticMeshVertex> vertices;
    QVector<quint32> indices;
    QVector3D localCenter {0.0f, 0.0f, 0.0f};
    float localRadius = 1.0f;
};

class SceneViewport final : public QOpenGLWidget, protected QOpenGLFunctions_4_1_Core
{
public:
    explicit SceneViewport(QWidget* parent = nullptr);
    ~SceneViewport() override;

    int addCube(const CubeInstance& cube);
    int addStaticMesh(const StaticMeshInstance& mesh);
    void updateGroundTransform(const QVector3D& position,
        const QVector3D& rotation, const QVector3D& scale);
    void updateGroundPivot(const QVector3D& pivotOffset);
    void updateGroundColor(const QVector3D& color);
    void updateGroundTexture(const QString& path);
    void updateCubeTransform(int cubeIndex, const QVector3D& position,
        const QVector3D& rotation, const QVector3D& scale);
    void updateCubePivot(int cubeIndex, const QVector3D& pivotOffset);
    void updateCubeColor(int cubeIndex, const QVector3D& color);
    void updateCubeTexture(int cubeIndex, const QString& path);
    void updateStaticMeshTransform(int meshIndex, const QVector3D& position,
        const QVector3D& rotation, const QVector3D& scale);
    void updateStaticMeshPivot(int meshIndex, const QVector3D& pivotOffset);
    void updateStaticMeshColor(int meshIndex, const QVector3D& color);
    void updateStaticMeshTexture(int meshIndex, const QString& path);
    void selectObjectById(int objectId);
    void setSelectionChangedCallback(std::function<void(int)> callback);
    void setCubeTransformChangedCallback(
        std::function<void(int, const QVector3D&, const QVector3D&, const QVector3D&)> callback);

protected:
    void initializeGL() override;
    void resizeGL(int width, int height) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    void createGroundMesh();
    void createCubeMesh();
    void createDynamicMeshBuffers();
    void destroyGlResources();
    void updateCamera(float deltaSeconds);
    QVector3D forwardVector() const;
    QVector3D rightVector() const;
    void clearMovementState();
    void beginLookMode(const QPoint& position);
    void endLookMode();
    QMatrix4x4 viewMatrix() const;
    QVector3D screenToWorldRay(const QPoint& screenPoint) const;
    int pickObject(const QPoint& screenPoint) const;
    unsigned int createTextureFromImageFile(const QString& path);
    void setSelectedObjectId(int objectId);

    QOpenGLShaderProgram m_groundProgram;
    QOpenGLVertexArrayObject m_groundVao;
    QOpenGLBuffer m_groundVertexBuffer;
    QOpenGLBuffer m_groundIndexBuffer;
    QOpenGLVertexArrayObject m_cubeVao;
    QOpenGLBuffer m_cubeVertexBuffer;
    QOpenGLBuffer m_cubeIndexBuffer;
    QOpenGLVertexArrayObject m_dynamicMeshVao;
    QOpenGLBuffer m_dynamicMeshVertexBuffer;
    QOpenGLBuffer m_dynamicMeshIndexBuffer;
    QMatrix4x4 m_projection;
    QTimer m_frameTimer;
    QElapsedTimer m_frameClock;
    QVector<CubeInstance> m_cubeInstances;
    QVector<StaticMeshInstance> m_staticMeshInstances;
    QVector3D m_groundPosition {0.0f, 0.0f, 0.0f};
    QVector3D m_groundRotation {0.0f, 0.0f, 0.0f};
    QVector3D m_groundScale {1.0f, 1.0f, 1.0f};
    QVector3D m_groundPivotOffset {0.0f, 0.0f, 0.0f};
    QVector3D m_groundColor {1.0f, 1.0f, 1.0f};
    QVector3D m_cameraPosition {9.5f, 8.0f, 9.5f};
    QPoint m_lastMousePosition;
    QPoint m_cursorPosition {0, 0};
    QPoint m_savedCursorGlobalPosition;
    float m_cameraYaw = -135.0f;
    float m_cameraPitch = -31.0f;
    bool m_isLooking = false;
    bool m_ignoreLookMouseMove = false;
    bool m_moveForward = false;
    bool m_moveBackward = false;
    bool m_moveLeft = false;
    bool m_moveRight = false;
    bool m_moveDown = false;
    bool m_moveUp = false;
    bool m_suppressSelectionCallback = false;
    int m_selectedObjectId = -1;
    int m_groundIndexCount = 0;
    int m_cubeIndexCount = 0;
    unsigned int m_groundTextureId = 0;
    QVector<unsigned int> m_cubeTextureIds;
    QVector<unsigned int> m_staticMeshTextureIds;
    std::function<void(int)> m_selectionChangedCallback;
    std::function<void(int, const QVector3D&, const QVector3D&, const QVector3D&)> m_cubeTransformChangedCallback;
};
