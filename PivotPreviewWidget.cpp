#include "PivotPreviewWidget.h"

#include <QColor>
#include <QCursor>
#include <QImage>
#include <QImageReader>
#include <QtMath>

namespace
{
QPoint clampedPoint(const QPoint& point, int width, int height)
{
    return {
        qBound(0, point.x(), qMax(0, width - 1)),
        qBound(0, point.y(), qMax(0, height - 1))
    };
}

QMatrix4x4 buildModelMatrix(const PivotToolItem& item)
{
    QMatrix4x4 model;
    model.translate(item.position);
    model.rotate(item.rotation.x(), 1.0f, 0.0f, 0.0f);
    model.rotate(item.rotation.y(), 0.0f, 1.0f, 0.0f);
    model.rotate(item.rotation.z(), 0.0f, 0.0f, 1.0f);
    model.scale(item.scale);
    model.translate(-item.pivotOffset);
    return model;
}
}

PivotPreviewWidget::PivotPreviewWidget(QWidget* parent)
    : QOpenGLWidget(parent)
    , m_groundVertexBuffer(QOpenGLBuffer::VertexBuffer)
    , m_groundIndexBuffer(QOpenGLBuffer::IndexBuffer)
    , m_cubeVertexBuffer(QOpenGLBuffer::VertexBuffer)
    , m_cubeIndexBuffer(QOpenGLBuffer::IndexBuffer)
    , m_dynamicMeshVertexBuffer(QOpenGLBuffer::VertexBuffer)
    , m_dynamicMeshIndexBuffer(QOpenGLBuffer::IndexBuffer)
{
    setMinimumSize(520, 360);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);

    m_frameTimer.setInterval(16);
    connect(&m_frameTimer, &QTimer::timeout, this, [this]() {
        const float deltaSeconds = qMin(0.05f, float(m_frameClock.restart()) / 1000.0f);
        updateCamera(deltaSeconds);
    });
}

PivotPreviewWidget::~PivotPreviewWidget()
{
    makeCurrent();
    destroyGlResources();
    doneCurrent();
}

void PivotPreviewWidget::setPreviewItem(const PivotToolItem& item)
{
    const bool selectionChanged = !m_hasItem || m_item.objectId != item.objectId;
    m_item = item;
    m_hasItem = true;
    endLookMode();
    if (selectionChanged) {
        resetCameraToItem();
    }
    if (isValid()) {
        makeCurrent();
        updateTexture();
        updatePreviewMesh();
        doneCurrent();
    }
    update();
}

void PivotPreviewWidget::clearPreviewItem()
{
    endLookMode();
    m_hasItem = false;
    m_hasStaticMeshData = false;
    m_loadedStaticMeshPath.clear();
    update();
}

void PivotPreviewWidget::initializeGL()
{
    initializeOpenGLFunctions();
    glEnable(GL_DEPTH_TEST);

    m_program.addShaderFromSourceCode(QOpenGLShader::Vertex, R"(
        #version 410 core

        layout (location = 0) in vec3 inPosition;
        layout (location = 1) in vec3 inNormal;
        layout (location = 2) in vec3 inColor;
        layout (location = 3) in vec2 inUv;

        uniform mat4 uMvp;
        uniform mat4 uModel;

        out vec3 fragNormal;
        out vec3 fragColor;
        out vec3 fragWorldPosition;
        out vec2 fragUv;

        void main()
        {
            vec4 worldPosition = uModel * vec4(inPosition, 1.0);
            fragWorldPosition = worldPosition.xyz;
            fragNormal = mat3(transpose(inverse(uModel))) * inNormal;
            fragColor = inColor;
            fragUv = inUv;
            gl_Position = uMvp * worldPosition;
        }
    )");

    m_program.addShaderFromSourceCode(QOpenGLShader::Fragment, R"(
        #version 410 core

        in vec3 fragNormal;
        in vec3 fragColor;
        in vec3 fragWorldPosition;
        in vec2 fragUv;

        uniform vec3 uLightDirection;
        uniform vec3 uCameraPosition;
        uniform vec3 uTint;
        uniform sampler2D uTexture;
        uniform int uUseTexture;

        out vec4 outColor;

        void main()
        {
            vec3 normal = normalize(fragNormal);
            float lambert = max(dot(normal, normalize(-uLightDirection)), 0.0);
            float ambient = 0.34;
            float diffuse = lambert * 0.66;

            float distanceFog = clamp(length(fragWorldPosition - uCameraPosition) / 25.0, 0.0, 1.0);
            vec3 fogColor = vec3(0.10, 0.14, 0.18);
            vec3 baseColor = fragColor * uTint;
            if (uUseTexture == 1) {
                baseColor *= texture(uTexture, fragUv).rgb;
            }
            vec3 litColor = baseColor * (ambient + diffuse);
            vec3 finalColor = mix(litColor, fogColor, distanceFog * 0.28);

            outColor = vec4(finalColor, 1.0);
        }
    )");
    m_program.link();

    createGroundMesh();
    createCubeMesh();
    createDynamicMeshBuffers();
    updateTexture();
    updatePreviewMesh();
}

void PivotPreviewWidget::resizeGL(int width, int height)
{
    glViewport(0, 0, width, height);
    m_projection.setToIdentity();
    m_projection.perspective(44.0f, float(width) / float(height > 0 ? height : 1), 0.1f, 100.0f);
}

void PivotPreviewWidget::paintGL()
{
    const QColor background(18, 23, 31);
    glClearColor(background.redF(), background.greenF(), background.blueF(), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (!m_hasItem) {
        return;
    }

    updateTexture();
    updatePreviewMesh();
    const QMatrix4x4 view = viewMatrix();

    const QMatrix4x4 model = previewModelMatrix();

    m_program.bind();
    m_program.setUniformValue("uLightDirection", QVector3D(0.45f, -1.0f, 0.25f));
    m_program.setUniformValue("uCameraPosition", m_cameraPosition);
    m_program.setUniformValue("uTint", m_item.color);
    m_program.setUniformValue("uModel", model);
    m_program.setUniformValue("uMvp", m_projection * view * model);
    m_program.setUniformValue("uUseTexture", m_textureId != 0 ? 1 : 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_textureId != 0 ? m_textureId : 0);
    m_program.setUniformValue("uTexture", 0);

    if (m_item.isGround) {
        m_groundVao.bind();
        glDrawElements(GL_TRIANGLES, m_groundIndexCount, GL_UNSIGNED_INT, nullptr);
        m_groundVao.release();
    } else if (m_item.isStaticMesh && m_hasStaticMeshData
        && !m_staticMeshData.vertices.isEmpty() && !m_staticMeshData.indices.isEmpty()) {
        m_dynamicMeshVao.bind();
        m_dynamicMeshVertexBuffer.bind();
        m_dynamicMeshVertexBuffer.allocate(
            m_staticMeshData.vertices.constData(),
            int(m_staticMeshData.vertices.size() * sizeof(ImportedStaticMeshVertex)));
        m_dynamicMeshIndexBuffer.bind();
        m_dynamicMeshIndexBuffer.allocate(
            m_staticMeshData.indices.constData(),
            int(m_staticMeshData.indices.size() * sizeof(quint32)));
        glDrawElements(GL_TRIANGLES, m_staticMeshData.indices.size(), GL_UNSIGNED_INT, nullptr);
        m_dynamicMeshVao.release();
    } else {
        m_cubeVao.bind();
        glDrawElements(GL_TRIANGLES, m_cubeIndexCount, GL_UNSIGNED_INT, nullptr);
        m_cubeVao.release();
    }

    QMatrix4x4 pivotDotModel;
    pivotDotModel.translate(previewPivotDotPosition());
    pivotDotModel.scale(m_item.isGround ? 0.26f : 0.20f);
    m_program.setUniformValue("uTint", QVector3D(1.0f, 1.0f, 1.0f));
    m_program.setUniformValue("uModel", pivotDotModel);
    m_program.setUniformValue("uMvp", m_projection * view * pivotDotModel);
    m_program.setUniformValue("uUseTexture", 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_DEPTH_TEST);
    m_cubeVao.bind();
    glDrawElements(GL_TRIANGLES, m_cubeIndexCount, GL_UNSIGNED_INT, nullptr);
    m_cubeVao.release();
    glEnable(GL_DEPTH_TEST);

    m_program.release();
}

void PivotPreviewWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::RightButton) {
        beginLookMode(clampedPoint(event->position().toPoint(), width(), height()));
        event->accept();
        return;
    }

    QOpenGLWidget::mousePressEvent(event);
}

void PivotPreviewWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::RightButton) {
        endLookMode();
        event->accept();
        return;
    }

    QOpenGLWidget::mouseReleaseEvent(event);
}

void PivotPreviewWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_isLooking) {
        QOpenGLWidget::mouseMoveEvent(event);
        return;
    }

    if (m_ignoreLookMouseMove) {
        m_ignoreLookMouseMove = false;
        event->accept();
        return;
    }

    const QPoint currentPosition = clampedPoint(event->position().toPoint(), width(), height());
    const QPoint delta = currentPosition - m_lastMousePosition;

    constexpr float lookSensitivity = 0.18f;
    m_cameraYaw += float(delta.x()) * lookSensitivity;
    m_cameraPitch -= float(delta.y()) * lookSensitivity;
    m_cameraPitch = qBound(-89.0f, m_cameraPitch, 89.0f);

    const QPoint center = rect().center();
    m_lastMousePosition = center;
    m_ignoreLookMouseMove = true;
    QCursor::setPos(mapToGlobal(center));
    update();
    event->accept();
}

void PivotPreviewWidget::keyPressEvent(QKeyEvent* event)
{
    if (event->isAutoRepeat()) {
        event->ignore();
        return;
    }

    switch (event->key()) {
    case Qt::Key_W:
        m_moveForward = true;
        break;
    case Qt::Key_S:
        m_moveBackward = true;
        break;
    case Qt::Key_A:
        m_moveLeft = true;
        break;
    case Qt::Key_D:
        m_moveRight = true;
        break;
    case Qt::Key_Q:
        m_moveDown = true;
        break;
    case Qt::Key_E:
        m_moveUp = true;
        break;
    default:
        QOpenGLWidget::keyPressEvent(event);
        return;
    }

    event->accept();
}

void PivotPreviewWidget::keyReleaseEvent(QKeyEvent* event)
{
    if (event->isAutoRepeat()) {
        event->ignore();
        return;
    }

    switch (event->key()) {
    case Qt::Key_W:
        m_moveForward = false;
        break;
    case Qt::Key_S:
        m_moveBackward = false;
        break;
    case Qt::Key_A:
        m_moveLeft = false;
        break;
    case Qt::Key_D:
        m_moveRight = false;
        break;
    case Qt::Key_Q:
        m_moveDown = false;
        break;
    case Qt::Key_E:
        m_moveUp = false;
        break;
    default:
        QOpenGLWidget::keyReleaseEvent(event);
        return;
    }

    event->accept();
}

void PivotPreviewWidget::focusOutEvent(QFocusEvent* event)
{
    endLookMode();
    clearMovementState();
    QOpenGLWidget::focusOutEvent(event);
}

void PivotPreviewWidget::createGroundMesh()
{
    constexpr int gridResolution = 30;
    constexpr float halfExtent = 8.0f;
    const float step = (halfExtent * 2.0f) / float(gridResolution);

    QVector<PreviewVertex> vertices;
    QVector<quint32> indices;
    vertices.reserve((gridResolution + 1) * (gridResolution + 1));
    indices.reserve(gridResolution * gridResolution * 6);

    for (int z = 0; z <= gridResolution; ++z) {
        for (int x = 0; x <= gridResolution; ++x) {
            const float worldX = -halfExtent + float(x) * step;
            const float worldZ = -halfExtent + float(z) * step;
            const bool majorLine = (x % 5 == 0) || (z % 5 == 0);
            const float tint = majorLine ? 1.30f : (((x + z) % 2 == 0) ? 1.08f : 0.98f);

            vertices.push_back({
                QVector3D(worldX, 0.0f, worldZ),
                QVector3D(0.0f, 1.0f, 0.0f),
                QVector3D(0.20f * tint, 0.25f * tint, 0.31f * tint),
                QVector2D(worldX * 0.24f, worldZ * 0.24f)
            });
        }
    }

    for (int z = 0; z < gridResolution; ++z) {
        for (int x = 0; x < gridResolution; ++x) {
            const quint32 topLeft = quint32(z * (gridResolution + 1) + x);
            const quint32 topRight = topLeft + 1;
            const quint32 bottomLeft = topLeft + quint32(gridResolution + 1);
            const quint32 bottomRight = bottomLeft + 1;

            indices << topLeft << bottomLeft << topRight;
            indices << topRight << bottomLeft << bottomRight;
        }
    }

    m_groundIndexCount = indices.size();

    m_groundVao.create();
    m_groundVao.bind();

    m_groundVertexBuffer.create();
    m_groundVertexBuffer.bind();
    m_groundVertexBuffer.allocate(vertices.constData(), int(vertices.size() * sizeof(PreviewVertex)));

    m_groundIndexBuffer.create();
    m_groundIndexBuffer.bind();
    m_groundIndexBuffer.allocate(indices.constData(), int(indices.size() * sizeof(quint32)));

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(PreviewVertex), nullptr);

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(PreviewVertex),
        reinterpret_cast<void*>(offsetof(PreviewVertex, normal)));

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(PreviewVertex),
        reinterpret_cast<void*>(offsetof(PreviewVertex, color)));

    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(PreviewVertex),
        reinterpret_cast<void*>(offsetof(PreviewVertex, uv)));

    m_groundVao.release();
    m_groundVertexBuffer.release();
    m_groundIndexBuffer.release();
}

void PivotPreviewWidget::createCubeMesh()
{
    const QVector<PreviewVertex> vertices = {
        {{-0.5f, -0.5f,  0.5f}, { 0.0f,  0.0f,  1.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
        {{ 0.5f, -0.5f,  0.5f}, { 0.0f,  0.0f,  1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
        {{ 0.5f,  0.5f,  0.5f}, { 0.0f,  0.0f,  1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
        {{-0.5f,  0.5f,  0.5f}, { 0.0f,  0.0f,  1.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},

        {{ 0.5f, -0.5f, -0.5f}, { 0.0f,  0.0f, -1.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
        {{-0.5f, -0.5f, -0.5f}, { 0.0f,  0.0f, -1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
        {{-0.5f,  0.5f, -0.5f}, { 0.0f,  0.0f, -1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
        {{ 0.5f,  0.5f, -0.5f}, { 0.0f,  0.0f, -1.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},

        {{-0.5f, -0.5f, -0.5f}, {-1.0f,  0.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
        {{-0.5f, -0.5f,  0.5f}, {-1.0f,  0.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
        {{-0.5f,  0.5f,  0.5f}, {-1.0f,  0.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
        {{-0.5f,  0.5f, -0.5f}, {-1.0f,  0.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},

        {{ 0.5f, -0.5f,  0.5f}, { 1.0f,  0.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
        {{ 0.5f, -0.5f, -0.5f}, { 1.0f,  0.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
        {{ 0.5f,  0.5f, -0.5f}, { 1.0f,  0.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
        {{ 0.5f,  0.5f,  0.5f}, { 1.0f,  0.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},

        {{-0.5f,  0.5f,  0.5f}, { 0.0f,  1.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
        {{ 0.5f,  0.5f,  0.5f}, { 0.0f,  1.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
        {{ 0.5f,  0.5f, -0.5f}, { 0.0f,  1.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
        {{-0.5f,  0.5f, -0.5f}, { 0.0f,  1.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},

        {{-0.5f, -0.5f, -0.5f}, { 0.0f, -1.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
        {{ 0.5f, -0.5f, -0.5f}, { 0.0f, -1.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
        {{ 0.5f, -0.5f,  0.5f}, { 0.0f, -1.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
        {{-0.5f, -0.5f,  0.5f}, { 0.0f, -1.0f,  0.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}}
    };

    const QVector<quint32> indices = {
         0,  1,  2,   0,  2,  3,
         4,  5,  6,   4,  6,  7,
         8,  9, 10,   8, 10, 11,
        12, 13, 14,  12, 14, 15,
        16, 17, 18,  16, 18, 19,
        20, 21, 22,  20, 22, 23
    };

    m_cubeIndexCount = indices.size();

    m_cubeVao.create();
    m_cubeVao.bind();

    m_cubeVertexBuffer.create();
    m_cubeVertexBuffer.bind();
    m_cubeVertexBuffer.allocate(vertices.constData(), int(vertices.size() * sizeof(PreviewVertex)));

    m_cubeIndexBuffer.create();
    m_cubeIndexBuffer.bind();
    m_cubeIndexBuffer.allocate(indices.constData(), int(indices.size() * sizeof(quint32)));

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(PreviewVertex), nullptr);

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(PreviewVertex),
        reinterpret_cast<void*>(offsetof(PreviewVertex, normal)));

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(PreviewVertex),
        reinterpret_cast<void*>(offsetof(PreviewVertex, color)));

    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(PreviewVertex),
        reinterpret_cast<void*>(offsetof(PreviewVertex, uv)));

    m_cubeVao.release();
    m_cubeVertexBuffer.release();
    m_cubeIndexBuffer.release();
}

void PivotPreviewWidget::createDynamicMeshBuffers()
{
    m_dynamicMeshVao.create();
    m_dynamicMeshVao.bind();

    m_dynamicMeshVertexBuffer.create();
    m_dynamicMeshVertexBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    m_dynamicMeshVertexBuffer.bind();

    m_dynamicMeshIndexBuffer.create();
    m_dynamicMeshIndexBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    m_dynamicMeshIndexBuffer.bind();

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ImportedStaticMeshVertex), nullptr);

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(ImportedStaticMeshVertex),
        reinterpret_cast<void*>(offsetof(ImportedStaticMeshVertex, normal)));

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(ImportedStaticMeshVertex),
        reinterpret_cast<void*>(offsetof(ImportedStaticMeshVertex, color)));

    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(ImportedStaticMeshVertex),
        reinterpret_cast<void*>(offsetof(ImportedStaticMeshVertex, uv)));

    m_dynamicMeshVao.release();
    m_dynamicMeshVertexBuffer.release();
    m_dynamicMeshIndexBuffer.release();
}

void PivotPreviewWidget::destroyGlResources()
{
    if (m_groundIndexBuffer.isCreated()) {
        m_groundIndexBuffer.destroy();
    }
    if (m_groundVertexBuffer.isCreated()) {
        m_groundVertexBuffer.destroy();
    }
    if (m_groundVao.isCreated()) {
        m_groundVao.destroy();
    }
    if (m_cubeIndexBuffer.isCreated()) {
        m_cubeIndexBuffer.destroy();
    }
    if (m_cubeVertexBuffer.isCreated()) {
        m_cubeVertexBuffer.destroy();
    }
    if (m_cubeVao.isCreated()) {
        m_cubeVao.destroy();
    }
    if (m_dynamicMeshIndexBuffer.isCreated()) {
        m_dynamicMeshIndexBuffer.destroy();
    }
    if (m_dynamicMeshVertexBuffer.isCreated()) {
        m_dynamicMeshVertexBuffer.destroy();
    }
    if (m_dynamicMeshVao.isCreated()) {
        m_dynamicMeshVao.destroy();
    }
    if (m_textureId != 0) {
        glDeleteTextures(1, &m_textureId);
        m_textureId = 0;
    }
    m_program.removeAllShaders();
}

unsigned int PivotPreviewWidget::createTextureFromImageFile(const QString& path)
{
    if (path.isEmpty()) {
        return 0;
    }

    QImageReader reader(path);
    if (!reader.canRead()) {
        return 0;
    }

    QImage image = reader.read();
    if (image.isNull()) {
        return 0;
    }

    image = image.convertToFormat(QImage::Format_RGBA8888).mirrored();

    unsigned int textureId = 0;
    glGenTextures(1, &textureId);
    glBindTexture(GL_TEXTURE_2D, textureId);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width(), image.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, image.constBits());
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    return textureId;
}

void PivotPreviewWidget::updateTexture()
{
    const QString desiredPath = m_hasItem ? m_item.texturePath : QString();
    if (desiredPath == m_loadedTexturePath) {
        return;
    }

    if (m_textureId != 0) {
        glDeleteTextures(1, &m_textureId);
        m_textureId = 0;
    }

    m_loadedTexturePath.clear();
    if (!desiredPath.isEmpty()) {
        m_textureId = createTextureFromImageFile(desiredPath);
        if (m_textureId != 0) {
            m_loadedTexturePath = desiredPath;
        }
    }
}

void PivotPreviewWidget::updatePreviewMesh()
{
    if (!m_hasItem || !m_item.isStaticMesh || m_item.sourcePath.isEmpty()) {
        m_hasStaticMeshData = false;
        m_loadedStaticMeshPath.clear();
        return;
    }

    if (m_loadedStaticMeshPath == m_item.sourcePath && m_hasStaticMeshData) {
        return;
    }

    ImportedStaticMeshData meshData;
    if (!loadImportedStaticMesh(m_item.sourcePath, meshData, nullptr)) {
        m_hasStaticMeshData = false;
        m_loadedStaticMeshPath.clear();
        return;
    }

    m_staticMeshData = std::move(meshData);
    m_loadedStaticMeshPath = m_item.sourcePath;
    m_hasStaticMeshData = true;
}

QMatrix4x4 PivotPreviewWidget::previewModelMatrix() const
{
    if (!m_item.isStaticMesh || !m_hasStaticMeshData) {
        return buildModelMatrix(m_item);
    }

    QMatrix4x4 model;
    const float meshScale = previewStaticMeshScale();
    model.scale(meshScale);
    model.translate(-m_staticMeshData.localCenter);
    return model;
}

QVector3D PivotPreviewWidget::previewPivotDotPosition() const
{
    if (!m_item.isStaticMesh || !m_hasStaticMeshData) {
        return QVector3D(0.0f, 0.0f, 0.0f);
    }

    return (m_item.pivotOffset - m_staticMeshData.localCenter) * previewStaticMeshScale();
}

float PivotPreviewWidget::previewStaticMeshScale() const
{
    if (!m_hasStaticMeshData) {
        return 1.0f;
    }

    return 1.6f / qMax(0.25f, m_staticMeshData.localRadius);
}

void PivotPreviewWidget::resetCameraToItem()
{
    const QVector3D focusPoint(0.0f, 0.0f, 0.0f);
    QVector3D offset = m_item.isGround
        ? QVector3D(7.5f, 5.4f, 7.5f)
        : QVector3D(3.6f, 2.8f, 3.6f);
    if (m_item.isStaticMesh) {
        if (m_loadedStaticMeshPath != m_item.sourcePath || !m_hasStaticMeshData) {
            updatePreviewMesh();
        }
        offset = QVector3D(4.8f, 3.4f, 4.8f);
    }

    m_cameraPosition = focusPoint + offset;
    const QVector3D toTarget = (focusPoint - m_cameraPosition).normalized();
    m_cameraYaw = qRadiansToDegrees(std::atan2(toTarget.z(), toTarget.x()));
    m_cameraPitch = qRadiansToDegrees(std::asin(qBound(-1.0f, toTarget.y(), 1.0f)));
    update();
}

void PivotPreviewWidget::updateCamera(float deltaSeconds)
{
    if (!m_isLooking) {
        return;
    }

    QVector3D planarForward = forwardVector();
    planarForward.setY(0.0f);
    if (!qFuzzyIsNull(planarForward.lengthSquared())) {
        planarForward.normalize();
    }

    QVector3D planarRight = rightVector();
    planarRight.setY(0.0f);
    if (!qFuzzyIsNull(planarRight.lengthSquared())) {
        planarRight.normalize();
    }

    QVector3D velocity;
    if (m_moveForward) {
        velocity += planarForward;
    }
    if (m_moveBackward) {
        velocity -= planarForward;
    }
    if (m_moveLeft) {
        velocity -= planarRight;
    }
    if (m_moveRight) {
        velocity += planarRight;
    }
    if (m_moveDown) {
        velocity += QVector3D(0.0f, -1.0f, 0.0f);
    }
    if (m_moveUp) {
        velocity += QVector3D(0.0f, 1.0f, 0.0f);
    }

    if (!qFuzzyIsNull(velocity.lengthSquared())) {
        velocity.normalize();
        constexpr float moveSpeed = 6.0f;
        m_cameraPosition += velocity * moveSpeed * deltaSeconds;
        update();
    }
}

QVector3D PivotPreviewWidget::forwardVector() const
{
    const float yawRadians = qDegreesToRadians(m_cameraYaw);
    const float pitchRadians = qDegreesToRadians(m_cameraPitch);

    return QVector3D(
        qCos(yawRadians) * qCos(pitchRadians),
        qSin(pitchRadians),
        qSin(yawRadians) * qCos(pitchRadians)
    ).normalized();
}

QVector3D PivotPreviewWidget::rightVector() const
{
    return QVector3D::crossProduct(forwardVector(), QVector3D(0.0f, 1.0f, 0.0f)).normalized();
}

void PivotPreviewWidget::clearMovementState()
{
    m_moveForward = false;
    m_moveBackward = false;
    m_moveLeft = false;
    m_moveRight = false;
    m_moveDown = false;
    m_moveUp = false;
}

void PivotPreviewWidget::beginLookMode(const QPoint& position)
{
    if (!m_hasItem) {
        return;
    }

    m_isLooking = true;
    m_savedCursorGlobalPosition = mapToGlobal(position);
    m_lastMousePosition = rect().center();
    m_frameClock.restart();
    if (!m_frameTimer.isActive()) {
        m_frameTimer.start();
    }
    setFocus(Qt::MouseFocusReason);
    setCursor(Qt::BlankCursor);
    m_ignoreLookMouseMove = true;
    QCursor::setPos(mapToGlobal(m_lastMousePosition));
}

void PivotPreviewWidget::endLookMode()
{
    if (!m_isLooking) {
        return;
    }

    m_isLooking = false;
    clearMovementState();
    m_frameTimer.stop();
    unsetCursor();
    m_ignoreLookMouseMove = false;
    if (!m_savedCursorGlobalPosition.isNull()) {
        QCursor::setPos(m_savedCursorGlobalPosition);
    }
}

QMatrix4x4 PivotPreviewWidget::viewMatrix() const
{
    QMatrix4x4 view;
    view.lookAt(m_cameraPosition, m_cameraPosition + forwardVector(), QVector3D(0.0f, 1.0f, 0.0f));
    return view;
}
