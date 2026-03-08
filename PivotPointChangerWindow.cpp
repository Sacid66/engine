#include "PivotPointChangerWindow.h"

#include "PivotPreviewWidget.h"

#include <QDoubleSpinBox>
#include <QFrame>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

namespace
{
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

QWidget* wrapToolPanel(const QString& title, QWidget* body)
{
    auto* panel = new QFrame;
    panel->setObjectName("toolPanel");

    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(14);

    auto* titleLabel = new QLabel(title);
    titleLabel->setObjectName("toolTitle");
    layout->addWidget(titleLabel);
    layout->addWidget(body, 1);

    return panel;
}
}

PivotPointChangerWindow::PivotPointChangerWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle("Pivot Point Changer");
    resize(1180, 760);

    auto* center = new QWidget;
    auto* layout = new QHBoxLayout(center);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(18);

    auto* leftBody = new QWidget;
    auto* leftLayout = new QVBoxLayout(leftBody);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(14);

    auto* selectButton = new QPushButton("Select Item");
    m_selectItemButton = selectButton;
    connect(selectButton, &QPushButton::clicked, this, [this]() { openItemMenu(); });
    leftLayout->addWidget(selectButton);

    auto* selectedLabel = new QLabel("No item selected");
    selectedLabel->setObjectName("pivotItemLabel");
    m_selectedItemLabel = selectedLabel;
    leftLayout->addWidget(selectedLabel);

    auto* pivotPanel = new QFrame;
    pivotPanel->setObjectName("pivotInnerPanel");
    m_pivotEditorPanel = pivotPanel;
    auto* pivotLayout = new QVBoxLayout(pivotPanel);
    pivotLayout->setContentsMargins(14, 14, 14, 14);
    pivotLayout->setSpacing(12);

    auto* pivotTitle = new QLabel("Offset From Mesh Center");
    pivotTitle->setObjectName("toolTitle");
    pivotLayout->addWidget(pivotTitle);

    auto* pivotForm = new QFormLayout;
    pivotForm->setContentsMargins(0, 0, 0, 0);
    pivotForm->setSpacing(12);
    pivotForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignTop);

    auto* xLabel = new QLabel("X");
    xLabel->setObjectName("pivotAxisLabel");
    auto* yLabel = new QLabel("Y");
    yLabel->setObjectName("pivotAxisLabel");
    auto* zLabel = new QLabel("Z");
    zLabel->setObjectName("pivotAxisLabel");

    auto* axisX = new ScrubSpinBox;
    auto* axisY = new ScrubSpinBox;
    auto* axisZ = new ScrubSpinBox;
    const auto configureAxis = [this](ScrubSpinBox* spin) {
        spin->setRange(-9999.0, 9999.0);
        spin->setDecimals(2);
        spin->setSingleStep(0.05);
        spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this](double) { updatePreviewFromEditors(); });
    };
    configureAxis(axisX);
    configureAxis(axisY);
    configureAxis(axisZ);
    m_pivotEditors = {axisX, axisY, axisZ};

    pivotForm->addRow(xLabel, axisX);
    pivotForm->addRow(yLabel, axisY);
    pivotForm->addRow(zLabel, axisZ);
    pivotLayout->addLayout(pivotForm);

    auto* applyButton = new QPushButton("Apply");
    m_applyButton = applyButton;
    connect(applyButton, &QPushButton::clicked, this, [this]() { applyPivotPoint(); });
    pivotLayout->addWidget(applyButton);

    auto* applyStatusLabel = new QLabel;
    applyStatusLabel->setObjectName("applyStatusLabel");
    applyStatusLabel->hide();
    m_applyStatusLabel = applyStatusLabel;
    pivotLayout->addWidget(applyStatusLabel);

    pivotPanel->hide();
    leftLayout->addWidget(pivotPanel);
    leftLayout->addStretch(1);

    auto* leftPanel = wrapToolPanel("Pivot Tool", leftBody);
    leftPanel->setMinimumWidth(320);

    auto* previewFrame = new QFrame;
    previewFrame->setObjectName("previewFrame");
    auto* previewLayout = new QVBoxLayout(previewFrame);
    previewLayout->setContentsMargins(14, 14, 14, 14);

    m_previewWidget = new PivotPreviewWidget;
    previewLayout->addWidget(m_previewWidget, 1);

    auto* rightPanel = wrapToolPanel("3D Preview", previewFrame);

    layout->addWidget(leftPanel);
    layout->addWidget(rightPanel, 1);

    setCentralWidget(center);
    applyTheme();
}

void PivotPointChangerWindow::setSceneItems(const QVector<PivotToolItem>& items)
{
    m_sceneItems = items;

    bool selectionStillExists = false;
    for (const PivotToolItem& item : m_sceneItems) {
        if (item.objectId == m_selectedObjectId) {
            selectionStillExists = true;
            updateEditorFromSelection();
            break;
        }
    }

    if (!selectionStillExists) {
        m_selectedObjectId = -1;
        m_previewItem = PivotToolItem {};
        m_selectItemButton->setText("Select Item");
        m_selectedItemLabel->setText("No item selected");
        m_previewWidget->clearPreviewItem();
        if (m_pivotEditorPanel) {
            m_pivotEditorPanel->hide();
        }
        if (m_applyStatusLabel) {
            m_applyStatusLabel->hide();
        }
    }
}

void PivotPointChangerWindow::setApplyPivotCallback(std::function<void(int, const QVector3D&)> callback)
{
    m_applyPivotCallback = std::move(callback);
}

void PivotPointChangerWindow::openItemMenu()
{
    QMenu menu(this);

    if (m_sceneItems.isEmpty()) {
        auto* noItemsAction = menu.addAction("No Items");
        noItemsAction->setEnabled(false);
    } else {
        for (const PivotToolItem& item : m_sceneItems) {
            menu.addAction(item.displayName, [this, objectId = item.objectId]() {
                selectItem(objectId);
            });
        }
    }

    if (m_selectItemButton) {
        menu.exec(m_selectItemButton->mapToGlobal(QPoint(0, m_selectItemButton->height())));
    }
}

void PivotPointChangerWindow::selectItem(int objectId)
{
    for (const PivotToolItem& item : m_sceneItems) {
        if (item.objectId == objectId) {
            m_selectedObjectId = objectId;
            updateEditorFromSelection();
            return;
        }
    }
}

PivotToolItem PivotPointChangerWindow::makePreviewItem(const PivotToolItem& sourceItem, const QVector3D& pivotOffset) const
{
    PivotToolItem previewItem = sourceItem;
    previewItem.position = QVector3D(0.0f, 0.0f, 0.0f);
    previewItem.rotation = QVector3D(0.0f, 0.0f, 0.0f);
    previewItem.scale = QVector3D(1.0f, 1.0f, 1.0f);
    previewItem.pivotOffset = pivotOffset;
    return previewItem;
}

void PivotPointChangerWindow::updateEditorFromSelection()
{
    if (m_selectedObjectId < 0) {
        return;
    }

    PivotToolItem sourceItem;
    bool foundItem = false;
    for (const PivotToolItem& item : m_sceneItems) {
        if (item.objectId == m_selectedObjectId) {
            sourceItem = item;
            foundItem = true;
            break;
        }
    }

    if (!foundItem) {
        return;
    }

    m_selectItemButton->setText(sourceItem.displayName);
    m_selectedItemLabel->setText(sourceItem.displayName);

    m_updatingEditors = true;
    const QSignalBlocker blockX(m_pivotEditors[0]);
    const QSignalBlocker blockY(m_pivotEditors[1]);
    const QSignalBlocker blockZ(m_pivotEditors[2]);
    const QVector3D editorPivotOffset = sourceItem.isStaticMesh
        ? (sourceItem.pivotOffset - sourceItem.localCenter)
        : sourceItem.pivotOffset;
    m_pivotEditors[0]->setValue(editorPivotOffset.x());
    m_pivotEditors[1]->setValue(editorPivotOffset.y());
    m_pivotEditors[2]->setValue(editorPivotOffset.z());
    m_updatingEditors = false;

    if (m_pivotEditorPanel) {
        m_pivotEditorPanel->show();
    }

    updatePreviewFromEditors();
}

void PivotPointChangerWindow::updatePreviewFromEditors()
{
    if (m_updatingEditors || m_selectedObjectId < 0) {
        return;
    }

    for (const PivotToolItem& item : m_sceneItems) {
        if (item.objectId != m_selectedObjectId) {
            continue;
        }

        QVector3D pivotOffset(
            float(m_pivotEditors[0]->value()),
            float(m_pivotEditors[1]->value()),
            float(m_pivotEditors[2]->value()));
        if (item.isStaticMesh) {
            pivotOffset += item.localCenter;
        }
        m_previewItem = makePreviewItem(item, pivotOffset);
        m_previewWidget->setPreviewItem(m_previewItem);
        return;
    }
}

void PivotPointChangerWindow::applyPivotPoint()
{
    if (m_selectedObjectId < 0 || !m_applyPivotCallback) {
        return;
    }

    QVector3D pivotOffset(
        float(m_pivotEditors[0]->value()),
        float(m_pivotEditors[1]->value()),
        float(m_pivotEditors[2]->value()));

    for (const PivotToolItem& item : m_sceneItems) {
        if (item.objectId == m_selectedObjectId && item.isStaticMesh) {
            pivotOffset += item.localCenter;
            break;
        }
    }

    for (PivotToolItem& item : m_sceneItems) {
        if (item.objectId == m_selectedObjectId) {
            item.pivotOffset = pivotOffset;
            break;
        }
    }

    m_applyPivotCallback(m_selectedObjectId, pivotOffset);

    if (m_applyStatusLabel) {
        m_applyStatusLabel->setText("Pivot point applied");
        m_applyStatusLabel->show();
        QTimer::singleShot(5000, this, [this]() {
            if (m_applyStatusLabel) {
                m_applyStatusLabel->hide();
            }
        });
    }
}

void PivotPointChangerWindow::applyTheme()
{
    setStyleSheet(R"(
        QMainWindow {
            background: #11161d;
        }

        #toolPanel, #previewFrame {
            background: #171d26;
            border: 1px solid #242d39;
            border-radius: 18px;
        }

        #previewFrame {
            background: #131922;
        }

        #toolTitle {
            color: #eef4ff;
            font-size: 15px;
            font-weight: 600;
        }

        #pivotItemLabel {
            color: #dbe5f2;
            background: #0f141b;
            border: 1px solid #283240;
            border-radius: 14px;
            padding: 12px 14px;
            font-weight: 600;
        }

        #pivotInnerPanel, QDoubleSpinBox {
            background: #0f141b;
            color: #dbe5f2;
            border: 1px solid #283240;
            border-radius: 14px;
        }

        #pivotInnerPanel {
            padding: 0px;
        }

        QLabel#pivotAxisLabel {
            color: #dbe5f2;
            font-size: 13px;
            font-weight: 800;
            padding-bottom: 4px;
        }

        QLabel#applyStatusLabel {
            color: #eaf1ff;
            font-size: 12px;
            font-weight: 700;
            padding-top: 2px;
            padding-left: 2px;
        }

        QPushButton {
            background: #203047;
            color: #eff5ff;
            border: 1px solid #31445f;
            border-radius: 14px;
            padding: 10px 16px;
            font-weight: 600;
        }

        QPushButton:hover {
            background: #2a3f5d;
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

        QDoubleSpinBox {
            padding: 8px 10px;
        }

        QAbstractSpinBox::up-button,
        QAbstractSpinBox::down-button {
            width: 0px;
            border: none;
        }
    )");
}
