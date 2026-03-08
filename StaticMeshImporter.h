#pragma once

#include <QVector>
#include <QVector2D>
#include <QVector3D>
#include <QString>

struct ImportedStaticMeshVertex
{
    QVector3D position;
    QVector3D normal;
    QVector3D color;
    QVector2D uv;
};

struct ImportedStaticMeshData
{
    QString sourcePath;
    QString displayName;
    QVector<ImportedStaticMeshVertex> vertices;
    QVector<quint32> indices;
    QVector3D localMinimum {0.0f, 0.0f, 0.0f};
    QVector3D localMaximum {0.0f, 0.0f, 0.0f};
    QVector3D localCenter {0.0f, 0.0f, 0.0f};
    float localRadius = 1.0f;
};

bool loadImportedStaticMesh(const QString& sourcePath, ImportedStaticMeshData& outMesh, QString* errorMessage = nullptr);
