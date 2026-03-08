#include "MainWindow.h"

#include "PivotPointChangerWindow.h"
#include "SceneViewport.h"
#include "SceneHierarchyTree.h"
#include "StaticMeshImporter.h"

#include <algorithm>
#include <memory>
#include <vector>

#include <QDockWidget>
#include <QDrag>
#include <QApplication>
#include <QColorDialog>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMainWindow>
#include <QMouseEvent>
#include <QMimeData>
#include <QMessageBox>
#include <QResizeEvent>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QString>
#include <QStyledItemDelegate>
#include <QStyle>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

namespace
{
class AssetBrowserItemDelegate final : public QStyledItemDelegate
{
public:
    explicit AssetBrowserItemDelegate(QObject* parent = nullptr)
        : QStyledItemDelegate(parent)
    {
    }

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option,
        const QModelIndex& index) const override
    {
        auto* editor = qobject_cast<QLineEdit*>(QStyledItemDelegate::createEditor(parent, option, index));
        if (editor) {
            editor->setAlignment(Qt::AlignCenter);
            editor->setMinimumHeight(24);
        }
        return editor;
    }

    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option,
        const QModelIndex& index) const override
    {
        QStyledItemDelegate::updateEditorGeometry(editor, option, index);

        QRect geometry = editor->geometry();
        geometry.translate(-4, 0);
        geometry.setHeight(geometry.height() + 6);
        editor->setGeometry(geometry);
    }
};

class ScrubSpinBox final : public QDoubleSpinBox
{
public:
    explicit ScrubSpinBox(QWidget* parent = nullptr)
        : QDoubleSpinBox(parent)
    {
        setCursor(Qt::SizeHorCursor);
    }

protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton) {
            m_dragging = true;
            m_dragMoved = false;
            m_dragStartX = int(event->globalPosition().x());
            m_dragStartValue = value();
            setFocus(Qt::MouseFocusReason);
            event->accept();
            return;
        }

        QDoubleSpinBox::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (!m_dragging) {
            QDoubleSpinBox::mouseMoveEvent(event);
            return;
        }

        const int deltaX = int(event->globalPosition().x()) - m_dragStartX;
        if (deltaX != 0) {
            m_dragMoved = true;
            setValue(m_dragStartValue + (double(deltaX) * singleStep()));
        }

        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (m_dragging && event->button() == Qt::LeftButton) {
            m_dragging = false;
            if (!m_dragMoved) {
                selectAll();
            }
            event->accept();
            return;
        }

        QDoubleSpinBox::mouseReleaseEvent(event);
    }

private:
    bool m_dragging = false;
    bool m_dragMoved = false;
    int m_dragStartX = 0;
    double m_dragStartValue = 0.0;
};
}

struct AssetFile
{
    QString name;
    QString sourcePath;
};

struct AssetFolder
{
    QString name;
    AssetFolder* parent = nullptr;
    std::vector<std::unique_ptr<AssetFolder>> children;
    std::vector<AssetFile> files;
};

class AssetBrowserWidget final : public QWidget
{
public:
    explicit AssetBrowserWidget(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        m_backButton = new QPushButton("Back", this);
        m_backButton->setVisible(false);

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        m_list = new QListWidget(this);
        m_list->setViewMode(QListView::IconMode);
        m_list->setResizeMode(QListView::Adjust);
        m_list->setMovement(QListView::Static);
        m_list->setSelectionMode(QAbstractItemView::SingleSelection);
        m_list->setContextMenuPolicy(Qt::CustomContextMenu);
        m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_list->setIconSize(QSize(40, 40));
        m_list->setGridSize(QSize(110, 84));
        m_list->setSpacing(8);
        m_list->setWordWrap(true);
        m_list->setItemDelegate(new AssetBrowserItemDelegate(m_list));
        m_list->installEventFilter(this);
        m_list->viewport()->installEventFilter(this);

        layout->addWidget(m_list, 1);

        connect(m_backButton, &QPushButton::clicked, this, [this]() { goBack(); });
        connect(m_list, &QListWidget::customContextMenuRequested, this,
            [this](const QPoint& position) { showContextMenu(position); });
        connect(m_list, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem* item) { openFolder(item); });
        connect(m_list, &QListWidget::itemChanged, this,
            [this](QListWidgetItem* item) { syncFolderName(item); });

        refreshView();
    }

    QPushButton* backButton() const
    {
        return m_backButton;
    }

    void importModelFile(const QString& sourcePath)
    {
        if (sourcePath.isEmpty()) {
            return;
        }

        QFileInfo fileInfo(sourcePath);
        if (!fileInfo.exists() || !fileInfo.isFile()) {
            return;
        }

        AssetFile file;
        file.name = fileInfo.fileName();
        file.sourcePath = fileInfo.absoluteFilePath();
        m_currentFolder->files.push_back(file);
        refreshView();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == m_list && event->type() == QEvent::KeyPress) {
            auto* keyEvent = static_cast<QKeyEvent*>(event);
            switch (keyEvent->key()) {
            case Qt::Key_F2:
                renameCurrentFolder();
                return true;
            case Qt::Key_Delete:
                deleteCurrentFolder();
                return true;
            default:
                break;
            }
        }

        if (watched == m_list->viewport()) {
            if (event->type() == QEvent::MouseButtonPress) {
                auto* mouseEvent = static_cast<QMouseEvent*>(event);
                if (mouseEvent->button() == Qt::LeftButton) {
                    m_dragStartPosition = mouseEvent->position().toPoint();
                    m_dragItem = m_list->itemAt(m_dragStartPosition);
                }
            } else if (event->type() == QEvent::MouseMove) {
                auto* mouseEvent = static_cast<QMouseEvent*>(event);
                if (!(mouseEvent->buttons() & Qt::LeftButton) || !m_dragItem) {
                    return QWidget::eventFilter(watched, event);
                }

                if ((mouseEvent->position().toPoint() - m_dragStartPosition).manhattanLength()
                    >= QApplication::startDragDistance()) {
                    startItemDrag();
                    return true;
                }
            } else if (event->type() == QEvent::MouseButtonRelease) {
                m_dragItem = nullptr;
            }
        }

        return QWidget::eventFilter(watched, event);
    }

private:
    static constexpr int ItemKindRole = Qt::UserRole + 1;
    static constexpr int FolderRole = Qt::UserRole + 2;
    static constexpr int FilePathRole = Qt::UserRole + 3;

    void showContextMenu(const QPoint& position)
    {
        if (auto* clickedItem = m_list->itemAt(position)) {
            m_list->setCurrentItem(clickedItem);

            if (clickedItem->data(ItemKindRole).toString() == "file") {
                return;
            }

            QMenu menu(m_list);
            menu.addAction("Rename", [this]() { renameCurrentFolder(); });
            menu.addAction("Delete", [this]() { deleteCurrentFolder(); });
            menu.exec(m_list->viewport()->mapToGlobal(position));
            return;
        }

        QMenu menu(m_list);
        menu.addAction("Create New Folder", [this]() { createFolder(); });
        menu.exec(m_list->viewport()->mapToGlobal(position));
    }

    void createFolder()
    {
        auto folder = std::make_unique<AssetFolder>();
        folder->name = "New Folder";
        folder->parent = m_currentFolder;

        AssetFolder* folderPtr = folder.get();
        m_currentFolder->children.push_back(std::move(folder));

        refreshView();
        if (auto* folderItem = itemForFolder(folderPtr)) {
            m_list->setCurrentItem(folderItem);
            m_list->scrollToItem(folderItem);
            m_list->editItem(folderItem);
        }
    }

    void renameCurrentFolder()
    {
        if (auto* current = m_list->currentItem()) {
            m_list->editItem(current);
        }
    }

    void deleteCurrentFolder()
    {
        auto* current = m_list->currentItem();
        if (!current) {
            return;
        }

        const auto folderPtr = folderFromItem(current);
        if (!folderPtr) {
            return;
        }

        auto& siblings = m_currentFolder->children;
        siblings.erase(std::remove_if(siblings.begin(), siblings.end(),
            [folderPtr](const std::unique_ptr<AssetFolder>& candidate) {
                return candidate.get() == folderPtr;
            }), siblings.end());

        refreshView();
    }

    void openFolder(QListWidgetItem* item)
    {
        if (auto* folder = folderFromItem(item)) {
            m_currentFolder = folder;
            refreshView();
        }
    }

    void goBack()
    {
        if (m_currentFolder->parent) {
            m_currentFolder = m_currentFolder->parent;
            refreshView();
        }
    }

    void refreshView()
    {
        m_list->clear();

        for (const auto& folder : m_currentFolder->children) {
            auto* item = new QListWidgetItem(style()->standardIcon(QStyle::SP_DirIcon), folder->name);
            item->setFlags(item->flags() | Qt::ItemIsEditable);
            item->setData(ItemKindRole, "folder");
            item->setData(FolderRole, QVariant::fromValue(quintptr(folder.get())));
            m_list->addItem(item);
        }

        for (const AssetFile& file : m_currentFolder->files) {
            auto* item = new QListWidgetItem(style()->standardIcon(QStyle::SP_FileIcon), file.name);
            item->setData(ItemKindRole, "file");
            item->setData(FilePathRole, file.sourcePath);
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            m_list->addItem(item);
        }

        m_backButton->setVisible(m_currentFolder != &m_rootFolder);
    }

    void syncFolderName(QListWidgetItem* item)
    {
        if (auto* folder = folderFromItem(item)) {
            folder->name = item->text().trimmed().isEmpty() ? "New Folder" : item->text().trimmed();
            item->setText(folder->name);
        }
    }

    QListWidgetItem* itemForFolder(AssetFolder* folder) const
    {
        for (int index = 0; index < m_list->count(); ++index) {
            auto* item = m_list->item(index);
            if (folderFromItem(item) == folder) {
                return item;
            }
        }

        return nullptr;
    }

    AssetFolder* folderFromItem(QListWidgetItem* item) const
    {
        if (!item) {
            return nullptr;
        }

        return reinterpret_cast<AssetFolder*>(item->data(FolderRole).value<quintptr>());
    }

    void startItemDrag()
    {
        if (!m_dragItem || m_dragItem->data(ItemKindRole).toString() != "file") {
            m_dragItem = nullptr;
            return;
        }

        const QString sourcePath = m_dragItem->data(FilePathRole).toString();
        if (sourcePath.isEmpty()) {
            m_dragItem = nullptr;
            return;
        }

        auto* drag = new QDrag(m_list);
        auto* mimeData = new QMimeData;
        mimeData->setData(AssetDragDrop::StaticMeshAssetMimeType, sourcePath.toUtf8());
        mimeData->setUrls({QUrl::fromLocalFile(sourcePath)});
        drag->setMimeData(mimeData);
        drag->setPixmap(m_dragItem->icon().pixmap(40, 40));
        drag->exec(Qt::CopyAction);
        m_dragItem = nullptr;
    }

    QListWidget* m_list = nullptr;
    QPushButton* m_backButton = nullptr;
    AssetFolder m_rootFolder {"Assets"};
    AssetFolder* m_currentFolder = &m_rootFolder;
    QPoint m_dragStartPosition;
    QListWidgetItem* m_dragItem = nullptr;
};

namespace
{
QWidget* wrapPanel(const QString& title, QWidget* body, QWidget* headerAction = nullptr)
{
    auto* panel = new QFrame;
    panel->setObjectName("editorPanel");

    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(14);

    auto* header = new QWidget(panel);
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(10);

    auto* titleLabel = new QLabel(title);
    titleLabel->setObjectName("panelTitle");
    headerLayout->addWidget(titleLabel);
    headerLayout->addStretch(1);

    if (headerAction) {
        headerAction->setParent(header);
        headerLayout->addWidget(headerAction, 0, Qt::AlignRight | Qt::AlignTop);
    }

    layout->addWidget(header);
    layout->addWidget(body, 1);

    return panel;
}

QWidget* insetDockPanel(QWidget* panel, int topMargin)
{
    auto* container = new QWidget;
    auto* layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, topMargin, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(panel, 1);
    return container;
}

}

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle("Aether Editor");
    resize(1560, 920);
    setDockNestingEnabled(false);
    setupMenuBar();

    setCentralWidget(createSceneCenter());
    createMeshAddPanel();

    auto* hierarchyDock = createDock("Scene Hierarchy", createHierarchyPanel());
    auto* inspectorDock = createDock("Inspector", createInspectorPanel());
    auto* assetsDock = createDock("Asset Browser", createAssetsPanel());

    addDockWidget(Qt::LeftDockWidgetArea, hierarchyDock);
    addDockWidget(Qt::RightDockWidgetArea, inspectorDock);
    addDockWidget(Qt::BottomDockWidgetArea, assetsDock);

    hierarchyDock->setMinimumWidth(300);
    inspectorDock->setMinimumWidth(320);
    assetsDock->setMinimumHeight(240);

    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);

    addSceneObject(
        "Ground",
        QVector3D(0.0f, 0.0f, 0.0f),
        QVector3D(0.0f, 0.0f, 0.0f),
        QVector3D(1.0f, 1.0f, 1.0f),
        SceneObjectKind::Ground,
        false);

    applyTheme();
}

void MainWindow::setupMenuBar()
{
    auto* bar = menuBar();
    bar->setNativeMenuBar(false);

    auto* newMenu = bar->addMenu("New");
    newMenu->addAction("Project");
    newMenu->addAction("Scene");
    newMenu->addAction("Folder");

    auto* addMenu = bar->addMenu("Add");
    auto* meshAction = addMenu->addAction("Mesh");
    connect(meshAction, &QAction::triggered, this, [this]() { openMeshAddPanel(); });
    auto* cubeAction = addMenu->addAction("CUBE");
    connect(cubeAction, &QAction::triggered, this, [this]() {
        const int cubeCount = m_sceneObjectCounts.value("Cube", 0);
        const float rowOffset = float(cubeCount / 4) * 2.2f;
        const float columnOffset = float(cubeCount % 4) * 2.2f;

        addSceneObject(
            "Cube",
            QVector3D(-3.3f + columnOffset, 0.5f, -1.2f - rowOffset),
            QVector3D(0.0f, 0.0f, 0.0f),
            QVector3D(1.0f, 1.0f, 1.0f));
    });

    auto* toolsMenu = bar->addMenu("Tools");
    auto* pivotToolAction = toolsMenu->addAction("Pivot Point Changer");
    connect(pivotToolAction, &QAction::triggered, this, [this]() { openPivotPointChangerWindow(); });
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    positionMeshAddPanel();
}

QWidget* MainWindow::createTransformEditorRow(std::array<QDoubleSpinBox*, 3>& editors,
    const QVector3D& initialValue)
{
    auto* row = new QWidget;
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    const std::array<float, 3> values {initialValue.x(), initialValue.y(), initialValue.z()};
    for (int index = 0; index < 3; ++index) {
        auto* spin = new ScrubSpinBox;
        spin->setRange(-9999.0, 9999.0);
        spin->setDecimals(2);
        spin->setSingleStep(0.10);
        spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spin->setValue(values[index]);
        layout->addWidget(spin);
        editors[index] = spin;

        connect(spin, &QDoubleSpinBox::valueChanged, this, [this](double) {
            applyInspectorTransform();
        });
    }

    return row;
}

void MainWindow::createMeshAddPanel()
{
    auto* host = centralWidget();
    if (!host || m_meshAddPanel) {
        return;
    }

    auto* panel = new QFrame(host);
    panel->setObjectName("meshAddPanel");
    panel->hide();

    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(14);

    auto* title = new QLabel("Mesh");
    title->setObjectName("panelTitle");
    layout->addWidget(title, 0, Qt::AlignLeft);

    auto* buttonRow = new QWidget(panel);
    auto* buttonLayout = new QHBoxLayout(buttonRow);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    buttonLayout->setSpacing(12);

    const auto createMeshTypeButton = [buttonRow](const QString& text) {
        auto* button = new QPushButton(text, buttonRow);
        button->setObjectName("meshTypeButton");
        button->setFixedSize(136, 136);
        return button;
    };

    auto* staticMeshButton = createMeshTypeButton("Static Mesh");
    connect(staticMeshButton, &QPushButton::clicked, this, [this]() { openStaticMeshImportDialog(); });
    buttonLayout->addWidget(staticMeshButton);

    buttonLayout->addWidget(createMeshTypeButton("Skeleton Mesh"));
    buttonLayout->addWidget(createMeshTypeButton("Animation Mesh"));

    layout->addWidget(buttonRow);

    m_meshAddPanel = panel;
    positionMeshAddPanel();
}

void MainWindow::openMeshAddPanel()
{
    if (!m_meshAddPanel) {
        createMeshAddPanel();
    }

    if (!m_meshAddPanel) {
        return;
    }

    positionMeshAddPanel();
    m_meshAddPanel->setVisible(!m_meshAddPanel->isVisible());
    if (m_meshAddPanel->isVisible()) {
        m_meshAddPanel->raise();
    }
}

void MainWindow::openStaticMeshImportDialog()
{
    const QString selectedPath = QFileDialog::getOpenFileName(
        this,
        "Import Static Mesh",
        QString(),
        "3D Models (*.fbx *.obj *.blend *.dae *.gltf *.glb *.3ds *.stl *.ply *.x *.lwo *.lws *.abc *.usd *.usda *.usdc *.usdz *.dxf);;All Files (*.*)");

    if (selectedPath.isEmpty() || !m_assetBrowser) {
        return;
    }

    m_assetBrowser->importModelFile(selectedPath);
    if (m_meshAddPanel) {
        m_meshAddPanel->hide();
    }
}

void MainWindow::positionMeshAddPanel()
{
    if (!m_meshAddPanel || !centralWidget()) {
        return;
    }

    const QSize panelSize(500, 220);
    const QRect hostRect = centralWidget()->rect();
    const int x = qMax(24, (hostRect.width() - panelSize.width()) / 2);
    const int y = qMax(24, (hostRect.height() - panelSize.height()) / 2);
    m_meshAddPanel->setGeometry(x, y, panelSize.width(), panelSize.height());
}

int MainWindow::addSceneObject(const QString& baseName, const QVector3D& position,
    const QVector3D& rotation, const QVector3D& scale, SceneObjectKind kind, bool selectInHierarchy)
{
    if (!m_sceneViewport && kind == SceneObjectKind::Cube) {
        return -1;
    }

    SceneObject object;
    object.kind = kind;
    if (kind == SceneObjectKind::Ground) {
        object.color = QVector3D(1.0f, 1.0f, 1.0f);
    }
    object.baseName = baseName;
    const int nextIndex = ++m_sceneObjectCounts[baseName];
    object.displayName = (nextIndex == 1)
        ? baseName
        : QString("%1 %2").arg(baseName).arg(nextIndex);
    object.position = position;
    object.rotation = rotation;
    object.scale = scale;
    const int objectId = ++m_nextSceneObjectId;
    if (kind == SceneObjectKind::Cube) {
        object.viewportCubeIndex = m_sceneViewport->addCube({objectId, position, rotation, scale, object.pivotOffset, object.color});
    } else if (kind == SceneObjectKind::Ground && m_sceneViewport) {
        m_sceneViewport->updateGroundTransform(position, rotation, scale);
        m_sceneViewport->updateGroundPivot(object.pivotOffset);
        m_sceneViewport->updateGroundColor(object.color);
    }
    m_sceneObjects.insert(objectId, object);
    addSceneObjectEntry(objectId, selectInHierarchy);
    return objectId;
}

int MainWindow::addStaticMeshSceneObject(const QString& sourcePath, const ImportedStaticMeshData& meshData,
    const QVector3D& position, const QVector3D& rotation, const QVector3D& scale, bool selectInHierarchy)
{
    if (!m_sceneViewport) {
        return -1;
    }

    SceneObject object;
    object.kind = SceneObjectKind::StaticMesh;
    object.baseName = QFileInfo(meshData.displayName).completeBaseName();
    if (object.baseName.isEmpty()) {
        object.baseName = "Static Mesh";
    }
    const int nextIndex = ++m_sceneObjectCounts[object.baseName];
    object.displayName = (nextIndex == 1)
        ? object.baseName
        : QString("%1 %2").arg(object.baseName).arg(nextIndex);
    object.position = position;
    object.rotation = rotation;
    object.scale = scale;
    object.staticMeshLocalCenter = meshData.localCenter;
    object.pivotOffset = meshData.localCenter;
    object.color = QVector3D(1.0f, 1.0f, 1.0f);
    object.sourcePath = sourcePath;

    const int objectId = ++m_nextSceneObjectId;
    object.viewportStaticMeshIndex = m_sceneViewport->addStaticMesh({
        objectId,
        object.position,
        object.rotation,
        object.scale,
        object.pivotOffset,
        object.color,
        meshData.vertices,
        meshData.indices,
        meshData.localCenter,
        meshData.localRadius
    });

    m_sceneObjects.insert(objectId, object);
    addSceneObjectEntry(objectId, selectInHierarchy);
    return objectId;
}

void MainWindow::addStaticMeshSceneObjectFromAsset(const QString& sourcePath)
{
    ImportedStaticMeshData meshData;
    QString errorMessage;
    if (!loadImportedStaticMesh(sourcePath, meshData, &errorMessage)) {
        QMessageBox::warning(
            this,
            "Static Mesh Import Failed",
            errorMessage.isEmpty() ? "The selected mesh file could not be imported." : errorMessage);
        return;
    }

    int staticMeshCount = 0;
    for (auto it = m_sceneObjects.constBegin(); it != m_sceneObjects.constEnd(); ++it) {
        if (it.value().kind == SceneObjectKind::StaticMesh) {
            ++staticMeshCount;
        }
    }

    const float rowOffset = float(staticMeshCount / 4) * 3.2f;
    const float columnOffset = float(staticMeshCount % 4) * 3.2f;
    const QVector3D spawnPosition(
        -4.8f + columnOffset,
        -meshData.localMinimum.y(),
        -5.5f - rowOffset);

    addStaticMeshSceneObject(
        sourcePath,
        meshData,
        spawnPosition,
        QVector3D(0.0f, 0.0f, 0.0f),
        QVector3D(1.0f, 1.0f, 1.0f));
}

void MainWindow::addSceneObjectEntry(int objectId, bool selectItem)
{
    if (!m_sceneHierarchy || !m_sceneObjects.contains(objectId)) {
        return;
    }

    const SceneObject& object = m_sceneObjects[objectId];

    auto* item = new QTreeWidgetItem(QStringList(object.displayName));
    item->setData(0, Qt::UserRole, objectId);
    m_sceneHierarchy->addTopLevelItem(item);
    if (selectItem) {
        m_sceneHierarchy->setCurrentItem(item);
        m_sceneHierarchy->scrollToItem(item);
    }
}

void MainWindow::selectSceneObjectInHierarchy(int objectId)
{
    if (!m_sceneHierarchy) {
        return;
    }

    if (objectId < 0) {
        const QSignalBlocker blocker(m_sceneHierarchy);
        m_sceneHierarchy->clearSelection();
        m_sceneHierarchy->setCurrentItem(nullptr);
        updateInspectorFromSelection();
        return;
    }

    for (int index = 0; index < m_sceneHierarchy->topLevelItemCount(); ++index) {
        auto* item = m_sceneHierarchy->topLevelItem(index);
        if (item && item->data(0, Qt::UserRole).toInt() == objectId) {
            const QSignalBlocker blocker(m_sceneHierarchy);
            m_sceneHierarchy->setCurrentItem(item);
            m_sceneHierarchy->scrollToItem(item);
            updateInspectorFromSelection();
            return;
        }
    }
}

void MainWindow::updateInspectorFromSelection()
{
    if (!m_inspectorSelectionLabel || !m_inspectorTransformSection || !m_inspectorDetailsPanel
        || !m_inspectorColorPanel || !m_inspectorColorButton) {
        return;
    }

    const auto* currentItem = m_sceneHierarchy ? m_sceneHierarchy->currentItem() : nullptr;
    if (!currentItem) {
        m_selectedSceneObjectId = -1;
        m_inspectorDetailsPanel->hide();
        m_inspectorColorPanel->hide();
        return;
    }

    m_selectedSceneObjectId = currentItem->data(0, Qt::UserRole).toInt();
    if (!m_sceneObjects.contains(m_selectedSceneObjectId)) {
        m_selectedSceneObjectId = -1;
        m_inspectorDetailsPanel->hide();
        m_inspectorColorPanel->hide();
        return;
    }

    const SceneObject& object = m_sceneObjects[m_selectedSceneObjectId];
    m_inspectorSelectionLabel->setText(object.displayName);
    m_inspectorDetailsPanel->show();
    const bool supportsTransform = object.kind == SceneObjectKind::Cube
        || object.kind == SceneObjectKind::Ground
        || object.kind == SceneObjectKind::StaticMesh;
    m_inspectorColorPanel->setVisible(true);
    m_inspectorTransformSection->setEnabled(supportsTransform);

    m_updatingInspector = true;
    const QSignalBlocker positionBlockX(m_positionEditors[0]);
    const QSignalBlocker positionBlockY(m_positionEditors[1]);
    const QSignalBlocker positionBlockZ(m_positionEditors[2]);
    const QSignalBlocker rotationBlockX(m_rotationEditors[0]);
    const QSignalBlocker rotationBlockY(m_rotationEditors[1]);
    const QSignalBlocker rotationBlockZ(m_rotationEditors[2]);
    const QSignalBlocker scaleBlockX(m_scaleEditors[0]);
    const QSignalBlocker scaleBlockY(m_scaleEditors[1]);
    const QSignalBlocker scaleBlockZ(m_scaleEditors[2]);

    m_positionEditors[0]->setValue(object.position.x());
    m_positionEditors[1]->setValue(object.position.y());
    m_positionEditors[2]->setValue(object.position.z());
    m_rotationEditors[0]->setValue(object.rotation.x());
    m_rotationEditors[1]->setValue(object.rotation.y());
    m_rotationEditors[2]->setValue(object.rotation.z());
    m_scaleEditors[0]->setValue(object.scale.x());
    m_scaleEditors[1]->setValue(object.scale.y());
    m_scaleEditors[2]->setValue(object.scale.z());
    updateInspectorColorButton(QColor::fromRgbF(object.color.x(), object.color.y(), object.color.z()));
    if (m_inspectorImageButton) {
        m_inspectorImageButton->setText(object.texturePath.isEmpty()
            ? "Upload Image"
            : QFileInfo(object.texturePath).fileName());
    }
    m_updatingInspector = false;
}

void MainWindow::applyInspectorTransform()
{
    if (m_updatingInspector || m_selectedSceneObjectId < 0 || !m_sceneObjects.contains(m_selectedSceneObjectId)) {
        return;
    }

    SceneObject& object = m_sceneObjects[m_selectedSceneObjectId];
    if (object.kind != SceneObjectKind::Cube
        && object.kind != SceneObjectKind::Ground
        && object.kind != SceneObjectKind::StaticMesh) {
        return;
    }

    object.position = QVector3D(
        float(m_positionEditors[0]->value()),
        float(m_positionEditors[1]->value()),
        float(m_positionEditors[2]->value()));
    object.rotation = QVector3D(
        float(m_rotationEditors[0]->value()),
        float(m_rotationEditors[1]->value()),
        float(m_rotationEditors[2]->value()));
    object.scale = QVector3D(
        float(m_scaleEditors[0]->value()),
        float(m_scaleEditors[1]->value()),
        float(m_scaleEditors[2]->value()));

    if (m_sceneViewport && object.kind == SceneObjectKind::Cube) {
        m_sceneViewport->updateCubeTransform(
            object.viewportCubeIndex,
            object.position,
            object.rotation,
            object.scale);
    } else if (m_sceneViewport && object.kind == SceneObjectKind::StaticMesh) {
        m_sceneViewport->updateStaticMeshTransform(
            object.viewportStaticMeshIndex,
            object.position,
            object.rotation,
            object.scale);
    } else if (m_sceneViewport && object.kind == SceneObjectKind::Ground) {
        m_sceneViewport->updateGroundTransform(
            object.position,
            object.rotation,
            object.scale);
    }

}

void MainWindow::openInspectorColorDialog()
{
    if (m_selectedSceneObjectId < 0 || !m_sceneObjects.contains(m_selectedSceneObjectId)) {
        return;
    }

    const SceneObject& currentObject = m_sceneObjects[m_selectedSceneObjectId];
    const QColor initialColor = QColor::fromRgbF(
        currentObject.color.x(),
        currentObject.color.y(),
        currentObject.color.z());

    const QColor selectedColor = QColorDialog::getColor(
        initialColor,
        this,
        "Select Colour",
        QColorDialog::ShowAlphaChannel | QColorDialog::DontUseNativeDialog);

    if (!selectedColor.isValid()) {
        return;
    }

    SceneObject& object = m_sceneObjects[m_selectedSceneObjectId];
    object.color = QVector3D(
        float(selectedColor.redF()),
        float(selectedColor.greenF()),
        float(selectedColor.blueF()));

    if (m_sceneViewport && object.kind == SceneObjectKind::Cube) {
        m_sceneViewport->updateCubeColor(object.viewportCubeIndex, object.color);
    } else if (m_sceneViewport && object.kind == SceneObjectKind::StaticMesh) {
        m_sceneViewport->updateStaticMeshColor(object.viewportStaticMeshIndex, object.color);
    } else if (m_sceneViewport && object.kind == SceneObjectKind::Ground) {
        m_sceneViewport->updateGroundColor(object.color);
    }

    updateInspectorColorButton(selectedColor);

}

void MainWindow::openInspectorImageDialog()
{
    if (m_selectedSceneObjectId < 0 || !m_sceneObjects.contains(m_selectedSceneObjectId)) {
        return;
    }

    const QString imagePath = QFileDialog::getOpenFileName(
        this,
        "Select Image",
        QString(),
        "Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif *.tif *.tiff *.ico *.pbm *.pgm *.ppm *.xbm *.xpm);;All Files (*.*)");
    if (imagePath.isEmpty()) {
        return;
    }

    SceneObject& object = m_sceneObjects[m_selectedSceneObjectId];
    object.texturePath = imagePath;

    if (m_inspectorImageButton) {
        m_inspectorImageButton->setText(QFileInfo(imagePath).fileName());
    }

    if (m_sceneViewport && object.kind == SceneObjectKind::Cube) {
        m_sceneViewport->updateCubeTexture(object.viewportCubeIndex, imagePath);
    } else if (m_sceneViewport && object.kind == SceneObjectKind::StaticMesh) {
        m_sceneViewport->updateStaticMeshTexture(object.viewportStaticMeshIndex, imagePath);
    } else if (m_sceneViewport && object.kind == SceneObjectKind::Ground) {
        m_sceneViewport->updateGroundTexture(imagePath);
    }

}

void MainWindow::openPivotPointChangerWindow()
{
    if (!m_pivotPointChangerWindow) {
        m_pivotPointChangerWindow = new PivotPointChangerWindow;
        m_pivotPointChangerWindow->setApplyPivotCallback([this](int objectId, const QVector3D& pivotOffset) {
            applyPivotPointFromTool(objectId, pivotOffset);
        });
    }

    m_pivotPointChangerWindow->setSceneItems(buildPivotToolItems());
    m_pivotPointChangerWindow->show();
    m_pivotPointChangerWindow->raise();
    m_pivotPointChangerWindow->activateWindow();
}

void MainWindow::applyPivotPointFromTool(int objectId, const QVector3D& pivotOffset)
{
    if (!m_sceneObjects.contains(objectId)) {
        return;
    }

    SceneObject& object = m_sceneObjects[objectId];
    object.pivotOffset = pivotOffset;

    if (m_sceneViewport) {
        if (object.kind == SceneObjectKind::Cube) {
            m_sceneViewport->updateCubePivot(object.viewportCubeIndex, object.pivotOffset);
            m_sceneViewport->updateCubeTransform(object.viewportCubeIndex, object.position, object.rotation, object.scale);
        } else if (object.kind == SceneObjectKind::StaticMesh) {
            m_sceneViewport->updateStaticMeshPivot(object.viewportStaticMeshIndex, object.pivotOffset);
            m_sceneViewport->updateStaticMeshTransform(object.viewportStaticMeshIndex, object.position, object.rotation, object.scale);
        } else if (object.kind == SceneObjectKind::Ground) {
            m_sceneViewport->updateGroundPivot(object.pivotOffset);
            m_sceneViewport->updateGroundTransform(object.position, object.rotation, object.scale);
        }
    }

    if (m_selectedSceneObjectId == objectId) {
        updateInspectorFromSelection();
    }

}

QVector<PivotToolItem> MainWindow::buildPivotToolItems() const
{
    QVector<PivotToolItem> items;
    items.reserve(m_sceneObjects.size());

    for (auto it = m_sceneObjects.constBegin(); it != m_sceneObjects.constEnd(); ++it) {
        const SceneObject& object = it.value();
        items.push_back({
            it.key(),
            object.kind == SceneObjectKind::Ground,
            object.kind == SceneObjectKind::StaticMesh,
            object.displayName,
            object.position,
            object.rotation,
            object.scale,
            object.pivotOffset,
            object.staticMeshLocalCenter,
            object.color,
            object.sourcePath,
            object.texturePath
        });
    }

    std::sort(items.begin(), items.end(), [](const PivotToolItem& left, const PivotToolItem& right) {
        return left.objectId < right.objectId;
    });

    return items;
}

void MainWindow::updateInspectorColorButton(const QColor& color)
{
    if (!m_inspectorColorButton) {
        return;
    }

    const QString colorHex = color.name(QColor::HexRgb).toUpper();
    m_inspectorColorButton->setText(colorHex);
    m_inspectorColorButton->setStyleSheet(QString(
        "QPushButton {"
        "background: %1;"
        "color: %2;"
        "border: 1px solid #31445f;"
        "border-radius: 14px;"
        "padding: 10px 14px;"
        "font-weight: 700;"
        "} "
        "QPushButton:hover { background: %3; }")
        .arg(color.name(QColor::HexRgb))
        .arg(color.lightnessF() > 0.55 ? "#11161d" : "#eff5ff")
        .arg(color.lighter(110).name(QColor::HexRgb)));
}

QDockWidget* MainWindow::createDock(const QString& name, QWidget* content)
{
    auto* dock = new QDockWidget(name, this);
    dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    dock->setTitleBarWidget(new QWidget(dock));
    dock->setWidget(content);
    return dock;
}

QWidget* MainWindow::createHierarchyPanel()
{
    m_sceneHierarchy = new SceneHierarchyTree;
    m_sceneHierarchy->setHeaderHidden(true);
    m_sceneHierarchy->setSelectionMode(QAbstractItemView::SingleSelection);
    m_sceneHierarchy->setRootIsDecorated(false);
    m_sceneHierarchy->setItemsExpandable(false);
    m_sceneHierarchy->setIndentation(0);
    m_sceneHierarchy->setFocusPolicy(Qt::NoFocus);
    m_sceneHierarchy->setStaticMeshDropCallback([this](const QString& sourcePath) {
        addStaticMeshSceneObjectFromAsset(sourcePath);
    });
    connect(m_sceneHierarchy, &QTreeWidget::currentItemChanged, this,
        [this](QTreeWidgetItem* current, QTreeWidgetItem*) {
            updateInspectorFromSelection();
            if (m_sceneViewport) {
                const int objectId = current ? current->data(0, Qt::UserRole).toInt() : -1;
                m_sceneViewport->selectObjectById(objectId);
            }
        });

    auto* panel = wrapPanel("Scene Hierarchy", m_sceneHierarchy);
    panel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    return insetDockPanel(panel, 18);
}

QWidget* MainWindow::createInspectorPanel()
{
    auto* body = new QWidget;
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    auto* detailsPanel = new QFrame;
    detailsPanel->setObjectName("inspectorDetailsField");
    auto* detailsLayout = new QVBoxLayout(detailsPanel);
    detailsLayout->setContentsMargins(14, 14, 14, 14);
    detailsLayout->setSpacing(14);
    detailsPanel->hide();
    m_inspectorDetailsPanel = detailsPanel;

    auto* selectionLabel = new QLabel;
    selectionLabel->setObjectName("inspectorSelectionLabel");
    m_inspectorSelectionLabel = selectionLabel;

    auto* transformSection = new QWidget;
    auto* transformForm = new QFormLayout(transformSection);
    transformForm->setContentsMargins(0, 0, 0, 0);
    transformForm->setSpacing(12);
    transformForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignTop);

    auto* locationLabel = new QLabel("Location");
    locationLabel->setObjectName("inspectorFieldLabel");
    auto* rotationLabel = new QLabel("Rotation");
    rotationLabel->setObjectName("inspectorFieldLabel");
    auto* sizeLabel = new QLabel("Size");
    sizeLabel->setObjectName("inspectorFieldLabel");

    transformForm->addRow(locationLabel, createTransformEditorRow(m_positionEditors, QVector3D(0.0f, 0.0f, 0.0f)));
    transformForm->addRow(rotationLabel, createTransformEditorRow(m_rotationEditors, QVector3D(0.0f, 0.0f, 0.0f)));
    transformForm->addRow(sizeLabel, createTransformEditorRow(m_scaleEditors, QVector3D(1.0f, 1.0f, 1.0f)));
    transformSection->setEnabled(false);
    m_inspectorTransformSection = transformSection;

    auto* colorPanel = new QFrame;
    colorPanel->setObjectName("inspectorDetailsField");
    auto* colorLayout = new QVBoxLayout(colorPanel);
    colorLayout->setContentsMargins(14, 14, 14, 14);
    colorLayout->setSpacing(12);
    colorPanel->hide();
    m_inspectorColorPanel = colorPanel;

    auto* colourTitle = new QLabel("Colour");
    colourTitle->setObjectName("panelTitle");
    colorLayout->addWidget(colourTitle);

    auto* colorButton = new QPushButton("Pick Colour");
    m_inspectorColorButton = colorButton;
    connect(colorButton, &QPushButton::clicked, this, [this]() { openInspectorColorDialog(); });
    colorLayout->addWidget(colorButton);

    auto* imageButton = new QPushButton("Upload Image");
    m_inspectorImageButton = imageButton;
    connect(imageButton, &QPushButton::clicked, this, [this]() { openInspectorImageDialog(); });
    colorLayout->addWidget(imageButton);

    detailsLayout->addWidget(selectionLabel);
    detailsLayout->addWidget(transformSection);

    layout->addWidget(detailsPanel);
    layout->addWidget(colorPanel);
    layout->addStretch(1);

    auto* panel = wrapPanel("Inspector", body);
    panel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    return insetDockPanel(panel, 18);
}

QWidget* MainWindow::createAssetsPanel()
{
    m_assetBrowser = new AssetBrowserWidget;
    return wrapPanel("Asset Browser", m_assetBrowser, m_assetBrowser->backButton());
}

QWidget* MainWindow::createSceneCenter()
{
    auto* center = new QWidget;
    auto* layout = new QVBoxLayout(center);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(0);

    auto* viewportFrame = new QFrame;
    viewportFrame->setObjectName("viewportFrame");
    auto* viewportLayout = new QVBoxLayout(viewportFrame);
    viewportLayout->setContentsMargins(14, 14, 14, 14);
    m_sceneViewport = new SceneViewport;
    m_sceneViewport->setSelectionChangedCallback([this](int objectId) {
        selectSceneObjectInHierarchy(objectId);
    });
    m_sceneViewport->setCubeTransformChangedCallback([this](int objectId, const QVector3D& position,
                                                     const QVector3D& rotation, const QVector3D& scale) {
        if (!m_sceneObjects.contains(objectId)) {
            return;
        }

        SceneObject& object = m_sceneObjects[objectId];
        object.position = position;
        object.rotation = rotation;
        object.scale = scale;
        if (m_selectedSceneObjectId == objectId) {
            updateInspectorFromSelection();
        }
    });
    viewportLayout->addWidget(m_sceneViewport, 1);

    layout->addWidget(viewportFrame, 1);

    return center;
}

void MainWindow::applyTheme()
{
    setStyleSheet(R"(
        QMainWindow {
            background: #11161d;
        }

        QDockWidget {
            border: none;
        }

        #editorPanel, #viewportFrame {
            background: #171d26;
            border: 1px solid #242d39;
            border-radius: 18px;
        }

        #viewportFrame {
            background: #131922;
        }

        #panelTitle {
            color: #eef4ff;
            font-size: 15px;
            font-weight: 600;
        }

        #inspectorDetailsField {
            background: #0f141b;
            border: 1px solid #283240;
            border-radius: 14px;
        }

        QLabel#inspectorSelectionLabel {
            color: #eef4ff;
            font-size: 15px;
            font-weight: 700;
        }

        QListWidget, QLineEdit, QDoubleSpinBox {
            background: #0f141b;
            color: #dbe5f2;
            border: 1px solid #283240;
            border-radius: 14px;
            padding: 8px 10px;
            selection-background-color: #2f6fed;
            selection-color: white;
        }

        QTreeWidget {
            background: #0f141b;
            color: #dbe5f2;
            border: 1px solid #283240;
            border-radius: 14px;
            padding: 8px;
            outline: 0;
            show-decoration-selected: 0;
        }

        QTreeWidget::item {
            background: transparent;
            border: 1px solid transparent;
            border-radius: 12px;
            padding: 10px 12px;
            margin: 4px 0;
        }

        QTreeWidget::item:selected {
            background: #1c2735;
            border: 1px solid #31445f;
            color: #eef4ff;
            padding: 14px 12px;
        }

        QListWidget::item {
            padding: 6px;
            border-radius: 10px;
        }

        QGroupBox {
            color: #dbe5f2;
            font-weight: 600;
            border: 1px solid #283240;
            border-radius: 16px;
            margin-top: 14px;
            padding: 18px 14px 14px 14px;
            background: #121822;
        }

        QGroupBox::title {
            subcontrol-origin: margin;
            left: 12px;
            padding: 0 6px;
        }

        QLabel {
            color: #b7c4d3;
        }

        QLabel#inspectorFieldLabel {
            color: #dbe5f2;
            font-size: 13px;
            font-weight: 900;
            min-height: 0px;
            padding-top: 0px;
            padding-bottom: 8px;
        }

        QFrame#meshAddPanel {
            background: #171d26;
            border: 1px solid #242d39;
            border-radius: 24px;
        }

        QMenuBar {
            background: #171d26;
            color: #eef4ff;
            border-bottom: 1px solid #242d39;
            padding: 4px 10px;
        }

        QMenuBar::item {
            background: transparent;
            padding: 6px 10px;
        }

        QMenuBar::item:selected {
            background: #1f2833;
        }

        QMenu {
            background: #171d26;
            color: #eef4ff;
            border: 1px solid #283240;
        }

        QMenu::item {
            padding: 7px 24px;
        }

        QMenu::item:selected {
            background: #203047;
        }

        QPushButton {
            background: #203047;
            color: #eff5ff;
            border: 1px solid #31445f;
            border-radius: 14px;
            padding: 9px 16px;
            font-weight: 600;
        }

        QPushButton:hover {
            background: #2a3f5d;
        }

        QPushButton#meshTypeButton {
            background: #111823;
            color: #eef4ff;
            border: 1px solid #31445f;
            border-radius: 24px;
            padding: 14px;
            font-size: 15px;
            font-weight: 700;
            text-align: center;
        }

        QPushButton#meshTypeButton:hover {
            background: #1b2737;
        }

        QAbstractSpinBox::up-button,
        QAbstractSpinBox::down-button {
            width: 0px;
            border: none;
        }
    )");
}
