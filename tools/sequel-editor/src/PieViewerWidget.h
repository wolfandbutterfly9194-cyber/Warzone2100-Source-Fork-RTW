#pragma once
#include <QOpenGLWidget>
#include <QOpenGLFunctions>
#include <QOpenGLTexture>
#include <QVector3D>
#include <QVector2D>
#include <QVector>
#include <QString>
#include <QPoint>
#include <QRectF>
#include <QMatrix4x4>
#include <QElapsedTimer>

struct PiePoly { QVector<int> indices; QVector<QVector2D> uvs; int blockId = -1; int partId = -1; };
struct PieBlock { int shapeType = 0; QVector3D pos; QVector3D size; QRectF uv; QVector3D rot{0, 0, 0}; QString texName; };

class PieViewerWidget : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT
signals:
    void selectionChanged();
    void meshChanged();
public:
    explicit PieViewerWidget(QWidget* parent = nullptr);
    ~PieViewerWidget() override;
    void setRepoRoot(const QString& root) { m_repoRoot = root; }
    bool loadPieModel(const QString& pieFileName);
    bool appendPieComponent(const QString& pieFileName, const QVector3D& offset = QVector3D(0, 0, 0));
    bool createNewWorkPie(const QString& pieFileName, const QString& subDir, float w, float h, float d, const QString& texPageName, const QRectF& uvRect, bool addTopMountDot);
    void loadTankBasePreset(int presetIdx, float scaleMult, const QString& texPageName, const QRectF& uvRect);

    QString loadedPieName() const { return m_loadedName; }
    QString textureName() const;
    int selectedBlockIndex() const { return m_selBlock; }
    int blockCount() const { return m_blocks.isEmpty() ? m_basePartTex.size() : m_blocks.size(); }
    int computeRecommendedHitpoints(const QString& sizeClass) const;
    void selectBlock(int idx);
    void grabPropulsion(int propType, bool mirrorX, float scaleMult = 1.0f);
    void clearPropulsionMount();
    void setPropulsionMirror(bool mirrorX) { m_propMirror = mirrorX; update(); }
    void setPropulsionScale(float scaleMult) { float r = scaleMult / qMax(0.1f, m_propScale); m_propScale = qBound(0.5f, scaleMult, 2.5f); m_propScaleVec *= r; update(); }
    void setBakePropulsion(bool bake) { m_bakePropIntoPie = bake; update(); }
    void shiftAllPartsY(float deltaY);
    void setHullClearance(float targetMinY);
    bool hasPropulsionMount() const { return m_propType >= 0; }
    QVector3D propulsionOffset() const { return m_propPos; }
    bool propulsionMirrored() const { return m_propMirror; }
    void setTextureName(const QString& texFileName);
    void applyUvRectToSelectedOrAll(const QRectF& uvRect);

    void addBlock(int shapeType, const QRectF& uvRect);
    void deleteSelectedBlock();
    void setSnapEnabled(bool snap) { m_snapEnabled = snap; update(); }
    void setSheenMode(int mode) { m_sheenMode = mode; update(); }
    bool savePieChanges();

    static bool convertObjToPie(const QString& objPath, const QString& texPngPath, const QString& outPiePath, const QString& outTexPagesDir, const QString& texPageName, float scale = 64.0f);
    static bool generatePrimitivePie(int shapeType, float w, float h, float d, const QString& texPngPath, const QString& outPiePath, const QString& outTexPagesDir, const QString& texPageName, const QRectF& uvRect = QRectF(0, 0, 1, 1));

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;

private:
    QString m_repoRoot, m_loadedName, m_loadedFullPath, m_texName;
    QVector<QVector3D> m_basePoints, m_connectors;
    QVector<PiePoly> m_basePolys;
    QVector<QString> m_basePartTex;
    QVector<PieBlock> m_blocks;
    QOpenGLTexture* m_texture = nullptr;
    QHash<QString, QOpenGLTexture*> m_blockTextures;
    bool m_texDirty = false, m_snapEnabled = true, m_carrying = false, m_rHeld = false;
    float m_carryY = 0.0f;
    QVector3D m_grabOffset{0, 0, 0};
    int m_selBlock = -1, m_dragMode = 0, m_rotAxis = -1, m_sheenMode = 1;
    int m_propType = -1;
    bool m_propMirror = true, m_carryingProp = false;
    QVector3D m_propPos{26.0f, 0.0f, 0.0f};
    float m_propScale = 1.0f;
    QVector3D m_propScaleVec{1.0f, 1.0f, 1.0f};
    bool m_bakePropIntoPie = false;
    QString m_propTexName;
    QVector<QVector3D> m_propPts;
    QVector<PiePoly> m_propPolys;
    float m_yaw = 35.0f, m_pitch = 25.0f, m_zoom = 220.0f;
    QPoint m_lastPos, m_rmbPressPos;
    QElapsedTimer m_lmbTimer;
    int m_lastClickedBlock = -1;

    QString resolveAssetPath(const QString& fileName, const QStringList& subDirs);
    void buildCombinedMesh(QVector<QVector3D>& outPts, QVector<PiePoly>& outPolys) const;
    QMatrix4x4 currentProjMatrix() const;
    QMatrix4x4 currentViewMatrix() const;
    QPointF projectToScreen(const QVector3D& worldPt) const;
    void screenToRay(const QPoint& screenPos, QVector3D& outOrigin, QVector3D& outDir) const;
    QVector3D screenToPlaneY(const QPoint& screenPos, float planeY) const;
    int rayPickBlock(const QPoint& screenPos) const;
    void splitBaseMeshIntoParts();
    float snapVal(float v) const { return m_snapEnabled ? qRound(v / 8.0f) * 8.0f : v; }
    bool overlapsOtherBlocks(int ignoreIdx, const QVector3D& pos, const QVector3D& size) const;
    void resolveRotatedPlacement(int blockIdx);
    void drawRotationGizmo(const PieBlock& b);
    int pickRotationAxis(const QPoint& screenPos, const PieBlock& b) const;
};












