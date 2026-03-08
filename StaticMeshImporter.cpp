#include "StaticMeshImporter.h"

#include <algorithm>
#include <cmath>

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

namespace
{
QVector3D toVector3D(const aiVector3D& value)
{
    return {value.x, value.y, value.z};
}

QVector2D toVector2D(const aiVector3D& value)
{
    return {value.x, value.y};
}

aiVector3D transformPosition(const aiMatrix4x4& transform, const aiVector3D& position)
{
    return transform * position;
}

aiVector3D transformNormal(const aiMatrix4x4& transform, const aiVector3D& normal)
{
    aiMatrix3x3 normalMatrix(transform);
    normalMatrix.Inverse().Transpose();
    return normalMatrix * normal;
}

void appendMesh(const aiScene* scene, const aiNode* node, const aiMatrix4x4& parentTransform,
    ImportedStaticMeshData& outMesh)
{
    const aiMatrix4x4 accumulatedTransform = parentTransform * node->mTransformation;

    for (unsigned int meshIndex = 0; meshIndex < node->mNumMeshes; ++meshIndex) {
        const aiMesh* mesh = scene->mMeshes[node->mMeshes[meshIndex]];
        if (!mesh || mesh->mNumVertices == 0) {
            continue;
        }

        const quint32 vertexBase = quint32(outMesh.vertices.size());
        outMesh.vertices.reserve(outMesh.vertices.size() + int(mesh->mNumVertices));

        for (unsigned int vertexIndex = 0; vertexIndex < mesh->mNumVertices; ++vertexIndex) {
            const aiVector3D transformedPosition = transformPosition(accumulatedTransform, mesh->mVertices[vertexIndex]);
            aiVector3D transformedNormal(0.0f, 1.0f, 0.0f);
            if (mesh->HasNormals()) {
                transformedNormal = transformNormal(accumulatedTransform, mesh->mNormals[vertexIndex]);
                transformedNormal.Normalize();
            }

            const aiVector3D uv = mesh->HasTextureCoords(0)
                ? mesh->mTextureCoords[0][vertexIndex]
                : aiVector3D(0.0f, 0.0f, 0.0f);

            outMesh.vertices.push_back({
                toVector3D(transformedPosition),
                toVector3D(transformedNormal),
                QVector3D(1.0f, 1.0f, 1.0f),
                toVector2D(uv)
            });
        }

        for (unsigned int faceIndex = 0; faceIndex < mesh->mNumFaces; ++faceIndex) {
            const aiFace& face = mesh->mFaces[faceIndex];
            if (face.mNumIndices < 3) {
                continue;
            }

            for (unsigned int triIndex = 1; triIndex + 1 < face.mNumIndices; ++triIndex) {
                outMesh.indices.push_back(vertexBase + face.mIndices[0]);
                outMesh.indices.push_back(vertexBase + face.mIndices[triIndex]);
                outMesh.indices.push_back(vertexBase + face.mIndices[triIndex + 1]);
            }
        }
    }

    for (unsigned int childIndex = 0; childIndex < node->mNumChildren; ++childIndex) {
        appendMesh(scene, node->mChildren[childIndex], accumulatedTransform, outMesh);
    }
}
}

bool loadImportedStaticMesh(const QString& sourcePath, ImportedStaticMeshData& outMesh, QString* errorMessage)
{
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(
        sourcePath.toStdString(),
        aiProcess_Triangulate
            | aiProcess_JoinIdenticalVertices
            | aiProcess_GenSmoothNormals
            | aiProcess_GenUVCoords
            | aiProcess_ImproveCacheLocality
            | aiProcess_FlipUVs
            | aiProcess_ValidateDataStructure);

    if (!scene || !scene->mRootNode) {
        if (errorMessage) {
            *errorMessage = QString::fromUtf8(importer.GetErrorString());
        }
        return false;
    }

    ImportedStaticMeshData meshData;
    meshData.sourcePath = sourcePath;
    meshData.displayName = sourcePath.section('/', -1).section('\\', -1);

    appendMesh(scene, scene->mRootNode, aiMatrix4x4(), meshData);

    if (meshData.vertices.isEmpty() || meshData.indices.isEmpty()) {
        if (errorMessage) {
            *errorMessage = "No mesh geometry found in file.";
        }
        return false;
    }

    QVector3D minimum = meshData.vertices.first().position;
    QVector3D maximum = minimum;
    for (const ImportedStaticMeshVertex& vertex : meshData.vertices) {
        minimum.setX(std::min(minimum.x(), vertex.position.x()));
        minimum.setY(std::min(minimum.y(), vertex.position.y()));
        minimum.setZ(std::min(minimum.z(), vertex.position.z()));
        maximum.setX(std::max(maximum.x(), vertex.position.x()));
        maximum.setY(std::max(maximum.y(), vertex.position.y()));
        maximum.setZ(std::max(maximum.z(), vertex.position.z()));
    }

    meshData.localMinimum = minimum;
    meshData.localMaximum = maximum;
    meshData.localCenter = (minimum + maximum) * 0.5f;
    float radiusSquared = 0.0f;
    for (const ImportedStaticMeshVertex& vertex : meshData.vertices) {
        radiusSquared = std::max(radiusSquared, (vertex.position - meshData.localCenter).lengthSquared());
    }
    meshData.localRadius = std::sqrt(radiusSquared);

    outMesh = std::move(meshData);
    return true;
}
