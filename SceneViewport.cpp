#include "SceneViewport.h"

#include <algorithm>
#include <limits>

#include <QColor>
#include <QCursor>
#include <QImage>
#include <QImageReader>
#include <QVector2D>
#include <QtMath>

namespace
{
struct SceneVertex
{
    QVector3D position;
    QVector3D normal;
    QVector3D color;
    QVector2D uv;
};

QPoint clampedPoint(const QPoint& point, int width, int height)
{
    return {
        qBound(0, point.x(), qMax(0, width - 1)),
        qBound(0, point.y(), qMax(0, height - 1))
    };
}

QMatrix4x4 buildModelMatrix(const QVector3D& position, const QVector3D& rotation,
    const QVector3D& scale, const QVector3D& pivotOffset)
{
    QMatrix4x4 model;
    model.translate(position);
    model.translate(pivotOffset);
    model.rotate(rotation.x(), 1.0f, 0.0f, 0.0f);
    model.rotate(rotation.y(), 0.0f, 1.0f, 0.0f);
    model.rotate(rotation.z(), 0.0f, 0.0f, 1.0f);
    model.scale(scale);
    model.translate(-pivotOffset);
    return model;
}
}

SceneViewport::SceneViewport(QWidget* parent)
    : QOpenGLWidget(parent)
    , m_groundVertexBuffer(QOpenGLBuffer::VertexBuffer)
    , m_groundIndexBuffer(QOpenGLBuffer::IndexBuffer)
    , m_cubeVertexBuffer(QOpenGLBuffer::VertexBuffer)
    , m_cubeIndexBuffer(QOpenGLBuffer::IndexBuffer)
    , m_dynamicMeshVertexBuffer(QOpenGLBuffer::VertexBuffer)
    , m_dynamicMeshIndexBuffer(QOpenGLBuffer::IndexBuffer)
{
    setMinimumSize(640, 420);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);

    m_frameTimer.setInterval(16);
    connect(&m_frameTimer, &QTimer::timeout, this, [this]() {
        const float deltaSeconds = qMin(0.05f, float(m_frameClock.restart()) / 1000.0f);
        updateCamera(deltaSeconds);
    });
}

SceneViewport::~SceneViewport()
{
    makeCurrent();
    destroyGlResources();
    doneCurrent();
}

int SceneViewport::addCube(const CubeInstance& cube)
{
    m_cubeInstances.push_back(cube);
    m_cubeTextureIds.push_back(0);
    update();
    return m_cubeInstances.size() - 1;
}

int SceneViewport::addStaticMesh(const StaticMeshInstance& mesh)
{
    m_staticMeshInstances.push_back(mesh);
    m_staticMeshTextureIds.push_back(0);
    update();
    return m_staticMeshInstances.size() - 1;
}

void SceneViewport::updateGroundTransform(const QVector3D& position,
    const QVector3D& rotation, const QVector3D& scale)
{
    m_groundPosition = position;
    m_groundRotation = rotation;
    m_groundScale = scale;
    update();
}

void SceneViewport::updateGroundColor(const QVector3D& color)
{
    m_groundColor = color;
    update();
}

void SceneViewport::updateGroundPivot(const QVector3D& pivotOffset)
{
    m_groundPivotOffset = pivotOffset;
    update();
}

void SceneViewport::updateGroundTexture(const QString& path)
{
    makeCurrent();
    if (m_groundTextureId != 0) {
        glDeleteTextures(1, &m_groundTextureId);
        m_groundTextureId = 0;
    }
    m_groundTextureId = createTextureFromImageFile(path);
    doneCurrent();
    update();
}

void SceneViewport::updateCubeTransform(int cubeIndex, const QVector3D& position,
    const QVector3D& rotation, const QVector3D& scale)
{
    if (cubeIndex < 0 || cubeIndex >= m_cubeInstances.size()) {
        return;
    }

    m_cubeInstances[cubeIndex].position = position;
    m_cubeInstances[cubeIndex].rotation = rotation;
    m_cubeInstances[cubeIndex].scale = scale;

    update();
}

void SceneViewport::updateCubeColor(int cubeIndex, const QVector3D& color)
{
    if (cubeIndex < 0 || cubeIndex >= m_cubeInstances.size()) {
        return;
    }

    m_cubeInstances[cubeIndex].color = color;
    update();
}

void SceneViewport::updateCubePivot(int cubeIndex, const QVector3D& pivotOffset)
{
    if (cubeIndex < 0 || cubeIndex >= m_cubeInstances.size()) {
        return;
    }

    m_cubeInstances[cubeIndex].pivotOffset = pivotOffset;
    update();
}

void SceneViewport::updateCubeTexture(int cubeIndex, const QString& path)
{
    if (cubeIndex < 0 || cubeIndex >= m_cubeInstances.size()) {
        return;
    }

    makeCurrent();
    if (cubeIndex < m_cubeTextureIds.size() && m_cubeTextureIds[cubeIndex] != 0) {
        const unsigned int textureId = m_cubeTextureIds[cubeIndex];
        glDeleteTextures(1, &textureId);
        m_cubeTextureIds[cubeIndex] = 0;
    }
    m_cubeTextureIds[cubeIndex] = createTextureFromImageFile(path);
    doneCurrent();
    update();
}

void SceneViewport::updateStaticMeshTransform(int meshIndex, const QVector3D& position,
    const QVector3D& rotation, const QVector3D& scale)
{
    if (meshIndex < 0 || meshIndex >= m_staticMeshInstances.size()) {
        return;
    }

    m_staticMeshInstances[meshIndex].position = position;
    m_staticMeshInstances[meshIndex].rotation = rotation;
    m_staticMeshInstances[meshIndex].scale = scale;
    update();
}

void SceneViewport::updateStaticMeshPivot(int meshIndex, const QVector3D& pivotOffset)
{
    if (meshIndex < 0 || meshIndex >= m_staticMeshInstances.size()) {
        return;
    }

    m_staticMeshInstances[meshIndex].pivotOffset = pivotOffset;
    update();
}

void SceneViewport::updateStaticMeshColor(int meshIndex, const QVector3D& color)
{
    if (meshIndex < 0 || meshIndex >= m_staticMeshInstances.size()) {
        return;
    }

    m_staticMeshInstances[meshIndex].color = color;
    update();
}

void SceneViewport::updateStaticMeshTexture(int meshIndex, const QString& path)
{
    if (meshIndex < 0 || meshIndex >= m_staticMeshInstances.size()) {
        return;
    }

    makeCurrent();
    if (meshIndex < m_staticMeshTextureIds.size() && m_staticMeshTextureIds[meshIndex] != 0) {
        const unsigned int textureId = m_staticMeshTextureIds[meshIndex];
        glDeleteTextures(1, &textureId);
        m_staticMeshTextureIds[meshIndex] = 0;
    }
    m_staticMeshTextureIds[meshIndex] = createTextureFromImageFile(path);
    doneCurrent();
    update();
}

void SceneViewport::selectObjectById(int objectId)
{
    m_suppressSelectionCallback = true;

    if (objectId < 0) {
        setSelectedObjectId(-1);
        m_suppressSelectionCallback = false;
        return;
    }

    for (int index = 0; index < m_cubeInstances.size(); ++index) {
        if (m_cubeInstances[index].objectId == objectId) {
            setSelectedObjectId(objectId);
            m_suppressSelectionCallback = false;
            return;
        }
    }

    for (int index = 0; index < m_staticMeshInstances.size(); ++index) {
        if (m_staticMeshInstances[index].objectId == objectId) {
            setSelectedObjectId(objectId);
            m_suppressSelectionCallback = false;
            return;
        }
    }

    setSelectedObjectId(-1);
    m_suppressSelectionCallback = false;
}

void SceneViewport::setSelectionChangedCallback(std::function<void(int)> callback)
{
    m_selectionChangedCallback = std::move(callback);
}

void SceneViewport::setCubeTransformChangedCallback(
    std::function<void(int, const QVector3D&, const QVector3D&, const QVector3D&)> callback)
{
    m_cubeTransformChangedCallback = std::move(callback);
}

void SceneViewport::initializeGL()
{
    initializeOpenGLFunctions();
    glEnable(GL_DEPTH_TEST);

    m_groundProgram.addShaderFromSourceCode(QOpenGLShader::Vertex, R"(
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

    m_groundProgram.addShaderFromSourceCode(QOpenGLShader::Fragment, R"(
        #version 410 core

        in vec3 fragNormal;
        in vec3 fragColor;
        in vec3 fragWorldPosition;
        in vec2 fragUv;

        out vec4 outColor;

        uniform vec3 uLightDirection;
        uniform vec3 uCameraPosition;
        uniform vec3 uTint;
        uniform sampler2D uTexture;
        uniform int uUseTexture;

        void main()
        {
            vec3 normal = normalize(fragNormal);
            float lambert = max(dot(normal, normalize(-uLightDirection)), 0.0);
            float ambient = 0.34;
            float diffuse = lambert * 0.66;

            float distanceFog = clamp(length(fragWorldPosition - uCameraPosition) / 40.0, 0.0, 1.0);
            vec3 fogColor = vec3(0.10, 0.14, 0.18);
            vec3 baseColor = fragColor * uTint;
            if (uUseTexture == 1) {
                baseColor *= texture(uTexture, fragUv).rgb;
            }

            vec3 litColor = baseColor * (ambient + diffuse);
            vec3 finalColor = mix(litColor, fogColor, distanceFog * 0.35);

            outColor = vec4(finalColor, 1.0);
        }
    )");
    m_groundProgram.link();

    createGroundMesh();
    createCubeMesh();
    createDynamicMeshBuffers();
}

void SceneViewport::resizeGL(int width, int height)
{
    glViewport(0, 0, width, height);

    m_projection.setToIdentity();
    m_projection.perspective(50.0f, float(width) / float(qMax(height, 1)), 0.1f, 200.0f);
    m_cursorPosition = clampedPoint(m_cursorPosition, width, height);
}

void SceneViewport::paintGL()
{
    const QColor background(18, 23, 31);
    glClearColor(background.redF(), background.greenF(), background.blueF(), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const QMatrix4x4 view = viewMatrix();

    const QMatrix4x4 model = buildModelMatrix(
        m_groundPosition,
        m_groundRotation,
        m_groundScale,
        m_groundPivotOffset);
    m_groundProgram.bind();
    m_groundProgram.setUniformValue("uLightDirection", QVector3D(0.45f, -1.0f, 0.25f));
    m_groundProgram.setUniformValue("uCameraPosition", m_cameraPosition);
    m_groundProgram.setUniformValue("uTint", m_groundColor);
    m_groundProgram.setUniformValue("uModel", model);
    m_groundProgram.setUniformValue("uMvp", m_projection * view * model);
    m_groundProgram.setUniformValue("uUseTexture", m_groundTextureId != 0 ? 1 : 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_groundTextureId != 0 ? m_groundTextureId : 0);
    m_groundProgram.setUniformValue("uTexture", 0);

    m_groundVao.bind();
    glDrawElements(GL_TRIANGLES, m_groundIndexCount, GL_UNSIGNED_INT, nullptr);
    m_groundVao.release();

    if (m_cubeIndexCount > 0) {
        m_cubeVao.bind();

        for (int cubeIndex = 0; cubeIndex < m_cubeInstances.size(); ++cubeIndex) {
            const CubeInstance& cube = m_cubeInstances[cubeIndex];
            const QMatrix4x4 cubeModel = buildModelMatrix(
                cube.position,
                cube.rotation,
                cube.scale,
                cube.pivotOffset);

            m_groundProgram.setUniformValue("uMvp", m_projection * view * cubeModel);
            m_groundProgram.setUniformValue("uModel", cubeModel);
            m_groundProgram.setUniformValue("uTint", cube.color);
            const unsigned int textureId = cubeIndex < m_cubeTextureIds.size() ? m_cubeTextureIds[cubeIndex] : 0;
            m_groundProgram.setUniformValue("uUseTexture", textureId != 0 ? 1 : 0);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, textureId != 0 ? textureId : 0);
            m_groundProgram.setUniformValue("uTexture", 0);
            glDrawElements(GL_TRIANGLES, m_cubeIndexCount, GL_UNSIGNED_INT, nullptr);
        }

        m_cubeVao.release();
    }

    if (!m_staticMeshInstances.isEmpty()) {
        m_dynamicMeshVao.bind();

        for (int meshIndex = 0; meshIndex < m_staticMeshInstances.size(); ++meshIndex) {
            const StaticMeshInstance& mesh = m_staticMeshInstances[meshIndex];
            if (mesh.vertices.isEmpty() || mesh.indices.isEmpty()) {
                continue;
            }

            m_dynamicMeshVertexBuffer.bind();
            m_dynamicMeshVertexBuffer.allocate(
                mesh.vertices.constData(),
                int(mesh.vertices.size() * sizeof(ImportedStaticMeshVertex)));

            m_dynamicMeshIndexBuffer.bind();
            m_dynamicMeshIndexBuffer.allocate(
                mesh.indices.constData(),
                int(mesh.indices.size() * sizeof(quint32)));

            const QMatrix4x4 meshModel = buildModelMatrix(
                mesh.position,
                mesh.rotation,
                mesh.scale,
                mesh.pivotOffset);

            m_groundProgram.setUniformValue("uMvp", m_projection * view * meshModel);
            m_groundProgram.setUniformValue("uModel", meshModel);
            m_groundProgram.setUniformValue("uTint", mesh.color);
            const unsigned int textureId = meshIndex < m_staticMeshTextureIds.size()
                ? m_staticMeshTextureIds[meshIndex]
                : 0;
            m_groundProgram.setUniformValue("uUseTexture", textureId != 0 ? 1 : 0);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, textureId != 0 ? textureId : 0);
            m_groundProgram.setUniformValue("uTexture", 0);
            glDrawElements(GL_TRIANGLES, mesh.indices.size(), GL_UNSIGNED_INT, nullptr);
        }

        m_dynamicMeshVao.release();
    }
    m_groundProgram.release();
}

void SceneViewport::mousePressEvent(QMouseEvent* event)
{
    m_cursorPosition = clampedPoint(event->position().toPoint(), width(), height());

    if (event->button() == Qt::LeftButton) {
        setFocus(Qt::MouseFocusReason);
        setSelectedObjectId(pickObject(m_cursorPosition));
        event->accept();
        return;
    }

    if (event->button() == Qt::RightButton) {
        beginLookMode(m_cursorPosition);
        event->accept();
        return;
    }

    QOpenGLWidget::mousePressEvent(event);
}

void SceneViewport::mouseReleaseEvent(QMouseEvent* event)
{
    m_cursorPosition = clampedPoint(event->position().toPoint(), width(), height());

    if (event->button() == Qt::LeftButton) {
        event->accept();
        return;
    }

    if (event->button() == Qt::RightButton) {
        endLookMode();
        event->accept();
        return;
    }

    QOpenGLWidget::mouseReleaseEvent(event);
}

void SceneViewport::mouseMoveEvent(QMouseEvent* event)
{
    const QPoint currentPosition = clampedPoint(event->position().toPoint(), width(), height());
    m_cursorPosition = currentPosition;

    if (m_isLooking) {
        if (m_ignoreLookMouseMove) {
            m_ignoreLookMouseMove = false;
            event->accept();
            return;
        }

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
        return;
    }

    QOpenGLWidget::mouseMoveEvent(event);
}

void SceneViewport::keyPressEvent(QKeyEvent* event)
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

void SceneViewport::keyReleaseEvent(QKeyEvent* event)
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

void SceneViewport::focusOutEvent(QFocusEvent* event)
{
    endLookMode();
    clearMovementState();
    QOpenGLWidget::focusOutEvent(event);
}

void SceneViewport::createGroundMesh()
{
    constexpr int gridResolution = 40;
    constexpr float halfExtent = 18.0f;
    const float step = (halfExtent * 2.0f) / float(gridResolution);

    QVector<SceneVertex> vertices;
    QVector<quint32> indices;
    vertices.reserve((gridResolution + 1) * (gridResolution + 1));
    indices.reserve(gridResolution * gridResolution * 6);

    for (int z = 0; z <= gridResolution; ++z) {
        for (int x = 0; x <= gridResolution; ++x) {
            const float worldX = -halfExtent + float(x) * step;
            const float worldZ = -halfExtent + float(z) * step;
            const bool majorLine = (x % 5 == 0) || (z % 5 == 0);
            const float tint = majorLine ? 1.35f : (((x + z) % 2 == 0) ? 1.10f : 0.98f);

            vertices.push_back({
                QVector3D(worldX, 0.0f, worldZ),
                QVector3D(0.0f, 1.0f, 0.0f),
                QVector3D(0.20f * tint, 0.25f * tint, 0.31f * tint),
                QVector2D(worldX * 0.18f, worldZ * 0.18f)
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
    m_groundVertexBuffer.allocate(vertices.constData(), int(vertices.size() * sizeof(SceneVertex)));

    m_groundIndexBuffer.create();
    m_groundIndexBuffer.bind();
    m_groundIndexBuffer.allocate(indices.constData(), int(indices.size() * sizeof(quint32)));

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), nullptr);

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex),
        reinterpret_cast<void*>(offsetof(SceneVertex, normal)));

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex),
        reinterpret_cast<void*>(offsetof(SceneVertex, color)));

    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex),
        reinterpret_cast<void*>(offsetof(SceneVertex, uv)));

    m_groundVao.release();
    m_groundVertexBuffer.release();
    m_groundIndexBuffer.release();
}

void SceneViewport::createCubeMesh()
{
    const QVector<SceneVertex> vertices = {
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
    m_cubeVertexBuffer.allocate(vertices.constData(), int(vertices.size() * sizeof(SceneVertex)));

    m_cubeIndexBuffer.create();
    m_cubeIndexBuffer.bind();
    m_cubeIndexBuffer.allocate(indices.constData(), int(indices.size() * sizeof(quint32)));

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), nullptr);

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex),
        reinterpret_cast<void*>(offsetof(SceneVertex, normal)));

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex),
        reinterpret_cast<void*>(offsetof(SceneVertex, color)));

    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex),
        reinterpret_cast<void*>(offsetof(SceneVertex, uv)));

    m_cubeVao.release();
    m_cubeVertexBuffer.release();
    m_cubeIndexBuffer.release();
}

void SceneViewport::createDynamicMeshBuffers()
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

void SceneViewport::destroyGlResources()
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

    if (m_groundTextureId != 0) {
        glDeleteTextures(1, &m_groundTextureId);
        m_groundTextureId = 0;
    }

    for (unsigned int& textureId : m_cubeTextureIds) {
        if (textureId != 0) {
            glDeleteTextures(1, &textureId);
            textureId = 0;
        }
    }

    for (unsigned int& textureId : m_staticMeshTextureIds) {
        if (textureId != 0) {
            glDeleteTextures(1, &textureId);
            textureId = 0;
        }
    }

    m_groundProgram.removeAllShaders();
}

void SceneViewport::updateCamera(float deltaSeconds)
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
        constexpr float moveSpeed = 10.0f;
        m_cameraPosition += velocity * moveSpeed * deltaSeconds;
        update();
    }
}

QVector3D SceneViewport::forwardVector() const
{
    const float yawRadians = qDegreesToRadians(m_cameraYaw);
    const float pitchRadians = qDegreesToRadians(m_cameraPitch);

    return QVector3D(
        qCos(yawRadians) * qCos(pitchRadians),
        qSin(pitchRadians),
        qSin(yawRadians) * qCos(pitchRadians)
    ).normalized();
}

QVector3D SceneViewport::rightVector() const
{
    return QVector3D::crossProduct(forwardVector(), QVector3D(0.0f, 1.0f, 0.0f)).normalized();
}

void SceneViewport::clearMovementState()
{
    m_moveForward = false;
    m_moveBackward = false;
    m_moveLeft = false;
    m_moveRight = false;
    m_moveDown = false;
    m_moveUp = false;
}

void SceneViewport::beginLookMode(const QPoint& position)
{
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

void SceneViewport::endLookMode()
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

QMatrix4x4 SceneViewport::viewMatrix() const
{
    QMatrix4x4 view;
    view.lookAt(m_cameraPosition, m_cameraPosition + forwardVector(), QVector3D(0.0f, 1.0f, 0.0f));
    return view;
}

QVector3D SceneViewport::screenToWorldRay(const QPoint& screenPoint) const
{
    const float normalizedX = (2.0f * float(screenPoint.x())) / float(width()) - 1.0f;
    const float normalizedY = 1.0f - (2.0f * float(screenPoint.y())) / float(height());

    const QMatrix4x4 inverse = (m_projection * viewMatrix()).inverted();
    const QVector4D nearPoint = inverse * QVector4D(normalizedX, normalizedY, -1.0f, 1.0f);
    const QVector4D farPoint = inverse * QVector4D(normalizedX, normalizedY, 1.0f, 1.0f);
    const QVector3D nearWorld = (nearPoint / nearPoint.w()).toVector3D();
    const QVector3D farWorld = (farPoint / farPoint.w()).toVector3D();
    return (farWorld - nearWorld).normalized();
}

int SceneViewport::pickObject(const QPoint& screenPoint) const
{
    const QVector3D rayOrigin = m_cameraPosition;
    const QVector3D rayDirection = screenToWorldRay(screenPoint);

    float nearestDistance = std::numeric_limits<float>::max();
    int pickedObjectId = -1;

    for (int index = 0; index < m_cubeInstances.size(); ++index) {
        const CubeInstance& cube = m_cubeInstances[index];
        const float radius = 0.9f * std::max({cube.scale.x(), cube.scale.y(), cube.scale.z()});
        const QVector3D meshCenter = (buildModelMatrix(
            cube.position,
            cube.rotation,
            cube.scale,
            cube.pivotOffset) * QVector4D(0.0f, 0.0f, 0.0f, 1.0f)).toVector3D();
        const QVector3D toCenter = meshCenter - rayOrigin;
        const float projection = QVector3D::dotProduct(toCenter, rayDirection);
        if (projection < 0.0f) {
            continue;
        }

        const QVector3D closestPoint = rayOrigin + rayDirection * projection;
        const float distanceSquared = (closestPoint - meshCenter).lengthSquared();
        if (distanceSquared <= radius * radius && projection < nearestDistance) {
            nearestDistance = projection;
            pickedObjectId = cube.objectId;
        }
    }

    for (int index = 0; index < m_staticMeshInstances.size(); ++index) {
        const StaticMeshInstance& mesh = m_staticMeshInstances[index];
        const float radius = qMax(0.25f, mesh.localRadius * std::max({mesh.scale.x(), mesh.scale.y(), mesh.scale.z()}));
        const QVector3D meshCenter = (buildModelMatrix(
            mesh.position,
            mesh.rotation,
            mesh.scale,
            mesh.pivotOffset) * QVector4D(mesh.localCenter, 1.0f)).toVector3D();
        const QVector3D toCenter = meshCenter - rayOrigin;
        const float projection = QVector3D::dotProduct(toCenter, rayDirection);
        if (projection < 0.0f) {
            continue;
        }

        const QVector3D closestPoint = rayOrigin + rayDirection * projection;
        const float distanceSquared = (closestPoint - meshCenter).lengthSquared();
        if (distanceSquared <= radius * radius && projection < nearestDistance) {
            nearestDistance = projection;
            pickedObjectId = mesh.objectId;
        }
    }

    return pickedObjectId;
}

unsigned int SceneViewport::createTextureFromImageFile(const QString& path)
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

void SceneViewport::setSelectedObjectId(int objectId)
{
    if (m_selectedObjectId == objectId) {
        update();
        return;
    }

    m_selectedObjectId = objectId;

    if (m_selectionChangedCallback && !m_suppressSelectionCallback) {
        m_selectionChangedCallback(objectId);
    }

    update();
}
