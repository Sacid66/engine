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
#include <QTimer>
#include <QVector2D>
#include <QVector3D>

#include "PivotPointChangerWindow.h"

class PivotPreviewWidget final : public QOpenGLWidget, protected QOpenGLFunctions_4_1_Core
{
public:
    explicit PivotPreviewWidget(QWidget* parent = nullptr);
    ~PivotPreviewWidget() override;

    void setPreviewItem(const PivotToolItem& item);
    void clearPreviewItem();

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
    struct PreviewVertex
    {
        QVector3D position;
        QVector3D normal;
        QVector3D color;
        QVector2D uv;
    };

    void createGroundMesh();
    void createCubeMesh();
    void createDynamicMeshBuffers();
    void destroyGlResources();
    unsigned int createTextureFromImageFile(const QString& path);
    void updateTexture();
    void updatePreviewMesh();
    QMatrix4x4 previewModelMatrix() const;
    QVector3D previewPivotDotPosition() const;
    float previewStaticMeshScale() const;
    void resetCameraToItem();
    void updateCamera(float deltaSeconds);
    QVector3D forwardVector() const;
    QVector3D rightVector() const;
    void clearMovementState();
    void beginLookMode(const QPoint& position);
    void endLookMode();
    QMatrix4x4 viewMatrix() const;

    QOpenGLShaderProgram m_program;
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
    PivotToolItem m_item;
    bool m_hasItem = false;
    ImportedStaticMeshData m_staticMeshData;
    bool m_hasStaticMeshData = false;
    QString m_loadedStaticMeshPath;
    int m_groundIndexCount = 0;
    int m_cubeIndexCount = 0;
    unsigned int m_textureId = 0;
    QString m_loadedTexturePath;
    QTimer m_frameTimer;
    QElapsedTimer m_frameClock;
    QVector3D m_cameraPosition {3.6f, 2.8f, 3.6f};
    QPoint m_lastMousePosition;
    QPoint m_savedCursorGlobalPosition;
    float m_cameraYaw = -135.0f;
    float m_cameraPitch = -24.0f;
    bool m_isLooking = false;
    bool m_ignoreLookMouseMove = false;
    bool m_moveForward = false;
    bool m_moveBackward = false;
    bool m_moveLeft = false;
    bool m_moveRight = false;
    bool m_moveDown = false;
    bool m_moveUp = false;
};
