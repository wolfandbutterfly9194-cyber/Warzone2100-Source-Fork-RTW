#include "PieViewerWidget.h"
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QTextStream>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QCursor>
#include <QPainter>
#include <QRegularExpression>
#include <QMatrix4x4>
#include <QtMath>

PieViewerWidget::PieViewerWidget(QWidget* parent) : QOpenGLWidget(parent) { QSurfaceFormat fmt = format(); fmt.setDepthBufferSize(24); setFormat(fmt); setMinimumSize(380, 360); setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true); setMouseTracking(true); }
PieViewerWidget::~PieViewerWidget() { makeCurrent(); delete m_texture; doneCurrent(); }

QString PieViewerWidget::resolveAssetPath(const QString& fileName, const QStringList& subDirs) {
    if (fileName.isEmpty() || m_repoRoot.isEmpty()) return {};
    if (QFileInfo::exists(fileName)) return fileName;
    for (const QString& sub : subDirs) {
        QDir dir(m_repoRoot + "/" + sub);
        if (!dir.exists()) continue;
        QString direct = dir.filePath(fileName);
        if (QFileInfo::exists(direct)) return direct;
        for (const QFileInfo& fi : dir.entryInfoList(QDir::Files))
            if (fi.fileName().compare(fileName, Qt::CaseInsensitive) == 0) return fi.absoluteFilePath();
    }
    return {};
}

void PieViewerWidget::shiftAllPartsY(float deltaY) {
    if (qAbs(deltaY) < 0.01f) return;
    for (PieBlock& b : m_blocks) b.pos.setY(qMax(0.0f, b.pos.y() + deltaY));
    for (QVector3D& pt : m_basePoints) pt.setY(pt.y() + deltaY);
    update();
}

void PieViewerWidget::setHullClearance(float targetMinY) {
    float curMinY = 1e9f;
    for (const PieBlock& b : m_blocks) curMinY = qMin(curMinY, b.pos.y());
    for (const QVector3D& pt : m_basePoints) curMinY = qMin(curMinY, pt.y());
    if (curMinY < 1e8f) {
        shiftAllPartsY(targetMinY - curMinY);
    }
}
void PieViewerWidget::grabPropulsion(int propType, bool mirrorX, float scaleMult) {
    m_propType = propType;
    m_propMirror = mirrorX;
    m_propScale = qBound(0.5f, scaleMult, 2.5f);
    m_propScaleVec = QVector3D(m_propScale, m_propScale, m_propScale);
    m_propPts.clear(); m_propPolys.clear(); m_propTexName.clear();

    if (propType >= 0) {
        m_carryingProp = true;
        m_carrying = false;
        m_selBlock = -1;

        QStringList patterns = {"*whl*.pie", "*htr*.pie", "*trk*.pie", "*trk2*.pie", "*hov*.pie", "cybd*.pie", "*spider*.pie", "*vt*.pie"};
        QString pat = patterns.value(propType, "*trk*.pie");
        QString fullP;
        for (const QString& sub : {"data/mp/components/prop", "data/base/components/prop", "data/mp/components/bodies", "data/base/components/bodies"}) {
            QDir d(m_repoRoot + "/" + sub);
            QStringList hits = d.entryList({pat}, QDir::Files, QDir::Name);
            if (!hits.isEmpty()) { fullP = d.absoluteFilePath(hits.first()); break; }
        }
        if (!fullP.isEmpty()) {
            QFile f(fullP);
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                QTextStream in(&f);
                int ver = 2;
                while (!in.atEnd()) {
                    QString line = in.readLine().trimmed();
                    if (line.isEmpty() || line.startsWith('#')) continue;
                    QStringList tok = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                    if (tok.isEmpty()) continue;
                    if (tok.at(0) == "PIE" && tok.size() >= 2) ver = tok.at(1).toInt();
                    else if (tok.at(0) == "LEVEL" && tok.size() >= 2 && tok.at(1).toInt() > 1) break;
                    else if (tok.at(0) == "TEXTURE" && tok.size() >= 3) m_propTexName = tok.at(2);
                    else if (tok.at(0) == "POINTS" && tok.size() >= 2) {
                        int cnt = tok.at(1).toInt();
                        for (int i = 0; i < cnt && !in.atEnd(); ++i) {
                            QString l = in.readLine().trimmed();
                            if (l.isEmpty()) { --i; continue; }
                            QStringList pt = l.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                            if (pt.size() >= 3) m_propPts.append(QVector3D(pt.at(0).toFloat(), pt.at(1).toFloat(), pt.at(2).toFloat()));
                        }
                    } else if (tok.at(0) == "POLYGONS" && tok.size() >= 2) {
                        int cnt = tok.at(1).toInt();
                        float uvDiv = (ver >= 3) ? 1.0f : 256.0f;
                        for (int i = 0; i < cnt && !in.atEnd(); ++i) {
                            QString l = in.readLine().trimmed();
                            if (l.isEmpty()) { --i; continue; }
                            QStringList pl = l.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                            if (pl.size() < 2) continue;
                            int flags = pl.at(0).toInt(nullptr, 16);
                            int vCnt = pl.at(1).toInt();
                            int uvStart = 2 + vCnt + ((flags & 0x4000) ? 4 : 0);
                            if (pl.size() < uvStart + vCnt * 2) continue;
                            PiePoly poly;
                            for (int v = 0; v < vCnt; ++v) poly.indices.append(pl.at(2 + v).toInt());
                            for (int v = 0; v < vCnt; ++v) poly.uvs.append(QVector2D(pl.at(uvStart + v * 2).toFloat() / uvDiv, pl.at(uvStart + v * 2 + 1).toFloat() / uvDiv));
                            m_propPolys.append(poly);
                        }
                    }
                }
            }
        }

        // Measure hull 3D bounding box so propulsion morphs & snaps directly to the body's proportions
        QVector3D hMin(1e9f, 1e9f, 1e9f), hMax(-1e9f, -1e9f, -1e9f);
        for (const PieBlock& b : m_blocks) {
            hMin.setX(qMin(hMin.x(), b.pos.x() - b.size.x() * 0.5f));
            hMax.setX(qMax(hMax.x(), b.pos.x() + b.size.x() * 0.5f));
            hMin.setY(qMin(hMin.y(), b.pos.y()));
            hMax.setY(qMax(hMax.y(), b.pos.y() + b.size.y()));
            hMin.setZ(qMin(hMin.z(), b.pos.z() - b.size.z() * 0.5f));
            hMax.setZ(qMax(hMax.z(), b.pos.z() + b.size.z() * 0.5f));
        }
        for (const QVector3D& pt : m_basePoints) {
            hMin.setX(qMin(hMin.x(), pt.x())); hMax.setX(qMax(hMax.x(), pt.x()));
            hMin.setY(qMin(hMin.y(), pt.y())); hMax.setY(qMax(hMax.y(), pt.y()));
            hMin.setZ(qMin(hMin.z(), pt.z())); hMax.setZ(qMax(hMax.z(), pt.z()));
        }
        float hullW = (hMax.x() > hMin.x()) ? (hMax.x() - hMin.x()) : 48.0f;
        float hullL = (hMax.z() > hMin.z()) ? (hMax.z() - hMin.z()) : 72.0f;
        float hullCenterZ = (hMax.z() > hMin.z()) ? ((hMin.z() + hMax.z()) * 0.5f) : 0.0f;

        // Measure raw propulsion bounding box
        QVector3D pMin(1e9f, 1e9f, 1e9f), pMax(-1e9f, -1e9f, -1e9f);
        for (const QVector3D& vp : m_propPts) {
            pMin.setX(qMin(pMin.x(), vp.x())); pMax.setX(qMax(pMax.x(), vp.x()));
            pMin.setY(qMin(pMin.y(), vp.y())); pMax.setY(qMax(pMax.y(), vp.y()));
            pMin.setZ(qMin(pMin.z(), vp.z())); pMax.setZ(qMax(pMax.z(), vp.z()));
        }
        float rawPW = qMax(8.0f, pMax.x() - pMin.x());
        float rawPL = qMax(16.0f, pMax.z() - pMin.z());
        if (!m_propPts.isEmpty()) {
            float pMidX = (pMin.x() + pMax.x()) * 0.5f;
            float pMinY = pMin.y();
            float pMidZ = (pMin.z() + pMax.z()) * 0.5f;
            for (QVector3D& vp : m_propPts) {
                vp.setX(vp.x() - pMidX);
                vp.setY(vp.y() - pMinY);
                vp.setZ(vp.z() - pMidZ);
            }
            pMin.setX(-rawPW * 0.5f); pMax.setX(rawPW * 0.5f);
            pMax.setY(pMax.y() - pMinY); pMin.setY(0.0f);
            pMin.setZ(-rawPL * 0.5f); pMax.setZ(rawPL * 0.5f);
        }

        // Seal the open underside of the Hovercraft Skirt (propType == 4) with a solid lower air-cushion platform!
        if (propType == 4 && !m_propPts.isEmpty()) {
            float x0 = pMin.x() + 1.5f, x1 = pMax.x() - 1.5f;
            float z0 = pMin.z() + 2.0f, z1 = pMax.z() - 2.0f;
            float yBot = pMin.y(), yDeck = pMin.y() + 3.5f;
            int s = m_propPts.size();
            m_propPts.append({x0, yBot, z0});  m_propPts.append({x1, yBot, z0});  m_propPts.append({x1, yBot, z1});  m_propPts.append({x0, yBot, z1});
            m_propPts.append({x0*0.92f, yDeck, z0*0.94f}); m_propPts.append({x1*0.92f, yDeck, z0*0.94f});
            m_propPts.append({x1*0.92f, yDeck, z1*0.94f}); m_propPts.append({x0*0.92f, yDeck, z1*0.94f});
            QVector<QVector<int>> capFaces = {
                {s+0,s+1,s+2,s+3}, {s+4,s+7,s+6,s+5},
                {s+0,s+4,s+5,s+1}, {s+1,s+5,s+6,s+2}, {s+2,s+6,s+7,s+3}, {s+3,s+7,s+4,s+0}
            };
            QVector2D uvRef = (!m_propPolys.isEmpty() && !m_propPolys.first().uvs.isEmpty()) ? m_propPolys.first().uvs.first() : QVector2D(0.25f, 0.75f);
            for (const auto& cf : capFaces) {
                PiePoly cp; cp.indices = cf;
                for (int k = 0; k < 4; ++k) cp.uvs.append(uvRef);
                m_propPolys.append(cp);
            }
        }

        // Morph propulsion X/Y/Z to fit the body's width, height & wheelbase
        if (propType == 4) {
            // Full-wrap hovercraft skirt wraps 124% of hull width and 116% of hull length, sitting cleanly on y=0 with hull elevated at y=14u
            float sx = qBound(0.6f, (hullW * 1.26f) / rawPW, 2.8f);
            float sz = qBound(0.6f, (hullL * 1.18f) / rawPL, 2.8f);
            m_propScaleVec = QVector3D(sx, m_propScale, sz);
            setHullClearance(14.0f * m_propScale);
            m_propMirror = false;
            m_propPos = QVector3D(0.0f, 0.0f, hullCenterZ);
        } else {
            // Side-mounted wheels/tracks/legs morph Z length to match 96% of hull wheelbase and snap flush against hull flanks
            float sz = qBound(0.55f, (hullL * 0.96f) / rawPL, 2.8f);
            float sx = m_propScale * qBound(0.85f, hullW / 48.0f, 1.65f);
            m_propScaleVec = QVector3D(sx, m_propScale, sz);
            float desiredClearance = (propType == 7) ? 20.0f : (propType >= 5 ? 14.0f : 10.0f);
            setHullClearance(desiredClearance * m_propScale);
            float propY = (propType == 7) ? (8.0f * m_propScale) : 0.0f;
                        float propHalfW = rawPW * sx * 0.5f;
            float flushX = (hullW * 0.5f) + propHalfW - 2.0f;
            m_propPos = QVector3D(flushX, propY, hullCenterZ);
        }
    } else {
        m_carryingProp = false;
    }
    emit selectionChanged();
    update();
}
void PieViewerWidget::clearPropulsionMount() {
    m_propType = -1;
    m_carryingProp = false;
    update();
}
void PieViewerWidget::selectBlock(int idx) {
    int total = blockCount();
    m_selBlock = (idx >= 0 && idx < total) ? idx : -1;
    m_carrying = false;
    emit selectionChanged();
    update();
}

QString PieViewerWidget::textureName() const {
    if (!m_blocks.isEmpty()) {
        if (m_selBlock >= 0 && m_selBlock < m_blocks.size() && !m_blocks.at(m_selBlock).texName.isEmpty())
            return m_blocks.at(m_selBlock).texName;
        return m_texName;
    }
    if (m_selBlock >= 0 && m_selBlock < m_basePartTex.size() && !m_basePartTex.at(m_selBlock).isEmpty()) {
        return m_basePartTex.at(m_selBlock);
    }
    return m_texName;
}

void PieViewerWidget::setTextureName(const QString& texFileName) {
    if (!m_blocks.isEmpty()) {
        if (m_selBlock >= 0 && m_selBlock < blockCount()) {
            m_blocks[m_selBlock].texName = texFileName;
            if (m_texName.isEmpty()) m_texName = texFileName;
        } else {
            m_texName = texFileName;
            for (PieBlock& b : m_blocks) b.texName = texFileName;
        }
    } else if (!m_basePartTex.isEmpty()) {
        if (m_selBlock >= 0 && m_selBlock < m_basePartTex.size()) {
            m_basePartTex[m_selBlock] = texFileName;
            if (m_texName.isEmpty()) m_texName = texFileName;
        } else {
            m_texName = texFileName;
            for (QString& pt : m_basePartTex) pt = texFileName;
        }
    } else {
        m_texName = texFileName;
    }
    m_texDirty = true;
    update();
}

void PieViewerWidget::applyUvRectToSelectedOrAll(const QRectF& uvRect) {
    if (!m_blocks.isEmpty()) {
        if (m_selBlock >= 0 && m_selBlock < blockCount()) {
            m_blocks[m_selBlock].uv = uvRect;
        } else {
            for (PieBlock& b : m_blocks) b.uv = uvRect;
        }
    } else {
        for (PiePoly& poly : m_basePolys) {
            if (m_selBlock >= 0 && poly.partId != m_selBlock) continue;
            if (poly.uvs.size() == 4) poly.uvs = { QVector2D(uvRect.left(), uvRect.top()), QVector2D(uvRect.right(), uvRect.top()), QVector2D(uvRect.right(), uvRect.bottom()), QVector2D(uvRect.left(), uvRect.bottom()) };
            else if (poly.uvs.size() == 3) poly.uvs = { QVector2D(uvRect.left(), uvRect.top()), QVector2D(uvRect.right(), uvRect.top()), QVector2D(uvRect.center().x(), uvRect.bottom()) };
        }
    }
    update();
}

void PieViewerWidget::splitBaseMeshIntoParts() {
    m_basePartTex.clear();
    if (m_basePolys.isEmpty() || m_basePoints.isEmpty()) return;

    // Group polygons into connected components by shared vertex coordinates
    int n = m_basePolys.size();
    QVector<int> comp(n, -1);
    int numComps = 0;

    auto sharesVertex = [&](int a, int b) -> bool {
        for (int ia : m_basePolys.at(a).indices) {
            if (ia < 0 || ia >= m_basePoints.size()) continue;
            const QVector3D& pa = m_basePoints.at(ia);
            for (int ib : m_basePolys.at(b).indices) {
                if (ib < 0 || ib >= m_basePoints.size()) continue;
                if ((pa - m_basePoints.at(ib)).lengthSquared() < 0.05f) return true;
            }
        }
        return false;
    };

    for (int i = 0; i < n; ++i) {
        if (comp[i] != -1) continue;
        QVector<int> q = {i};
        comp[i] = numComps;
        int head = 0;
        while (head < q.size()) {
            int cur = q[head++];
            for (int j = 0; j < n; ++j) {
                if (comp[j] == -1 && sharesVertex(cur, j)) {
                    comp[j] = numComps;
                    q.append(j);
                }
            }
        }
        numComps++;
    }

    for (int i = 0; i < n; ++i) m_basePolys[i].partId = comp[i];
    for (int c = 0; c < numComps; ++c) m_basePartTex.append(m_texName);
}
bool PieViewerWidget::loadPieModel(const QString& pieFileName) {
    m_basePoints.clear(); m_basePolys.clear(); m_basePartTex.clear(); m_blocks.clear(); m_connectors.clear(); m_texName.clear();
    for (auto* t : m_blockTextures) delete t;
    m_blockTextures.clear();
    m_selBlock = -1; m_loadedName = pieFileName;
    m_loadedFullPath = resolveAssetPath(pieFileName, {"data/mp/structs", "data/mp/components/bodies", "data/mp/components/weapons", "data/mp/components/prop", "data/base/structs", "data/base/components/bodies", "data/base/components/weapons", "data/base/components/prop"});
    if (m_loadedFullPath.isEmpty()) { update(); return false; }
    QFile f(m_loadedFullPath); if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) { update(); return false; }
    QTextStream in(&f);
    int pieVersion = 2;
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith("//")) continue;
        QStringList tok = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if (tok.isEmpty()) continue;
        if (tok.at(0) == "PIE" && tok.size() >= 2) pieVersion = tok.at(1).toInt();
        else if (tok.at(0) == "LEVEL" && tok.size() >= 2 && tok.at(1).toInt() > 1) break;
        else if (tok.at(0) == "TEXTURE" && tok.size() >= 3) { m_texName = tok.at(2); m_texDirty = true; }
        else if (tok.at(0) == "POINTS" && tok.size() >= 2) {
            int count = tok.at(1).toInt();
            for (int i = 0; i < count && !in.atEnd(); ++i) {
                QString ptLine = in.readLine().trimmed();
                if (ptLine.isEmpty()) { --i; continue; }
                QStringList pt = ptLine.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (pt.size() >= 3) m_basePoints.append(QVector3D(pt.at(0).toFloat(), pt.at(1).toFloat(), pt.at(2).toFloat()));
            }
        } else if (tok.at(0) == "POLYGONS" && tok.size() >= 2) {
            int count = tok.at(1).toInt();
            float uvDiv = (pieVersion >= 3) ? 1.0f : 256.0f;
            for (int i = 0; i < count && !in.atEnd(); ++i) {
                QString plLine = in.readLine().trimmed();
                if (plLine.isEmpty()) { --i; continue; }
                QStringList pl = plLine.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (pl.size() < 2) continue;
                int flags = pl.at(0).toInt(nullptr, 16);
                int vCnt = pl.at(1).toInt();
                int uvStart = 2 + vCnt + ((flags & 0x4000) ? 4 : 0);
                if (pl.size() < uvStart + vCnt * 2) continue;
                PiePoly poly; poly.blockId = -1;
                for (int v = 0; v < vCnt; ++v) poly.indices.append(pl.at(2 + v).toInt());
                for (int v = 0; v < vCnt; ++v) poly.uvs.append(QVector2D(pl.at(uvStart + v * 2).toFloat() / uvDiv, pl.at(uvStart + v * 2 + 1).toFloat() / uvDiv));
                m_basePolys.append(poly);
            }
        } else if (tok.at(0) == "CONNECTORS" && tok.size() >= 2) {
            int count = tok.at(1).toInt();
            for (int i = 0; i < count && !in.atEnd(); ++i) {
                QString cnLine = in.readLine().trimmed();
                if (cnLine.isEmpty()) { --i; continue; }
                QStringList cn = cnLine.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (cn.size() >= 3) m_connectors.append(QVector3D(cn.at(0).toFloat(), cn.at(1).toFloat(), cn.at(2).toFloat()));
            }
        }
    }
    // Reconstruct individual editable blocks if #BLOCK metadata is present in the .PIE file
    f.close();
    QVector<PieBlock> parsedBlocks;
    QFile fMeta(m_loadedFullPath);
    if (fMeta.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QStringList allLines = QString::fromUtf8(fMeta.readAll()).split('\n');
        for (const QString& rawLine : allLines) {
            QString ml = rawLine.trimmed();
            if (ml.startsWith("#BLOCK ")) {
                QStringList p = ml.split(' ', Qt::SkipEmptyParts);
                if (p.size() >= 16) {
                    PieBlock blk;
                    blk.shapeType = p.at(1).toInt();
                    blk.pos = QVector3D(p.at(2).toFloat(), p.at(3).toFloat(), p.at(4).toFloat());
                    blk.size = QVector3D(p.at(5).toFloat(), p.at(6).toFloat(), p.at(7).toFloat());
                    blk.rot = QVector3D(p.at(8).toFloat(), p.at(9).toFloat(), p.at(10).toFloat());
                    blk.uv = QRectF(QPointF(p.at(11).toFloat(), p.at(12).toFloat()), QPointF(p.at(13).toFloat(), p.at(14).toFloat()));
                    blk.texName = p.at(15);
                    parsedBlocks.append(blk);
                }
            }
        }
    }
    if (!parsedBlocks.isEmpty()) {
        m_basePoints.clear();
        m_basePolys.clear();
        m_blocks = parsedBlocks;
    } else {
        splitBaseMeshIntoParts();
    }

    emit selectionChanged();
    update();
    return !m_basePoints.isEmpty() || !m_blocks.isEmpty();
}
bool PieViewerWidget::createNewWorkPie(const QString& pieFileName, const QString& subDir, float w, float h, float d, const QString& texPageName, const QRectF& uvRect, bool addTopMountDot) {
    QString outPie = m_repoRoot + "/" + subDir + "/" + pieFileName;
    if (!generatePrimitivePie(0, w, h, d, "", outPie, m_repoRoot + "/data/mp/texpages", texPageName, uvRect)) return false;
    if (!addTopMountDot) {
        QFile f(outPie);
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QString txt = QString::fromUtf8(f.readAll());
            f.close();
            int cIdx = txt.indexOf("CONNECTORS");
            if (cIdx > 0 && f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
                f.write(txt.left(cIdx).toUtf8());
                f.close();
            }
        }
    }
    return loadPieModel(pieFileName);
}

void PieViewerWidget::loadTankBasePreset(int presetIdx, float scaleMult, const QString& texPageName, const QRectF& uvRect) {
    m_basePoints.clear(); m_basePolys.clear(); m_blocks.clear(); m_connectors.clear();
    m_selBlock = -1; m_carrying = false;
    if (m_loadedName.isEmpty()) m_loadedName = "preview_chassis.pie";
    m_texName = texPageName; m_texDirty = true;

    const float baseClearance = 10.0f; // Elevate hull above y=0 so wheels, tracks & hover skirts sit properly underneath
    auto addPart = [&](int shape, float x, float y, float z, float w, float h, float d, QVector3D rot = QVector3D(0,0,0)) {
        m_blocks.append({shape, QVector3D(x * scaleMult, (y + baseClearance) * scaleMult, z * scaleMult),
                         QVector3D(w * scaleMult, h * scaleMult, d * scaleMult), uvRect, rot, texPageName});
    };

    if (presetIdx == 0) {
        addPart(0,   0,  0,  -4, 34, 14, 52); addPart(1,   0,  0,  34, 32, 14, 24); addPart(2,   0,  0, -38, 30, 14, 16);
        addPart(9, -19,  0,   0,  4, 10, 48); addPart(9,  19,  0,   0,  4, 10, 48);
    } else if (presetIdx == 1) {
        addPart(0,   0,  0, -10, 48, 18, 56); addPart(1,   0,  0,  34, 48, 18, 32);
        addPart(6, -28,  0,  -4, 10, 14, 60); addPart(6,  28,  0,  -4, 10, 14, 60);
    } else if (presetIdx == 2) {
        addPart(0,   0,  0,  -4, 52, 20, 64); addPart(1,   0,  0,  40, 50, 18, 24); addPart(2,   0,  0, -44, 48, 18, 16);
        addPart(6, -31,  0,   0, 12, 16, 72); addPart(6,  31,  0,   0, 12, 16, 72); addPart(11,  0, 20,  -2, 34,  6, 34);
    } else if (presetIdx == 3) {
        addPart(0,   0,  0,   0, 58, 22, 76); addPart(1,   0,  0,  50, 54, 20, 24);
        addPart(6, -36,  0,   4, 16, 18, 68); addPart(6,  36,  0,   4, 16, 18, 68); addPart(12,  0,  4, -46, 40, 14, 16);
    } else if (presetIdx == 4) {
        addPart(0,   0,  0,   0, 68, 24, 92); addPart(1,   0,  0,  60, 64, 22, 28); addPart(17,  0, 24,  -6, 52, 12, 64);
        addPart(6, -42,  0,   0, 16, 20, 88); addPart(6,  42,  0,   0, 16, 20, 88);
    } else if (presetIdx == 5) {
        addPart(11,  0,  0,   0, 54, 20, 54); addPart(15,  0, 20,   0, 46, 16, 48);
        addPart(6, -30,  2,   0, 12, 14, 36); addPart(6,  30,  2,   0, 12, 14, 36);
    } else if (presetIdx == 6) {
        addPart(17,  0,  0,   0, 64, 14, 84); addPart(1,   0,  0,  52, 56, 14, 20);
        addPart(15,  0, 14,  -4, 44, 14, 58); addPart(12,  0,  4, -48, 44, 12, 14);
    } else if (presetIdx == 7) {
        addPart(0,   0,  0,   0, 52, 16, 88); addPart(21,  0, 16,  28, 48, 18, 28); addPart(8,   0, 16, -16, 46,  6, 52);
        addPart(9, -28,  0,   0,  6, 14, 84); addPart(9,  28,  0,   0,  6, 14, 84);
    } else if (presetIdx == 8) {
        addPart(15,  0,  0,   0, 54, 18, 78); addPart(1,   0,  0,  50, 44, 16, 22); addPart(2,   0,  0, -48, 44, 16, 18);
        addPart(6, -30,  0,  -2, 12, 12, 64); addPart(6,  30,  0,  -2, 12, 12, 64);
    } else if (presetIdx == 9) {
        addPart(0,   0,  0,  -8, 60, 24, 72); addPart(1,   0,  0,  44, 62, 24, 32); addPart(4,   0, 24, -10, 44, 16, 48);
        addPart(9, -33,  0,  -4,  8, 22, 80); addPart(9,  33,  0,  -4,  8, 22, 80);
    } else if (presetIdx == 10) {
        addPart(0,   0,  0,   0, 54, 20, 74); addPart(1,   0,  0,  47, 50, 18, 20);
        addPart(16,  0, 20,  10, 36, 16, 36); addPart(13,-16, 20, -22, 10, 26, 10);
    } else {
        addPart(15,  0,  0,   4, 36, 18, 64); addPart(18,  0,  2,  46, 30, 16, 24); addPart(2,   0,  2, -44, 22, 14, 32);
        addPart(8, -32,  6,   0, 32,  6, 24); addPart(8,  32,  6,   0, 32,  6, 24);
    }
    update();
}

bool PieViewerWidget::appendPieComponent(const QString& pieFileName, const QVector3D& offset) {
    QString path = resolveAssetPath(pieFileName, {"data/mp/components/weapons", "data/base/components/weapons", "data/mp/structs", "data/base/structs", "data/mp/components/bodies", "data/base/components/bodies"});
    if (path.isEmpty()) return false;
    QFile f(path); if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
    QTextStream in(&f);
    int pieVersion = 2, basePtOffset = m_basePoints.size();
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith("//")) continue;
        QStringList tok = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if (tok.isEmpty()) continue;
        if (tok.at(0) == "PIE" && tok.size() >= 2) pieVersion = tok.at(1).toInt();
        else if (tok.at(0) == "LEVEL" && tok.size() >= 2 && tok.at(1).toInt() > 1) break;
        else if (tok.at(0) == "POINTS" && tok.size() >= 2) {
            int count = tok.at(1).toInt();
            for (int i = 0; i < count && !in.atEnd(); ++i) {
                QString ptLine = in.readLine().trimmed();
                if (ptLine.isEmpty()) { --i; continue; }
                QStringList pt = ptLine.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (pt.size() >= 3) m_basePoints.append(QVector3D(pt.at(0).toFloat(), pt.at(1).toFloat(), pt.at(2).toFloat()) + offset);
            }
        } else if (tok.at(0) == "POLYGONS" && tok.size() >= 2) {
            int count = tok.at(1).toInt();
            float uvDiv = (pieVersion >= 3) ? 1.0f : 256.0f;
            for (int i = 0; i < count && !in.atEnd(); ++i) {
                QString plLine = in.readLine().trimmed();
                if (plLine.isEmpty()) { --i; continue; }
                QStringList pl = plLine.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (pl.size() < 2) continue;
                int flags = pl.at(0).toInt(nullptr, 16);
                int vCnt = pl.at(1).toInt();
                int uvStart = 2 + vCnt + ((flags & 0x4000) ? 4 : 0);
                if (pl.size() < uvStart + vCnt * 2) continue;
                PiePoly poly; poly.blockId = -1;
                for (int v = 0; v < vCnt; ++v) poly.indices.append(basePtOffset + pl.at(2 + v).toInt());
                for (int v = 0; v < vCnt; ++v) poly.uvs.append(QVector2D(pl.at(uvStart + v * 2).toFloat() / uvDiv, pl.at(uvStart + v * 2 + 1).toFloat() / uvDiv));
                m_basePolys.append(poly);
            }
        } else if (tok.at(0) == "CONNECTORS" && tok.size() >= 2) {
            int count = tok.at(1).toInt();
            for (int i = 0; i < count && !in.atEnd(); ++i) {
                QString cnLine = in.readLine().trimmed();
                if (cnLine.isEmpty()) { --i; continue; }
                QStringList cn = cnLine.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (cn.size() >= 3) m_connectors.append(QVector3D(cn.at(0).toFloat(), cn.at(1).toFloat(), cn.at(2).toFloat()) + offset);
            }
        }
    }
    update();
    return true;
}
bool PieViewerWidget::overlapsOtherBlocks(int ignoreIdx, const QVector3D& pos, const QVector3D& size) const {
    const float eps = 0.25f;
    float aMinX = pos.x() - size.x() * 0.5f + eps, aMaxX = pos.x() + size.x() * 0.5f - eps;
    float aMinY = pos.y() + eps,                    aMaxY = pos.y() + size.y() - eps;
    float aMinZ = pos.z() - size.z() * 0.5f + eps, aMaxZ = pos.z() + size.z() * 0.5f - eps;

    if (!m_basePoints.isEmpty()) {
        QVector3D bMin = m_basePoints.first(), bMax = m_basePoints.first();
        for (const QVector3D& p : m_basePoints) {
            bMin.setX(qMin(bMin.x(), p.x())); bMin.setY(qMin(bMin.y(), p.y())); bMin.setZ(qMin(bMin.z(), p.z()));
            bMax.setX(qMax(bMax.x(), p.x())); bMax.setY(qMax(bMax.y(), p.y())); bMax.setZ(qMax(bMax.z(), p.z()));
        }
        if (aMinX < bMax.x() - eps && aMaxX > bMin.x() + eps &&
            aMinY < bMax.y() - eps && aMaxY > bMin.y() + eps &&
            aMinZ < bMax.z() - eps && aMaxZ > bMin.z() + eps) return true;
    }

    for (int i = 0; i < m_blocks.size(); ++i) {
        if (i == ignoreIdx) continue;
        const PieBlock& o = m_blocks.at(i);
        float oMinX = o.pos.x() - o.size.x() * 0.5f, oMaxX = o.pos.x() + o.size.x() * 0.5f;
        float oMinY = o.pos.y(),                     oMaxY = o.pos.y() + o.size.y();
        float oMinZ = o.pos.z() - o.size.z() * 0.5f, oMaxZ = o.pos.z() + o.size.z() * 0.5f;
        if (aMinX < oMaxX && aMaxX > oMinX && aMinY < oMaxY && aMaxY > oMinY && aMinZ < oMaxZ && aMaxZ > oMinZ) return true;
    }
    return false;
}

void PieViewerWidget::addBlock(int shapeType, const QRectF& uvRect) {
    QVector3D sz(40, 20, 48);
    if (shapeType == 1) sz = QVector3D(48, 22, 64);
    else if (shapeType == 2) sz = QVector3D(48, 20, 48);
    else if (shapeType == 3) sz = QVector3D(36, 22, 36);
    else if (shapeType == 4) sz = QVector3D(44, 32, 44);
    else if (shapeType == 5) sz = QVector3D(24, 16, 30);
    else if (shapeType == 6) sz = QVector3D(18, 16, 52);
    else if (shapeType == 7) sz = QVector3D(26, 26, 26);
    else if (shapeType == 8) sz = QVector3D(48, 8, 56);
    else if (shapeType == 9) sz = QVector3D(8, 18, 64);
    else if (shapeType == 10) sz = QVector3D(12, 12, 56);
    else if (shapeType == 11) sz = QVector3D(36, 10, 36);
    else if (shapeType == 12) sz = QVector3D(34, 16, 28);
    else if (shapeType == 13) sz = QVector3D(12, 34, 12);
    else if (shapeType == 14) sz = QVector3D(48, 16, 24);
    else if (shapeType == 15) sz = QVector3D(52, 22, 68);
    else if (shapeType == 16) sz = QVector3D(44, 24, 44);
    else if (shapeType == 17) sz = QVector3D(48, 18, 56);
    else if (shapeType == 18) sz = QVector3D(44, 20, 56);
    else if (shapeType == 19) sz = QVector3D(46, 22, 52);
    else if (shapeType == 20) sz = QVector3D(48, 20, 48);
    else if (shapeType == 21) sz = QVector3D(52, 24, 44);
    else if (shapeType == 22) sz = QVector3D(36, 18, 52);

    QVector3D spawnPos(-64.0f, 0.0f, 0.0f);
    while (overlapsOtherBlocks(-1, spawnPos, sz) && spawnPos.x() > -220.0f) spawnPos.setX(spawnPos.x() - 16.0f);

    m_blocks.append({shapeType, spawnPos, sz, uvRect, QVector3D(0, 0, 0), m_texName});
    m_selBlock = m_blocks.size() - 1;
    m_carrying = true; m_carryY = 0.0f; m_grabOffset = QVector3D(0, 0, 0); setFocus();
    emit selectionChanged();
    update();
}

int PieViewerWidget::computeRecommendedHitpoints(const QString& sizeClass) const {
    int baseHp = 160;
    if (sizeClass == "LIGHT") baseHp = 85;
    else if (sizeClass == "HEAVY") baseHp = 280;
    else if (sizeClass == "SUPER HEAVY") baseHp = 450;

    double totalVol = 0.0;
    for (const PieBlock& b : m_blocks) {
        totalVol += double(qMax(1.0f, b.size.x())) * double(qMax(1.0f, b.size.y())) * double(qMax(1.0f, b.size.z()));
    }
    if (m_blocks.isEmpty() && !m_basePoints.isEmpty()) {
        QVector3D bMin = m_basePoints.first(), bMax = m_basePoints.first();
        for (const QVector3D& p : m_basePoints) {
            bMin.setX(qMin(bMin.x(), p.x())); bMin.setY(qMin(bMin.y(), p.y())); bMin.setZ(qMin(bMin.z(), p.z()));
            bMax.setX(qMax(bMax.x(), p.x())); bMax.setY(qMax(bMax.y(), p.y())); bMax.setZ(qMax(bMax.z(), p.z()));
        }
        QVector3D d = bMax - bMin;
        totalVol = double(qMax(1.0f, d.x())) * double(qMax(1.0f, d.y())) * double(qMax(1.0f, d.z()));
    }
    int volBonus = qRound(totalVol / 450.0);
    int partBonus = blockCount() * 15;
    return qMax(25, baseHp + volBonus + partBonus);
}
void PieViewerWidget::deleteSelectedBlock() {
    if (m_selBlock < 0) return;
    if (!m_blocks.isEmpty()) {
        if (m_selBlock < m_blocks.size()) {
            m_blocks.removeAt(m_selBlock);
            m_selBlock = -1;
            m_carrying = false;
            emit selectionChanged();
            update();
        }
    } else if (m_selBlock < m_basePartTex.size()) {
        int delPart = m_selBlock;
        for (int i = m_basePolys.size() - 1; i >= 0; --i) {
            if (m_basePolys.at(i).partId == delPart) {
                m_basePolys.removeAt(i);
            } else if (m_basePolys.at(i).partId > delPart) {
                m_basePolys[i].partId -= 1;
            }
        }
        m_basePartTex.removeAt(delPart);
        m_selBlock = -1;
        m_carrying = false;
        emit selectionChanged();
        update();
    }
}
QMatrix4x4 PieViewerWidget::currentProjMatrix() const {
    QMatrix4x4 proj;
    proj.perspective(45.0f, float(width()) / float(qMax(1, height())), 0.5f, 5000.0f);
    return proj;
}

QMatrix4x4 PieViewerWidget::currentViewMatrix() const {
    QMatrix4x4 view;
    view.translate(0.0f, -15.0f, -m_zoom);
    view.rotate(m_pitch, 1.0f, 0.0f, 0.0f);
    view.rotate(m_yaw, 0.0f, 1.0f, 0.0f);
    return view;
}
QPointF PieViewerWidget::projectToScreen(const QVector3D& worldPt) const {
    QVector3D ndc = (currentProjMatrix() * currentViewMatrix()).map(worldPt);
    return QPointF((ndc.x() * 0.5f + 0.5f) * width(), (1.0f - (ndc.y() * 0.5f + 0.5f)) * height());
}

void PieViewerWidget::screenToRay(const QPoint& screenPos, QVector3D& outOrigin, QVector3D& outDir) const {
    QMatrix4x4 inv = (currentProjMatrix() * currentViewMatrix()).inverted();
    float nx = (2.0f * float(screenPos.x()) / float(qMax(1, width()))) - 1.0f;
    float ny = 1.0f - (2.0f * float(screenPos.y()) / float(qMax(1, height())));
    QVector3D nearPt = inv.map(QVector3D(nx, ny, -1.0f));
    QVector3D farPt  = inv.map(QVector3D(nx, ny,  1.0f));
    outOrigin = nearPt;
    outDir = (farPt - nearPt).normalized();
}

QVector3D PieViewerWidget::screenToPlaneY(const QPoint& screenPos, float planeY) const {
    QVector3D orig, dir;
    screenToRay(screenPos, orig, dir);
    if (qAbs(dir.y()) < 0.0001f) return QVector3D(0, planeY, 0);
    float t = qBound(-2000.0f, (planeY - orig.y()) / dir.y(), 2000.0f);
    return orig + dir * t;
}

int PieViewerWidget::rayPickBlock(const QPoint& screenPos) const {
    QVector3D orig, dir;
    screenToRay(screenPos, orig, dir);
    float bestT = 1e9f;
    int bestIdx = -1;

    for (int i = 0; i < m_blocks.size(); ++i) {
        const PieBlock& b = m_blocks.at(i);
        QVector3D pivot(b.pos.x(), b.pos.y() + b.size.y() * 0.5f, b.pos.z());
        QMatrix4x4 invRot;
        invRot.rotate(-b.rot.z(), 0.0f, 0.0f, 1.0f);
        invRot.rotate(-b.rot.x(), 1.0f, 0.0f, 0.0f);
        invRot.rotate(-b.rot.y(), 0.0f, 1.0f, 0.0f);

        QVector3D lo = invRot.map(orig - pivot);
        QVector3D ld = invRot.map(dir);

        QVector3D bMin(-b.size.x() * 0.5f, -b.size.y() * 0.5f, -b.size.z() * 0.5f);
        QVector3D bMax( b.size.x() * 0.5f,  b.size.y() * 0.5f,  b.size.z() * 0.5f);

        float tmin = 0.0f, tmax = 1e9f;
        for (int axis = 0; axis < 3; ++axis) {
            float o = (axis == 0) ? lo.x() : (axis == 1 ? lo.y() : lo.z());
            float d = (axis == 0) ? ld.x() : (axis == 1 ? ld.y() : ld.z());
            float mn = (axis == 0) ? bMin.x() : (axis == 1 ? bMin.y() : bMin.z());
            float mx = (axis == 0) ? bMax.x() : (axis == 1 ? bMax.y() : bMax.z());
            if (qAbs(d) < 1e-6f) {
                if (o < mn || o > mx) { tmin = 1e9f; break; }
            } else {
                float t1 = (mn - o) / d, t2 = (mx - o) / d;
                if (t1 > t2) qSwap(t1, t2);
                tmin = qMax(tmin, t1);
                tmax = qMin(tmax, t2);
                if (tmin > tmax) { tmin = 1e9f; break; }
            }
        }
        if (tmin < bestT && tmin < 1e8f) { bestT = tmin; bestIdx = i; }
    }
    if (bestIdx >= 0 || !m_blocks.isEmpty() || m_basePartTex.isEmpty()) return bestIdx;

    // Ray-triangle intersection on m_basePolys when editing an existing .PIE model
    for (const PiePoly& poly : m_basePolys) {
        if (poly.partId < 0 || poly.indices.size() < 3) continue;
        for (int k = 1; k + 1 < poly.indices.size(); ++k) {
            int i0 = poly.indices.at(0), i1 = poly.indices.at(k), i2 = poly.indices.at(k + 1);
            if (i0 < 0 || i1 < 0 || i2 < 0 || i0 >= m_basePoints.size() || i1 >= m_basePoints.size() || i2 >= m_basePoints.size()) continue;
            QVector3D v0 = m_basePoints.at(i0), v1 = m_basePoints.at(i1), v2 = m_basePoints.at(i2);
            QVector3D e1 = v1 - v0, e2 = v2 - v0;
            QVector3D h = QVector3D::crossProduct(dir, e2);
            float a = QVector3D::dotProduct(e1, h);
            if (qAbs(a) < 1e-6f) continue;
            float f = 1.0f / a;
            QVector3D s = orig - v0;
            float u = f * QVector3D::dotProduct(s, h);
            if (u < 0.0f || u > 1.0f) continue;
            QVector3D q = QVector3D::crossProduct(s, e1);
            float v = f * QVector3D::dotProduct(dir, q);
            if (v < 0.0f || u + v > 1.0f) continue;
            float t = f * QVector3D::dotProduct(e2, q);
            if (t > 0.0f && t < bestT) { bestT = t; bestIdx = poly.partId; }
        }
    }
    return bestIdx;
}

bool PieViewerWidget::savePieChanges() {
    if (m_loadedFullPath.isEmpty()) return false;
    QVector<QVector3D> pts; QVector<PiePoly> polys; buildCombinedMesh(pts, polys);
    if (pts.isEmpty() || polys.isEmpty()) return false;

    QStringList usedTex;
    if (!m_texName.isEmpty()) usedTex.append(m_texName);
    if (m_bakePropIntoPie && m_propType >= 0 && !m_propTexName.isEmpty() && !usedTex.contains(m_propTexName, Qt::CaseInsensitive)) {
        usedTex.append(m_propTexName);
    }
    for (const PieBlock& b : m_blocks) {
        if (!b.texName.isEmpty() && !usedTex.contains(b.texName, Qt::CaseInsensitive)) usedTex.append(b.texName);
    }

    QString exportTexName = m_texName.isEmpty() ? "page-95-metal-plates.png" : m_texName;
    if (usedTex.size() > 1) {
        QImage atlas(1024, 1024, QImage::Format_ARGB32);
        atlas.fill(Qt::transparent);
        QPainter ap(&atlas);
        for (int q = 0; q < qMin(4, usedTex.size()); ++q) {
            QString tp = resolveAssetPath(usedTex.at(q), {"data/mp/texpages", "data/base/texpages"});
            QImage sub(tp);
            if (!sub.isNull()) ap.drawImage(QRect((q % 2) * 512, (q / 2) * 512, 512, 512), sub);
        }
        ap.end();
        QString baseSlug = QFileInfo(m_loadedName).completeBaseName().toLower();
        exportTexName = "page-99-comp-" + baseSlug + ".png";
        QString outAtlasPath = m_repoRoot + "/data/mp/texpages/" + exportTexName;
        QDir().mkpath(m_repoRoot + "/data/mp/texpages");
        atlas.save(outAtlasPath, "PNG");

        for (PiePoly& poly : polys) {
            QString tName = m_texName;
            if (poly.blockId == -2 && !m_propTexName.isEmpty()) {
                tName = m_propTexName;
            } else if (poly.blockId >= 0 && poly.blockId < m_blocks.size() && !m_blocks.at(poly.blockId).texName.isEmpty()) {
                tName = m_blocks.at(poly.blockId).texName;
            }
            int q = qBound(0, usedTex.indexOf(tName), 3);
            float ox = (q % 2) * 0.5f, oy = (q / 2) * 0.5f;
            for (QVector2D& uv : poly.uvs) {
                uv.setX(ox + uv.x() * 0.5f);
                uv.setY(oy + uv.y() * 0.5f);
            }
        }
    }

    QFile f(m_loadedFullPath); if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return false;
    QTextStream out(&f);
    out << "PIE 3\nTYPE 200\nTEXTURE 0 " << exportTexName << " 0 0\nLEVELS 1\nLEVEL 1\n";
    out << "POINTS " << pts.size() << "\n";
    for (const QVector3D& pt : pts) out << "\t" << pt.x() << " " << pt.y() << " " << pt.z() << "\n";
    out << "POLYGONS " << polys.size() << "\n";
    for (const PiePoly& poly : polys) {
        out << "\t200 " << poly.indices.size();
        for (int idx : poly.indices) out << " " << idx;
        for (int i = 0; i < poly.indices.size(); ++i) {
            QVector2D uv = (i < poly.uvs.size()) ? poly.uvs.at(i) : QVector2D(0, 0);
            out << " " << uv.x() << " " << uv.y();
        }
        out << "\n";
    }
    QVector<QVector3D> exportConns = m_connectors;
    if (m_propType >= 0) {
        auto drawBox = [](float x0, float y0, float z0, float x1, float y1, float z1) {
            glBegin(GL_QUADS);
            glVertex3f(x0,y1,z0); glVertex3f(x1,y1,z0); glVertex3f(x1,y1,z1); glVertex3f(x0,y1,z1);
            glVertex3f(x0,y0,z1); glVertex3f(x1,y0,z1); glVertex3f(x1,y0,z0); glVertex3f(x0,y0,z0);
            glVertex3f(x0,y0,z1); glVertex3f(x0,y1,z1); glVertex3f(x1,y1,z1); glVertex3f(x1,y0,z1);
            glVertex3f(x1,y0,z0); glVertex3f(x1,y1,z0); glVertex3f(x0,y1,z0); glVertex3f(x0,y0,z0);
            glVertex3f(x0,y0,z0); glVertex3f(x0,y1,z0); glVertex3f(x0,y1,z1); glVertex3f(x0,y0,z1);
            glVertex3f(x1,y0,z1); glVertex3f(x1,y1,z1); glVertex3f(x1,y1,z0); glVertex3f(x1,y0,z0);
            glEnd();
            glColor3f(0.12f, 0.16f, 0.22f);
            glBegin(GL_LINE_LOOP); glVertex3f(x0,y1,z0); glVertex3f(x1,y1,z0); glVertex3f(x1,y1,z1); glVertex3f(x0,y1,z1); glEnd();
            glBegin(GL_LINE_LOOP); glVertex3f(x0,y0,z0); glVertex3f(x1,y0,z0); glVertex3f(x1,y0,z1); glVertex3f(x0,y0,z1); glEnd();
        };

        auto drawSingleProp = [&](float px, float py, float pz, float sideSign) {
            if (!m_propPts.isEmpty() && !m_propPolys.isEmpty()) {
                glPushMatrix();
                glTranslatef(px, py, pz);
                                float mSign = (px >= 0.0f) ? 1.0f : -1.0f;
                if (m_propType == 4) glRotatef(180.0f, 0.0f, 1.0f, 0.0f);
                glScalef(m_propScaleVec.x() * mSign, m_propScaleVec.y(), m_propScaleVec.z());
                QOpenGLTexture* pt = nullptr;
if (!m_propTexName.isEmpty()) {
    if (!m_blockTextures.contains(m_propTexName)) {
        QString tp = resolveAssetPath(m_propTexName, {"data/mp/texpages", "data/base/texpages"});
        if (!tp.isEmpty()) {
            QImage im(tp);
            if (!im.isNull()) {
                auto* nt = new QOpenGLTexture(im);
                nt->setMinificationFilter(QOpenGLTexture::Nearest);
                nt->setMagnificationFilter(QOpenGLTexture::Nearest);
                m_blockTextures.insert(m_propTexName, nt);
            }
        }
    }
    pt = m_blockTextures.value(m_propTexName, nullptr);
}
                if (pt) { glEnable(GL_TEXTURE_2D); pt->bind(0); glColor3f(1.0f, 1.0f, 1.0f); }
                else { glDisable(GL_TEXTURE_2D); glColor3f(0.45f, 0.52f, 0.60f); }
                for (const PiePoly& poly : m_propPolys) {
                    if (poly.indices.size() >= 3) {
                        int i0 = poly.indices.at(0), i1 = poly.indices.at(1), i2 = poly.indices.at(2);
                        if (i0 < m_propPts.size() && i1 < m_propPts.size() && i2 < m_propPts.size()) {
                            QVector3D n = QVector3D::normal(m_propPts.at(i0), m_propPts.at(i1), m_propPts.at(i2));
                            float shade = 0.85f + 0.30f * qAbs(QVector3D::dotProduct(n, QVector3D(0.45f, 0.82f, 0.36f).normalized()));
                            glColor3f(shade, shade, shade * 1.04f);
                        }
                    }
                    glBegin(GL_TRIANGLE_FAN);
                    for (int i = 0; i < poly.indices.size(); ++i) {
                        int idx = poly.indices.at(i);
                        if (idx < 0 || idx >= m_propPts.size()) continue;
                        if (i < poly.uvs.size()) glTexCoord2f(poly.uvs.at(i).x(), poly.uvs.at(i).y());
                        glVertex3f(m_propPts.at(idx).x(), m_propPts.at(idx).y(), m_propPts.at(idx).z());
                    }
                    glEnd();
                }
                glDisable(GL_TEXTURE_2D);
                glPopMatrix();
                return;
            }
            glPushMatrix();
            glTranslatef(px, py, pz);
            glScalef(m_propScale, m_propScale, m_propScale);
            glDisable(GL_TEXTURE_2D);

            if (m_propType == 0) { // Wheels (3 heavy off-road tires + axle hubs)
                for (float wz : {-24.0f, 0.0f, 24.0f}) {
                    glColor3f(0.20f, 0.22f, 0.25f);
                    drawBox(-6.0f, 0.0f, wz - 9.0f, 6.0f, 18.0f, wz + 9.0f);
                    glColor3f(0.58f, 0.64f, 0.70f);
                    drawBox(-6.8f, 5.0f, wz - 4.0f, 6.8f, 13.0f, wz + 4.0f);
                }
            } else if (m_propType == 1) { // Half-Tracks (front steering wheel + rear armored track pod)
                glColor3f(0.20f, 0.22f, 0.25f);
                drawBox(-6.0f, 0.0f, 22.0f, 6.0f, 17.0f, 38.0f);
                glColor3f(0.34f, 0.38f, 0.44f);
                drawBox(-7.5f, 0.0f, -36.0f, 7.5f, 16.0f, 14.0f);
                glColor3f(0.55f, 0.60f, 0.66f);
                drawBox(-8.2f, 11.0f, -34.0f, 8.2f, 16.5f, 12.0f);
            } else if (m_propType == 2 || m_propType == 3) { // Heavy Tracks / Super-Heavy Twin Tracks
                float tw = (m_propType == 3) ? 12.0f : 8.5f;
                float td = (m_propType == 3) ? 44.0f : 38.0f;
                glColor3f(0.28f, 0.32f, 0.36f);
                drawBox(-tw, 0.0f, -td, tw, 17.0f, td);
                glColor3f(0.52f, 0.58f, 0.64f);
                drawBox(-tw - 0.8f, 11.0f, -td + 3.0f, tw + 0.8f, 17.5f, td - 3.0f);
                for (float rz = -td + 8.0f; rz <= td - 8.0f; rz += 14.0f) {
                    glColor3f(0.18f, 0.20f, 0.24f);
                    drawBox(-tw - 0.5f, 2.0f, rz - 4.0f, tw + 0.5f, 9.0f, rz + 4.0f);
                }
            } else if (m_propType == 4) { // Hovercraft Flared Skirt
                glColor3f(0.22f, 0.26f, 0.30f);
                drawBox(-13.0f, 0.0f, -40.0f, 13.0f, 9.0f, 40.0f);
                glColor3f(0.46f, 0.56f, 0.66f);
                drawBox(-10.0f, 9.0f, -34.0f, 10.0f, 14.0f, 34.0f);
            } else if (m_propType == 5 || m_propType == 6) { // Mech / Cyborg Legs or Arachnid Pods
                float zOffs = (m_propType == 6) ? 16.0f : 0.0f;
                for (float lz : (m_propType == 6 ? QVector<float>{-zOffs, zOffs} : QVector<float>{0.0f})) {
                    glColor3f(0.48f, 0.54f, 0.60f);
                    drawBox(-6.0f, 12.0f, lz - 6.0f, 6.0f, 24.0f, lz + 6.0f);
                    glColor3f(0.32f, 0.36f, 0.42f);
                    drawBox(-5.0f, 3.0f, lz - 5.0f, 5.0f, 12.0f, lz + 5.0f);
                    glColor3f(0.22f, 0.25f, 0.28f);
                    drawBox(-8.0f, 0.0f, lz - 11.0f, 8.0f, 3.5f, lz + 13.0f);
                }
            } else { // VTOL Twin Jet Nacelles
                glColor3f(0.46f, 0.54f, 0.64f);
                drawBox(-8.0f, 6.0f, -24.0f, 8.0f, 18.0f, 22.0f);
                glColor3f(0.20f, 0.72f, 0.95f);
                drawBox(-6.0f, 8.0f, -27.0f, 6.0f, 16.0f, -24.0f);
            }

            // Highlight outline when actively carrying propulsion
            if (m_carryingProp) {
                glColor3f(0.15f, 1.0f, 0.55f);
                glLineWidth(2.0f);
                glBegin(GL_LINES);
                glVertex3f(0, 10.0f, 0); glVertex3f(-sideSign * 18.0f, 10.0f, 0);
                glEnd();
                glLineWidth(1.0f);
            }
            glPopMatrix();
        };

        float sign = (m_propPos.x() >= 0.0f) ? 1.0f : -1.0f;
        drawSingleProp(m_propPos.x(), m_propPos.y(), m_propPos.z(), sign);
        if (m_propMirror && qAbs(m_propPos.x()) > 1.0f) {
            drawSingleProp(-m_propPos.x(), m_propPos.y(), m_propPos.z(), -sign);
        }
    }
    if (m_rHeld && m_selBlock >= 0 && m_selBlock < m_blocks.size()) {
        drawRotationGizmo(m_blocks.at(m_selBlock));
    }

    QPainter p(this); p.setPen(QColor(150, 215, 255));
    QString selInfo = (m_selBlock >= 0 && m_selBlock < m_blocks.size())
        ? QString("SELECTED PART #%1 (%2)").arg(m_selBlock + 1).arg(textureName())
        : "ALL PARTS (Click a part to paint individually)";
    p.drawText(10, 20, m_loadedName.isEmpty() ? "Select an item or create a 3D model" : QString("Model: %1 | Parts: %2 | %3 | %4")
               .arg(m_loadedName).arg(m_blocks.size()).arg(selInfo).arg(m_carrying ? "CARRYING" : "IDLE"));
    p.drawText(10, height() - 10, "LMB: Select Part | Double-LMB: Grab | RMB on Part: Drop/Delete | RMB Drag: Orbit | Hold R: Rotate");
}
void PieViewerWidget::buildCombinedMesh(QVector<QVector3D>& outPts, QVector<PiePoly>& outPolys) const {
    outPts = m_basePoints; outPolys = m_basePolys;

    auto addBubbledDome = [&](QVector<QVector3D>& pts, QVector<QVector<int>>& polys,
                              float x0, float y0, float z0, float x1, float y1, float z1,
                              float bulgeX, float bulgeY, float bulgeZ) {
        int s = pts.size();
        float mx = (x0 + x1) * 0.5f, my = (y0 + y1) * 0.5f, mz = (z0 + z1) * 0.5f;
        float rx = (x1 - x0) * 0.34f, ry = (y1 - y0) * 0.34f, rz = (z1 - z0) * 0.34f;
        // Base perimeter ring (0..3) + raised convex bubble crown ring (4..7)
        pts.append({x0, y0, z0}); pts.append({x1, y0, z0}); pts.append({x1, y1, z1}); pts.append({x0, y1, z1});
        pts.append({mx - rx + bulgeX, my - ry + bulgeY, mz - rz + bulgeZ});
        pts.append({mx + rx + bulgeX, my - ry + bulgeY, mz - rz + bulgeZ});
        pts.append({mx + rx + bulgeX, my + ry + bulgeY, mz + rz + bulgeZ});
        pts.append({mx - rx + bulgeX, my + ry + bulgeY, mz + rz + bulgeZ});
        polys.append({s+4, s+5, s+6, s+7}); // Convex outer glass crown
        polys.append({s+0, s+1, s+5, s+4}); // Lower curved bezel
        polys.append({s+1, s+2, s+6, s+5}); // Right curved side
        polys.append({s+2, s+3, s+7, s+6}); // Upper curved brow
        polys.append({s+3, s+0, s+4, s+7}); // Left curved side
    };

    auto addExtrudedBox = [&](QVector<QVector3D>& pts, QVector<QVector<int>>& polys,
                              float x0, float y0, float z0, float x1, float y1, float z1) {
        int s = pts.size();
        pts.append({x0,y0,z0}); pts.append({x1,y0,z0}); pts.append({x1,y0,z1}); pts.append({x0,y0,z1});
        pts.append({x0,y1,z0}); pts.append({x1,y1,z0}); pts.append({x1,y1,z1}); pts.append({x0,y1,z1});
        polys.append({s+0,s+1,s+2,s+3}); polys.append({s+4,s+7,s+6,s+5});
        polys.append({s+0,s+4,s+5,s+1}); polys.append({s+1,s+5,s+6,s+2});
        polys.append({s+2,s+6,s+7,s+3}); polys.append({s+3,s+7,s+4,s+0});
    };

    for (int bi = 0; bi < m_blocks.size(); ++bi) {
        const PieBlock& b = m_blocks.at(bi);
        int baseIdx = outPts.size();
        float cx = b.pos.x(), cy = b.pos.y(), cz = b.pos.z();
        float hw = b.size.x() * 0.5f, h = b.size.y(), hd = b.size.z() * 0.5f;
        QVector<QVector3D> pts; QVector<QVector<int>> polys;

        if (b.shapeType == 1 || b.shapeType == 14) {
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw,cy,cz+hd}, {cx-hw,cy,cz+hd}, {cx-hw,cy+h,cz-hd}, {cx+hw,cy+h,cz-hd} };
            polys = { {0,1,2,3}, {0,4,5,1}, {4,3,2,5}, {0,3,4}, {1,5,2} };
            addExtrudedBox(pts, polys, cx-hw-1.2f, cy+1.5f, cz-hd*0.85f, cx-hw, cy+h*0.48f, cz+hd*0.35f);
            addExtrudedBox(pts, polys, cx+hw, cy+1.5f, cz-hd*0.85f, cx+hw+1.2f, cy+h*0.48f, cz+hd*0.35f);
        } else if (b.shapeType == 2) {
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw,cy,cz+hd}, {cx-hw,cy,cz+hd}, {cx-hw,cy+h,cz+hd}, {cx+hw,cy+h,cz+hd} };
            polys = { {0,1,2,3}, {2,4,5,3}, {0,1,5,4}, {0,4,3}, {1,2,5} };
            addExtrudedBox(pts, polys, cx-hw*0.78f, cy+h*0.35f, cz-hd*0.45f, cx+hw*0.78f, cy+h*0.65f, cz+hd*0.55f);
        } else if (b.shapeType == 3) {
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw,cy,cz+hd}, {cx-hw,cy,cz+hd}, {cx-hw,cy+h,cz-hd} };
            polys = { {0,1,2,3}, {0,4,1}, {1,4,2}, {2,4,3}, {3,4,0} };
        } else if (b.shapeType == 4) {
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw,cy,cz+hd}, {cx-hw,cy,cz+hd}, {cx,cy+h,cz} };
            polys = { {0,1,2,3}, {0,4,1}, {1,4,2}, {2,4,3}, {3,4,0} };
            addExtrudedBox(pts, polys, cx-hw-1.5f, cy, cz-hd-1.5f, cx+hw+1.5f, cy+qMin(4.0f, h*0.18f), cz+hd+1.5f);
        } else if (b.shapeType == 5) {
            float bw = hw * 0.25f, bh = h * 0.35f;
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw,cy,cz+hd}, {cx-hw,cy,cz+hd}, {cx-hw,cy+h,cz-hd}, {cx+hw,cy+h,cz-hd}, {cx+hw,cy+h,cz+hd}, {cx-hw,cy+h,cz+hd},
                    {cx-bw,cy+bh,cz+hd}, {cx+bw,cy+bh,cz+hd}, {cx+bw,cy+bh,cz+hd+b.size.z()*1.1f}, {cx-bw,cy+bh,cz+hd+b.size.z()*1.1f},
                    {cx-bw,cy+bh+bw*2,cz+hd}, {cx+bw,cy+bh+bw*2,cz+hd}, {cx+bw,cy+bh+bw*2,cz+hd+b.size.z()*1.1f}, {cx-bw,cy+bh+bw*2,cz+hd+b.size.z()*1.1f} };
            polys = { {0,1,2,3}, {4,7,6,5}, {0,4,5,1}, {1,5,6,2}, {2,6,7,3}, {3,7,4,0}, {8,9,10,11}, {12,15,14,13}, {8,12,13,9}, {9,13,14,10}, {10,14,15,11}, {11,15,12,8} };
            addExtrudedBox(pts, polys, cx-hw*0.65f, cy+h, cz-hd*0.65f, cx+hw*0.65f, cy+h+1.6f, cz+hd*0.65f);
            addExtrudedBox(pts, polys, cx-bw*1.45f, cy+bh-0.8f, cz+hd, cx+bw*1.45f, cy+bh+bw*2+0.8f, cz+hd+4.0f);
        } else if (b.shapeType == 6) {
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw*0.75f,cy,cz+hd}, {cx-hw*0.75f,cy,cz+hd},
                    {cx-hw*0.8f,cy+h,cz-hd*0.85f}, {cx+hw*0.8f,cy+h,cz-hd*0.85f}, {cx+hw*0.6f,cy+h,cz+hd*0.85f}, {cx-hw*0.6f,cy+h,cz+hd*0.85f} };
            polys = { {0,1,2,3}, {4,7,6,5}, {0,4,5,1}, {1,5,6,2}, {2,6,7,3}, {3,7,4,0} };
            addExtrudedBox(pts, polys, cx-hw*0.55f, cy+h, cz-hd*0.65f, cx+hw*0.55f, cy+h+1.4f, cz+hd*0.65f);
        } else if (b.shapeType == 11) {
            float cx1 = hw * 0.45f, cz1 = hd * 0.45f;
            pts = { {cx-cx1,cy,cz-hd}, {cx+cx1,cy,cz-hd}, {cx+hw,cy,cz-cz1}, {cx+hw,cy,cz+cz1}, {cx+cx1,cy,cz+hd}, {cx-cx1,cy,cz+hd}, {cx-hw,cy,cz+cz1}, {cx-hw,cy,cz-cz1},
                    {cx-cx1,cy+h,cz-hd}, {cx+cx1,cy+h,cz-hd}, {cx+hw,cy+h,cz-cz1}, {cx+hw,cy+h,cz+cz1}, {cx+cx1,cy+h,cz+hd}, {cx-cx1,cy+h,cz+hd}, {cx-hw,cy+h,cz+cz1}, {cx-hw,cy+h,cz-cz1} };
            polys = { {0,1,2,3,4,5,6,7}, {8,15,14,13,12,11,10,9}, {0,8,9,1}, {1,9,10,2}, {2,10,11,3}, {3,11,12,4}, {4,12,13,5}, {5,13,14,6}, {6,14,15,7}, {7,15,8,0} };
            addExtrudedBox(pts, polys, cx-hw*0.55f, cy+h, cz-hd*0.55f, cx+hw*0.55f, cy+h+1.8f, cz+hd*0.55f);
        } else if (b.shapeType == 15) {
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw,cy,cz+hd}, {cx-hw,cy,cz+hd},
                    {cx-hw*0.75f,cy+h*0.75f,cz-hd*0.85f}, {cx+hw*0.75f,cy+h*0.75f,cz-hd*0.85f}, {cx+hw*0.75f,cy+h*0.75f,cz+hd*0.85f}, {cx-hw*0.75f,cy+h*0.75f,cz+hd*0.85f},
                    {cx-hw*0.35f,cy+h,cz-hd*0.65f}, {cx+hw*0.35f,cy+h,cz-hd*0.65f}, {cx+hw*0.35f,cy+h,cz+hd*0.65f}, {cx-hw*0.35f,cy+h,cz+hd*0.65f} };
            polys = { {0,1,2,3}, {0,4,5,1}, {4,8,9,5}, {8,11,10,9}, {11,7,6,10}, {7,3,2,6}, {0,3,7,4}, {4,7,11,8}, {1,5,6,2}, {5,9,10,6} };
            addExtrudedBox(pts, polys, cx-hw*0.18f, cy+h*0.95f, cz-hd*0.58f, cx+hw*0.18f, cy+h+1.8f, cz+hd*0.58f);
        } else if (b.shapeType == 16) {
            float m = 0.62f;
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw,cy,cz+hd}, {cx-hw,cy,cz+hd},
                    {cx-hw*m,cy+h*0.68f,cz-hd*m}, {cx+hw*m,cy+h*0.68f,cz-hd*m}, {cx+hw*m,cy+h*0.68f,cz+hd*m}, {cx-hw*m,cy+h*0.68f,cz+hd*m},
                    {cx,cy+h,cz} };
            polys = { {0,1,2,3}, {0,4,5,1}, {1,5,6,2}, {2,6,7,3}, {3,7,4,0}, {4,8,5}, {5,8,6}, {6,8,7}, {7,8,4} };
            addExtrudedBox(pts, polys, cx-hw-1.2f, cy, cz-hd-1.2f, cx+hw+1.2f, cy+qMin(3.5f, h*0.16f), cz+hd+1.2f);
        } else if (b.shapeType == 17) {
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw,cy,cz+hd}, {cx-hw,cy,cz+hd},
                    {cx-hw*0.55f,cy+h,cz-hd*0.75f}, {cx+hw*0.55f,cy+h,cz-hd*0.75f}, {cx+hw*0.55f,cy+h,cz+hd*0.75f}, {cx-hw*0.55f,cy+h,cz+hd*0.75f} };
            polys = { {0,1,2,3}, {4,7,6,5}, {0,4,5,1}, {1,5,6,2}, {2,6,7,3}, {3,7,4,0} };
            addExtrudedBox(pts, polys, cx-hw*0.42f, cy+h, cz-hd*0.60f, cx+hw*0.42f, cy+h+1.6f, cz+hd*0.60f);
        } else if (b.shapeType == 18 || b.shapeType == 22) {
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw*0.72f,cy,cz+hd}, {cx-hw*0.72f,cy,cz+hd},
                    {cx-hw*0.75f,cy+h,cz-hd*0.75f}, {cx+hw*0.75f,cy+h,cz-hd*0.75f},
                    {cx+hw*0.52f,cy+h*0.42f,cz+hd*0.85f}, {cx-hw*0.52f,cy+h*0.42f,cz+hd*0.85f} };
            polys = { {0,1,2,3}, {4,7,6,5}, {0,4,5,1}, {1,5,6,2}, {2,6,7,3}, {3,7,4,0} };
            addExtrudedBox(pts, polys, cx-hw*0.58f, cy+h, cz-hd*0.62f, cx+hw*0.58f, cy+h+1.4f, cz-hd*0.15f);
        } else if (b.shapeType == 19) {
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw*0.85f,cy,cz+hd*0.65f}, {cx,cy,cz+hd}, {cx-hw*0.85f,cy,cz+hd*0.65f},
                    {cx-hw*0.65f,cy+h,cz-hd*0.55f}, {cx+hw*0.65f,cy+h,cz-hd*0.55f}, {cx+hw*0.45f,cy+h*0.65f,cz+hd*0.55f}, {cx-hw*0.45f,cy+h*0.65f,cz+hd*0.55f} };
            polys = { {0,1,2,3,4}, {5,8,7,6}, {0,5,6,1}, {1,6,7,2}, {2,7,3}, {3,7,8}, {3,8,4}, {4,8,5,0} };
            // 3D panoramic bubbled dome crown + front bubble visor
            addBubbledDome(pts, polys, cx-hw*0.58f, cy+h*0.82f, cz-hd*0.48f, cx+hw*0.58f, cy+h*0.98f, cz+hd*0.48f, 0.0f, 3.4f, 1.2f);
            addBubbledDome(pts, polys, cx-hw*0.42f, cy+h*0.18f, cz+hd*0.88f, cx+hw*0.42f, cy+h*0.64f, cz+hd*0.55f, 0.0f, 1.2f, 3.0f);
        } else if (b.shapeType == 20) {
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw,cy,cz+hd*0.75f}, {cx-hw,cy,cz+hd*0.75f},
                    {cx-hw*0.92f,cy+h*0.62f,cz-hd*0.92f}, {cx+hw*0.92f,cy+h*0.62f,cz-hd*0.92f}, {cx+hw*0.92f,cy+h*0.62f,cz+hd*0.62f}, {cx-hw*0.92f,cy+h*0.62f,cz+hd*0.62f},
                    {cx-hw*0.88f,cy+h,cz-hd*0.88f}, {cx+hw*0.88f,cy+h,cz-hd*0.88f}, {cx+hw*0.95f,cy+h,cz+hd}, {cx-hw*0.95f,cy+h,cz+hd} };
            polys = { {0,1,2,3}, {8,11,10,9}, {0,4,5,1}, {1,5,6,2}, {2,6,7,3}, {3,7,4,0},
                      {4,8,9,5}, {5,9,10,6}, {6,10,11,7}, {7,11,8,4} };
            // Bubbled armored visor lens protruding beneath the brow
            addBubbledDome(pts, polys, cx-hw*0.80f, cy+h*0.64f, cz+hd*0.64f, cx+hw*0.80f, cy+h*0.92f, cz+hd*0.92f, 0.0f, 0.6f, 2.8f);
        } else if (b.shapeType == 21) {
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw,cy,cz+hd}, {cx-hw,cy,cz+hd},
                    {cx-hw*0.85f,cy+h,cz-hd*0.85f}, {cx+hw*0.85f,cy+h,cz-hd*0.85f}, {cx+hw*0.85f,cy+h,cz+hd*0.55f}, {cx-hw*0.85f,cy+h,cz+hd*0.55f} };
            polys = { {0,1,2,3}, {4,7,6,5}, {0,4,5,1}, {1,5,6,2}, {2,6,7,3}, {3,7,4,0} };
            // Twin bubbled bridge windscreens + raised command cupola
            addBubbledDome(pts, polys, cx-hw*0.78f, cy+h*0.18f, cz+hd*0.96f, cx-hw*0.08f, cy+h*0.92f, cz+hd*0.58f, -0.8f, 1.0f, 2.8f);
            addBubbledDome(pts, polys, cx+hw*0.08f, cy+h*0.18f, cz+hd*0.96f, cx+hw*0.78f, cy+h*0.92f, cz+hd*0.58f,  0.8f, 1.0f, 2.8f);
            addExtrudedBox(pts, polys, cx-hw*0.70f, cy+h, cz-hd*0.70f, cx+hw*0.70f, cy+h+1.6f, cz+hd*0.40f);
        } else {
            pts = { {cx-hw,cy,cz-hd}, {cx+hw,cy,cz-hd}, {cx+hw,cy,cz+hd}, {cx-hw,cy,cz+hd}, {cx-hw,cy+h,cz-hd}, {cx+hw,cy+h,cz-hd}, {cx+hw,cy+h,cz+hd}, {cx-hw,cy+h,cz+hd} };
            polys = { {0,1,2,3}, {4,7,6,5}, {0,4,5,1}, {1,5,6,2}, {2,6,7,3}, {3,7,4,0} };
            if (b.size.x() >= 14.0f && b.size.z() >= 14.0f) {
                addExtrudedBox(pts, polys, cx-hw*0.82f, cy+h, cz-hd*0.82f, cx+hw*0.82f, cy+h+1.4f, cz+hd*0.82f);
                if (b.size.x() >= 24.0f && b.size.z() >= 24.0f) {
                    addExtrudedBox(pts, polys, cx-hw*0.46f, cy+h+1.4f, cz-hd*0.46f, cx+hw*0.46f, cy+h+2.4f, cz+hd*0.46f);
                }
            }
            if (b.size.y() >= 10.0f && b.size.z() >= 18.0f) {
                addExtrudedBox(pts, polys, cx-hw-1.3f, cy+h*0.16f, cz-hd*0.78f, cx-hw, cy+h*0.84f, cz+hd*0.78f);
                addExtrudedBox(pts, polys, cx+hw, cy+h*0.16f, cz-hd*0.78f, cx+hw+1.3f, cy+h*0.84f, cz+hd*0.78f);
                int ribCount = qBound(2, int(b.size.z() / 22.0f), 4);
                for (int r = 0; r < ribCount; ++r) {
                    float rz = cz - hd*0.58f + (ribCount > 1 ? (r * (hd*1.16f) / float(ribCount - 1)) : 0.0f);
                    addExtrudedBox(pts, polys, cx-hw-2.1f, cy+h*0.22f, rz-1.6f, cx-hw-1.3f, cy+h*0.78f, rz+1.6f);
                    addExtrudedBox(pts, polys, cx+hw+1.3f, cy+h*0.22f, rz-1.6f, cx+hw+2.1f, cy+h*0.78f, rz+1.6f);
                }
            }
            if (b.size.y() >= 10.0f && b.size.x() >= 18.0f) {
                addExtrudedBox(pts, polys, cx-hw*0.76f, cy+h*0.18f, cz+hd, cx+hw*0.76f, cy+h*0.82f, cz+hd+1.3f);
                addExtrudedBox(pts, polys, cx-hw*0.76f, cy+h*0.18f, cz-hd-1.3f, cx+hw*0.76f, cy+h*0.82f, cz-hd);
            }
        }

        if (b.texName.contains("cockpit", Qt::CaseInsensitive) && b.shapeType < 18) {
            if (b.shapeType == 1 || b.shapeType == 14) {
                addBubbledDome(pts, polys, cx-hw*0.76f, cy+h*0.16f, cz+hd*0.84f, cx+hw*0.76f, cy+h*0.92f, cz-hd*0.84f, 0.0f, 2.4f, 2.6f);
            } else {
                addBubbledDome(pts, polys, cx-hw*0.72f, cy+h*0.20f, cz+hd, cx+hw*0.72f, cy+h*0.86f, cz+hd, 0.0f, 0.8f, 2.8f);
            }
        }
        QVector3D pivot(cx, cy + h * 0.5f, cz);
        QMatrix4x4 rotMat;
        rotMat.rotate(b.rot.y(), 0.0f, 1.0f, 0.0f);
        rotMat.rotate(b.rot.x(), 1.0f, 0.0f, 0.0f);
        rotMat.rotate(b.rot.z(), 0.0f, 0.0f, 1.0f);
        for (const QVector3D& v : pts) outPts.append(pivot + rotMat.map(v - pivot));

        for (const auto& f : polys) {
            PiePoly pp; pp.blockId = bi;
            for (int idx : f) pp.indices.append(baseIdx + idx);
            if (f.size() == 4) pp.uvs = { QVector2D(b.uv.left(), b.uv.top()), QVector2D(b.uv.right(), b.uv.top()), QVector2D(b.uv.right(), b.uv.bottom()), QVector2D(b.uv.left(), b.uv.bottom()) };
            else if (f.size() == 3) pp.uvs = { QVector2D(b.uv.left(), b.uv.top()), QVector2D(b.uv.right(), b.uv.top()), QVector2D(b.uv.center().x(), b.uv.bottom()) };
            else { for (int k = 0; k < f.size(); ++k) pp.uvs.append(QVector2D(b.uv.center().x(), b.uv.center().y())); }
            outPolys.append(pp);
        }
    if (m_bakePropIntoPie && m_propType >= 0 && !m_propPts.isEmpty()) {
        auto appendMirroredProp = [&](float px, float py, float pz, float mirrorSign) {
            int pBase = outPts.size();
            float zFlip = (m_propType == 4) ? -1.0f : 1.0f;
            for (const QVector3D& v : m_propPts) {
                outPts.append(QVector3D(px + v.x() * m_propScaleVec.x() * mirrorSign * zFlip, py + v.y() * m_propScaleVec.y(), pz + v.z() * m_propScaleVec.z() * zFlip));
            }
            for (const PiePoly& poly : m_propPolys) {
                PiePoly np; np.blockId = -2;
                if (mirrorSign < 0.0f) {
                    for (int k = poly.indices.size() - 1; k >= 0; --k) {
                        np.indices.append(pBase + poly.indices.at(k));
                        if (k < poly.uvs.size()) np.uvs.append(poly.uvs.at(k)); else np.uvs.append(QVector2D(0.1f, 0.1f));
                    }
                } else {
                    for (int k = 0; k < poly.indices.size(); ++k) {
                        np.indices.append(pBase + poly.indices.at(k));
                        if (k < poly.uvs.size()) np.uvs.append(poly.uvs.at(k)); else np.uvs.append(QVector2D(0.1f, 0.1f));
                    }
                }
                outPolys.append(np);
            }
        };
        appendMirroredProp(m_propPos.x(), m_propPos.y(), m_propPos.z(), 1.0f);
        if (m_propMirror && qAbs(m_propPos.x()) > 1.0f) {
            appendMirroredProp(-m_propPos.x(), m_propPos.y(), m_propPos.z(), -1.0f);
        }
    }    }
}

void PieViewerWidget::initializeGL() { initializeOpenGLFunctions(); glClearColor(0.06f, 0.09f, 0.14f, 1.0f); glEnable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); }
void PieViewerWidget::resizeGL(int w, int h) { glViewport(0, 0, w, qMax(1, h)); }
void PieViewerWidget::paintGL() {
    auto getTex = [&](const QString& fn) -> QOpenGLTexture* {
        if (fn.isEmpty()) return nullptr;
        if (m_blockTextures.contains(fn)) return m_blockTextures.value(fn);
        QString tp = resolveAssetPath(fn, {"data/mp/texpages", "data/base/texpages"});
        if (tp.isEmpty()) return nullptr;
        QImage img(tp);
        if (img.isNull()) return nullptr;
        auto* t = new QOpenGLTexture(img);
        t->setMinificationFilter(QOpenGLTexture::Nearest);
        t->setMagnificationFilter(QOpenGLTexture::Nearest);
        t->setWrapMode(QOpenGLTexture::Repeat);
        m_blockTextures.insert(fn, t);
        return t;
    };

    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDepthFunc(GL_LEQUAL); glDisable(GL_BLEND);
    glClearColor(0.06f, 0.09f, 0.14f, 1.0f); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); glDisable(GL_CULL_FACE);

    glMatrixMode(GL_PROJECTION); glLoadMatrixf(currentProjMatrix().constData());
    glMatrixMode(GL_MODELVIEW); glLoadMatrixf(currentViewMatrix().constData());

    glDisable(GL_TEXTURE_2D); glColor3f(0.18f, 0.32f, 0.48f);
    glBegin(GL_LINES);
    for (int g = -128; g <= 128; g += 16) { glVertex3f(g, 0, -128); glVertex3f(g, 0, 128); glVertex3f(-128, 0, g); glVertex3f(128, 0, g); }
    glEnd();

    QVector<QVector3D> pts; QVector<PiePoly> polys; buildCombinedMesh(pts, polys);
    float yawRad = qDegreesToRadians(m_yaw), pitchRad = qDegreesToRadians(m_pitch);
    QVector3D camDir(qSin(yawRad) * qCos(pitchRad), qSin(pitchRad), qCos(yawRad) * qCos(pitchRad));
    QVector3D lightDir = QVector3D(0.45f, 0.82f, 0.36f).normalized();
    QVector3D halfVec = (lightDir + camDir.normalized()).normalized();

    for (const PiePoly& poly : polys) {
        QString wantTex = m_texName;
        if (poly.blockId >= 0 && poly.blockId < m_blocks.size() && !m_blocks.at(poly.blockId).texName.isEmpty()) {
            wantTex = m_blocks.at(poly.blockId).texName;
        } else if (poly.partId >= 0 && poly.partId < m_basePartTex.size() && !m_basePartTex.at(poly.partId).isEmpty()) {
            wantTex = m_basePartTex.at(poly.partId);
        }
        QOpenGLTexture* t = getTex(wantTex);
        if (t) {
            glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.4f);
            glEnable(GL_TEXTURE_2D); t->bind(0);
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        } else {
            glDisable(GL_ALPHA_TEST); glDisable(GL_TEXTURE_2D);
        }

        float rCol = 1.0f, gCol = 1.0f, bCol = 1.0f;
        if (poly.indices.size() >= 3) {
            int i0 = poly.indices.at(0), i1 = poly.indices.at(1), i2 = poly.indices.at(2);
            if (i0 >= 0 && i0 < pts.size() && i1 >= 0 && i1 < pts.size() && i2 >= 0 && i2 < pts.size()) {
                QVector3D n = QVector3D::normal(pts.at(i0), pts.at(i1), pts.at(i2));
                float diff = qAbs(QVector3D::dotProduct(n, QVector3D(0.45f, 0.82f, 0.36f).normalized()));
                float specAngle = qAbs(QVector3D::dotProduct(n, halfVec));
                if (m_sheenMode == 0) { float s = 0.72f + 0.28f * diff; rCol = gCol = bCol = s; }
                else if (m_sheenMode == 1) { float s = qMin(1.35f, 0.68f + 0.32f * diff + qPow(specAngle, 14.0f) * 0.42f); rCol = s * 0.97f; gCol = s; bCol = s * 1.04f; }
                else if (m_sheenMode == 2) { float s = qMin(1.65f, 0.62f + 0.36f * diff + qPow(specAngle, 28.0f) * 0.75f); rCol = s * 0.96f; gCol = s * 1.01f; bCol = s * 1.08f; }
                else { float s = qMin(1.50f, 0.65f + 0.34f * diff + qPow(specAngle, 18.0f) * 0.55f); rCol = s * 1.04f; gCol = s; bCol = s * 0.94f; }
            }
        }
        if (!t) { rCol *= 0.45f; gCol *= 0.72f; bCol *= 0.95f; }
        glColor3f(rCol, gCol, bCol);

        glBegin(GL_TRIANGLE_FAN);
        for (int i = 0; i < poly.indices.size(); ++i) {
            int idx = poly.indices.at(i); if (idx < 0 || idx >= pts.size()) continue;
            if (i < poly.uvs.size()) glTexCoord2f(poly.uvs.at(i).x(), poly.uvs.at(i).y());
            glVertex3f(pts.at(idx).x(), pts.at(idx).y(), pts.at(idx).z());
        }
        glEnd();
    }

    glDisable(GL_TEXTURE_2D);
    if (m_selBlock >= 0 && m_selBlock < blockCount()) {
        glColor3f(m_carrying ? 1.0f : 0.15f, 0.95f, m_carrying ? 0.25f : 1.0f);
        glLineWidth(2.4f);
        for (const PiePoly& poly : polys) {
            int idMatch = m_blocks.isEmpty() ? poly.partId : poly.blockId;
            if (idMatch != m_selBlock) continue;
            glBegin(GL_LINE_LOOP);
            for (int idx : poly.indices) if (idx >= 0 && idx < pts.size()) glVertex3f(pts.at(idx).x(), pts.at(idx).y(), pts.at(idx).z());
            glEnd();
        }
        glLineWidth(1.0f);
    }

    if (m_propType >= 0) {
        auto drawBox = [](float x0, float y0, float z0, float x1, float y1, float z1) {
            glBegin(GL_QUADS);
            glVertex3f(x0,y1,z0); glVertex3f(x1,y1,z0); glVertex3f(x1,y1,z1); glVertex3f(x0,y1,z1);
            glVertex3f(x0,y0,z1); glVertex3f(x1,y0,z1); glVertex3f(x1,y0,z0); glVertex3f(x0,y0,z0);
            glVertex3f(x0,y0,z1); glVertex3f(x0,y1,z1); glVertex3f(x1,y1,z1); glVertex3f(x1,y0,z1);
            glVertex3f(x1,y0,z0); glVertex3f(x1,y1,z0); glVertex3f(x0,y1,z0); glVertex3f(x0,y0,z0);
            glVertex3f(x0,y0,z0); glVertex3f(x0,y1,z0); glVertex3f(x0,y1,z1); glVertex3f(x0,y0,z1);
            glVertex3f(x1,y0,z1); glVertex3f(x1,y1,z1); glVertex3f(x1,y1,z0); glVertex3f(x1,y0,z0);
            glEnd();
            glColor3f(0.10f, 0.14f, 0.20f);
            glBegin(GL_LINE_LOOP); glVertex3f(x0,y1,z0); glVertex3f(x1,y1,z0); glVertex3f(x1,y1,z1); glVertex3f(x0,y1,z1); glEnd();
            glBegin(GL_LINE_LOOP); glVertex3f(x0,y0,z0); glVertex3f(x1,y0,z0); glVertex3f(x1,y0,z1); glVertex3f(x0,y0,z1); glEnd();
        };

        auto drawSingleProp = [&](float px, float py, float pz, float sideSign) {
            if (!m_propPts.isEmpty() && !m_propPolys.isEmpty()) {
                glPushMatrix();
                glTranslatef(px, py, pz);
                                float mSign = (px >= 0.0f) ? 1.0f : -1.0f;
                if (m_propType == 4) glRotatef(180.0f, 0.0f, 1.0f, 0.0f);
                glScalef(m_propScaleVec.x() * mSign, m_propScaleVec.y(), m_propScaleVec.z());
                QOpenGLTexture* pt = nullptr;
if (!m_propTexName.isEmpty()) {
    if (!m_blockTextures.contains(m_propTexName)) {
        QString tp = resolveAssetPath(m_propTexName, {"data/mp/texpages", "data/base/texpages"});
        if (!tp.isEmpty()) {
            QImage im(tp);
            if (!im.isNull()) {
                auto* nt = new QOpenGLTexture(im);
                nt->setMinificationFilter(QOpenGLTexture::Nearest);
                nt->setMagnificationFilter(QOpenGLTexture::Nearest);
                m_blockTextures.insert(m_propTexName, nt);
            }
        }
    }
    pt = m_blockTextures.value(m_propTexName, nullptr);
}
                if (pt) { glEnable(GL_TEXTURE_2D); pt->bind(0); glColor3f(1.0f, 1.0f, 1.0f); }
                else { glDisable(GL_TEXTURE_2D); glColor3f(0.45f, 0.52f, 0.60f); }
                for (const PiePoly& poly : m_propPolys) {
                    if (poly.indices.size() >= 3) {
                        int i0 = poly.indices.at(0), i1 = poly.indices.at(1), i2 = poly.indices.at(2);
                        if (i0 < m_propPts.size() && i1 < m_propPts.size() && i2 < m_propPts.size()) {
                            QVector3D n = QVector3D::normal(m_propPts.at(i0), m_propPts.at(i1), m_propPts.at(i2));
                            float shade = 0.85f + 0.30f * qAbs(QVector3D::dotProduct(n, QVector3D(0.45f, 0.82f, 0.36f).normalized()));
                            glColor3f(shade, shade, shade * 1.04f);
                        }
                    }
                    glBegin(GL_TRIANGLE_FAN);
                    for (int i = 0; i < poly.indices.size(); ++i) {
                        int idx = poly.indices.at(i);
                        if (idx < 0 || idx >= m_propPts.size()) continue;
                        if (i < poly.uvs.size()) glTexCoord2f(poly.uvs.at(i).x(), poly.uvs.at(i).y());
                        glVertex3f(m_propPts.at(idx).x(), m_propPts.at(idx).y(), m_propPts.at(idx).z());
                    }
                    glEnd();
                }
                glDisable(GL_TEXTURE_2D);
                glPopMatrix();
                return;
            }
            glPushMatrix();
            glTranslatef(px, py, pz);
            glScalef(m_propScale, m_propScale, m_propScale);
            glDisable(GL_TEXTURE_2D);

            if (m_propType == 0) { // Wheels
                for (float wz : {-24.0f, 0.0f, 24.0f}) {
                    glColor3f(0.22f, 0.24f, 0.28f);
                    drawBox(-6.0f, 0.0f, wz - 9.0f, 6.0f, 18.0f, wz + 9.0f);
                    glColor3f(0.62f, 0.68f, 0.74f);
                    drawBox(-6.8f, 5.0f, wz - 4.0f, 6.8f, 13.0f, wz + 4.0f);
                }
            } else if (m_propType == 1) { // Half-Tracks
                glColor3f(0.22f, 0.24f, 0.28f);
                drawBox(-6.0f, 0.0f, 22.0f, 6.0f, 17.0f, 38.0f);
                glColor3f(0.36f, 0.40f, 0.46f);
                drawBox(-7.5f, 0.0f, -36.0f, 7.5f, 16.0f, 14.0f);
                glColor3f(0.58f, 0.64f, 0.70f);
                drawBox(-8.2f, 11.0f, -34.0f, 8.2f, 16.5f, 12.0f);
            } else if (m_propType == 2 || m_propType == 3) { // Heavy Tracks / Super-Heavy Twin Tracks
                float tw = (m_propType == 3) ? 12.0f : 8.5f;
                float td = (m_propType == 3) ? 44.0f : 38.0f;
                glColor3f(0.30f, 0.34f, 0.40f);
                drawBox(-tw, 0.0f, -td, tw, 17.0f, td);
                glColor3f(0.55f, 0.62f, 0.68f);
                drawBox(-tw - 0.8f, 11.0f, -td + 3.0f, tw + 0.8f, 17.5f, td - 3.0f);
                for (float rz = -td + 8.0f; rz <= td - 8.0f; rz += 14.0f) {
                    glColor3f(0.18f, 0.20f, 0.24f);
                    drawBox(-tw - 0.5f, 2.0f, rz - 4.0f, tw + 0.5f, 9.0f, rz + 4.0f);
                }
            } else if (m_propType == 4) { // Hovercraft Skirt
                glColor3f(0.24f, 0.28f, 0.34f);
                drawBox(-13.0f, 0.0f, -40.0f, 13.0f, 9.0f, 40.0f);
                glColor3f(0.48f, 0.58f, 0.68f);
                drawBox(-10.0f, 9.0f, -34.0f, 10.0f, 14.0f, 34.0f);
            } else if (m_propType == 5 || m_propType == 6) { // Mech Legs / Arachnid Pods
                QVector<float> zList = (m_propType == 6) ? QVector<float>{-16.0f, 16.0f} : QVector<float>{0.0f};
                for (float lz : zList) {
                    glColor3f(0.50f, 0.56f, 0.64f);
                    drawBox(-6.0f, 12.0f, lz - 6.0f, 6.0f, 24.0f, lz + 6.0f);
                    glColor3f(0.34f, 0.38f, 0.44f);
                    drawBox(-5.0f, 3.0f, lz - 5.0f, 5.0f, 12.0f, lz + 5.0f);
                    glColor3f(0.24f, 0.28f, 0.32f);
                    drawBox(-8.0f, 0.0f, lz - 11.0f, 8.0f, 3.5f, lz + 13.0f);
                }
            } else { // VTOL Twin Jet Pods
                glColor3f(0.48f, 0.56f, 0.66f);
                drawBox(-8.0f, 6.0f, -24.0f, 8.0f, 18.0f, 22.0f);
                glColor3f(0.20f, 0.78f, 0.98f);
                drawBox(-6.0f, 8.0f, -27.0f, 6.0f, 16.0f, -24.0f);
            }

            if (m_carryingProp) {
                glColor3f(0.15f, 1.0f, 0.55f);
                glLineWidth(2.2f);
                glBegin(GL_LINES);
                glVertex3f(0, 10.0f, 0); glVertex3f(-sideSign * 18.0f, 10.0f, 0);
                glEnd();
                glLineWidth(1.0f);
            }
            glPopMatrix();
        };

        float sign = (m_propPos.x() >= 0.0f) ? 1.0f : -1.0f;
        drawSingleProp(m_propPos.x(), m_propPos.y(), m_propPos.z(), sign);
        if (m_propMirror && qAbs(m_propPos.x()) > 1.0f) {
            drawSingleProp(-m_propPos.x(), m_propPos.y(), m_propPos.z(), -sign);
        }
    }
    QPainter p(this); p.setPen(QColor(150, 215, 255));
    QString selInfo = m_carryingProp
        ? QString("CARRYING PROPULSION (Scale: %1x | Ctrl+Wheel: Resize)").arg(m_propScale, 0, 'f', 2)
        : ((m_selBlock >= 0 && m_selBlock < blockCount())
            ? QString("SELECTED PART #%1 (%2)").arg(m_selBlock + 1).arg(textureName())
            : "ALL PARTS (Click a part to paint individually)");
    p.drawText(10, 20, m_loadedName.isEmpty() ? "Select an item or create a 3D model" : QString("Model: %1 | Parts: %2 | %3")
               .arg(m_loadedName).arg(blockCount()).arg(selInfo));
    p.drawText(10, height() - 10, "LMB: Select/Drop | Double-LMB: Re-Grab | Ctrl+Wheel or +/-: Scale Propulsion | Wheel: Height | RMB Drag: Orbit");
}
void PieViewerWidget::resolveRotatedPlacement(int blockIdx) {
    if (blockIdx < 0 || blockIdx >= m_blocks.size()) return;
    PieBlock& b = m_blocks[blockIdx];
    float hw = b.size.x() * 0.5f, h = b.size.y(), hd = b.size.z() * 0.5f;

    // Compute world-space rotated AABB of the 8 local corners around block center
    QMatrix4x4 rotMat;
    rotMat.rotate(b.rot.y(), 0.0f, 1.0f, 0.0f);
    rotMat.rotate(b.rot.x(), 1.0f, 0.0f, 0.0f);
    rotMat.rotate(b.rot.z(), 0.0f, 0.0f, 1.0f);

    QVector3D localCorners[8] = {
        {-hw, -h*0.5f, -hd}, {hw, -h*0.5f, -hd}, {hw, -h*0.5f, hd}, {-hw, -h*0.5f, hd},
        {-hw,  h*0.5f, -hd}, {hw,  h*0.5f, -hd}, {hw,  h*0.5f, hd}, {-hw,  h*0.5f, hd}
    };
    QVector3D rMin(1e9f, 1e9f, 1e9f), rMax(-1e9f, -1e9f, -1e9f);
    for (const QVector3D& lc : localCorners) {
        QVector3D rc = rotMat.map(lc);
        rMin.setX(qMin(rMin.x(), rc.x())); rMin.setY(qMin(rMin.y(), rc.y())); rMin.setZ(qMin(rMin.z(), rc.z()));
        rMax.setX(qMax(rMax.x(), rc.x())); rMax.setY(qMax(rMax.y(), rc.y())); rMax.setZ(qMax(rMax.z(), rc.z()));
    }
    QVector3D rotSize = rMax - rMin;
    // Center offset from b.pos (since b.pos is bottom-center before rotation, pivot is b.pos.y + h*0.5)
    float pivotY = b.pos.y() + h * 0.5f;
    float lowestY = pivotY + rMin.y();
    if (lowestY < 0.0f) {
        b.pos.setY(b.pos.y() - lowestY);
        pivotY = b.pos.y() + h * 0.5f;
    }

    // Check overlap against base mesh & other blocks using rotated AABB, popping onto top surface or side
    QVector3D effPos(b.pos.x(), pivotY + rMin.y(), b.pos.z());
    if (overlapsOtherBlocks(blockIdx, effPos, rotSize)) {
        // Try popping upward onto the top surface first
        for (float stepY = 2.0f; stepY <= 160.0f; stepY += 2.0f) {
            QVector3D candEff(effPos.x(), effPos.y() + stepY, effPos.z());
            if (!overlapsOtherBlocks(blockIdx, candEff, rotSize)) {
                b.pos.setY(b.pos.y() + stepY);
                m_carryY = b.pos.y();
                return;
            }
        }
        // Fallback: try popping outward to nearest side
        const QVector3D dirs[4] = {{1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1}};
        for (float dist = 4.0f; dist <= 160.0f; dist += 4.0f) {
            for (const QVector3D& d : dirs) {
                QVector3D candEff(effPos.x() + d.x() * dist, effPos.y(), effPos.z() + d.z() * dist);
                if (!overlapsOtherBlocks(blockIdx, candEff, rotSize)) {
                    b.pos.setX(b.pos.x() + d.x() * dist);
                    b.pos.setZ(b.pos.z() + d.z() * dist);
                    return;
                }
            }
        }
    }
}

void PieViewerWidget::drawRotationGizmo(const PieBlock& b) {
    QVector3D c = b.pos + QVector3D(0, b.size.y() * 0.5f, 0);
    float r = qMax(36.0f, qMax(b.size.x(), qMax(b.size.y(), b.size.z())) * 0.72f);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_TEXTURE_2D);

    auto drawAxisRing = [&](int axis, float cr, float cg, float cb) {
        glLineWidth(m_rotAxis == axis ? 4.0f : 2.2f);
        glColor3f(m_rotAxis == axis ? 1.0f : cr, m_rotAxis == axis ? 1.0f : cg, m_rotAxis == axis ? 0.3f : cb);
        glBegin(GL_LINE_LOOP);
        for (int i = 0; i < 36; ++i) {
            float a = qDegreesToRadians(float(i * 10));
            if (axis == 0) glVertex3f(c.x(), c.y() + r * qCos(a), c.z() + r * qSin(a));
            else if (axis == 1) glVertex3f(c.x() + r * qCos(a), c.y(), c.z() + r * qSin(a));
            else glVertex3f(c.x() + r * qCos(a), c.y() + r * qSin(a), c.z());
        }
        glEnd();

        float aw = 7.0f;
        glBegin(GL_TRIANGLES);
        if (axis == 0) {
            glVertex3f(c.x(), c.y() + r + aw, c.z()); glVertex3f(c.x() - aw*0.6f, c.y() + r - aw, c.z() - aw*0.6f); glVertex3f(c.x() + aw*0.6f, c.y() + r - aw, c.z() + aw*0.6f);
            glVertex3f(c.x(), c.y() - r - aw, c.z()); glVertex3f(c.x() - aw*0.6f, c.y() - r + aw, c.z() + aw*0.6f); glVertex3f(c.x() + aw*0.6f, c.y() - r + aw, c.z() - aw*0.6f);
        } else if (axis == 1) {
            glVertex3f(c.x() + r + aw, c.y(), c.z()); glVertex3f(c.x() + r - aw, c.y(), c.z() - aw*0.7f); glVertex3f(c.x() + r - aw, c.y(), c.z() + aw*0.7f);
            glVertex3f(c.x() - r - aw, c.y(), c.z()); glVertex3f(c.x() - r + aw, c.y(), c.z() + aw*0.7f); glVertex3f(c.x() - r + aw, c.y(), c.z() - aw*0.7f);
        } else {
            glVertex3f(c.x(), c.y() + r + aw, c.z()); glVertex3f(c.x() - aw*0.7f, c.y() + r - aw, c.z()); glVertex3f(c.x() + aw*0.7f, c.y() + r - aw, c.z());
            glVertex3f(c.x(), c.y() - r - aw, c.z()); glVertex3f(c.x() + aw*0.7f, c.y() - r + aw, c.z()); glVertex3f(c.x() - aw*0.7f, c.y() - r + aw, c.z());
        }
        glEnd();
    };

    drawAxisRing(1, 0.20f, 0.95f, 0.35f);
    drawAxisRing(0, 0.95f, 0.25f, 0.25f);
    drawAxisRing(2, 0.25f, 0.65f, 1.00f);

    glLineWidth(1.0f);
    glEnable(GL_DEPTH_TEST);
}

int PieViewerWidget::pickRotationAxis(const QPoint& screenPos, const PieBlock& b) const {
    QVector3D c = b.pos + QVector3D(0, b.size.y() * 0.5f, 0);
    float r = qMax(36.0f, qMax(b.size.x(), qMax(b.size.y(), b.size.z())) * 0.72f);
    float bestDist = 26.0f;
    int bestAxis = -1;
    for (int axis = 0; axis < 3; ++axis) {
        for (int i = 0; i < 36; ++i) {
            float a = qDegreesToRadians(float(i * 10));
            QVector3D pt = (axis == 0) ? QVector3D(c.x(), c.y() + r * qCos(a), c.z() + r * qSin(a))
                         : (axis == 1) ? QVector3D(c.x() + r * qCos(a), c.y(), c.z() + r * qSin(a))
                                       : QVector3D(c.x() + r * qCos(a), c.y() + r * qSin(a), c.z());
            float d = QLineF(screenPos, projectToScreen(pt)).length();
            if (d < bestDist) { bestDist = d; bestAxis = axis; }
        }
    }
    return bestAxis;
}

void PieViewerWidget::keyPressEvent(QKeyEvent* e) {
    if (m_carryingProp && m_propType >= 0) {
        if (e->key() == Qt::Key_Plus || e->key() == Qt::Key_Equal || e->key() == Qt::Key_BracketRight) {
            m_propScale = qBound(0.45f, m_propScale + 0.05f, 2.50f); update(); return;
        }
        if (e->key() == Qt::Key_Minus || e->key() == Qt::Key_BracketLeft) {
            float prevS = m_propScale; m_propScale = qBound(0.45f, m_propScale - 0.05f, 2.50f); m_propScaleVec *= (m_propScale / prevS); update(); return;
        }
    }
    if (e->key() == Qt::Key_R && !e->isAutoRepeat()) { if (m_selBlock < 0 && !m_blocks.isEmpty()) m_selBlock = m_blocks.size() - 1; m_rHeld = true; update(); }
    else if (e->key() == Qt::Key_Delete) { deleteSelectedBlock(); }
}

void PieViewerWidget::keyReleaseEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_R && !e->isAutoRepeat()) {
        m_rHeld = false; m_rotAxis = -1;
        if (m_dragMode == 4) m_dragMode = 0;
        update();
    }
}
void PieViewerWidget::mousePressEvent(QMouseEvent* e) {
    setFocus();
    m_lastPos = e->pos();
    if (e->button() == Qt::RightButton) { m_rmbPressPos = e->pos(); m_dragMode = 3; return; }
    if (e->button() != Qt::LeftButton) return;

    if (m_rHeld && m_selBlock >= 0 && m_selBlock < m_blocks.size()) {
        int axis = pickRotationAxis(e->pos(), m_blocks.at(m_selBlock));
        if (axis < 0) axis = 1;
        m_rotAxis = axis;
        m_dragMode = 4;
        float step = m_snapEnabled ? 45.0f : 15.0f;
        if (axis == 0) m_blocks[m_selBlock].rot.setX(std::fmod(m_blocks[m_selBlock].rot.x() + step, 360.0f));
        else if (axis == 1) m_blocks[m_selBlock].rot.setY(std::fmod(m_blocks[m_selBlock].rot.y() + step, 360.0f));
        else m_blocks[m_selBlock].rot.setZ(std::fmod(m_blocks[m_selBlock].rot.z() + step, 360.0f));
        resolveRotatedPlacement(m_selBlock);
        update();
        return;
    }

    if ((e->modifiers() & Qt::ControlModifier) && m_selBlock >= 0) { m_dragMode = 2; return; }

    if (m_carryingProp) {
        m_carryingProp = false;
        update();
        return;
    }
    if (m_carrying) {
        m_carrying = false;
        m_lastClickedBlock = -1;
        update();
        return;
    }

    int hitBlk = rayPickBlock(e->pos());
    bool isRapidSecondClick = m_lmbTimer.isValid() && m_lmbTimer.elapsed() <= 450;
    m_lmbTimer.restart();

    if (hitBlk >= 0) {
        m_selBlock = hitBlk;
        if (isRapidSecondClick && m_lastClickedBlock == hitBlk && !m_blocks.isEmpty()) {
            m_carrying = true;
            m_carryY = m_blocks.at(hitBlk).pos.y();
            m_grabOffset = m_blocks.at(hitBlk).pos - screenToPlaneY(e->pos(), m_carryY);
        }
        m_lastClickedBlock = hitBlk;
        emit selectionChanged();
        update();
    } else {
        if (isRapidSecondClick && m_propType >= 0) {
            QVector3D hit = screenToPlaneY(e->pos(), m_propPos.y());
            float dR = (hit - m_propPos).length();
            float dL = (hit - QVector3D(-m_propPos.x(), m_propPos.y(), m_propPos.z())).length();
            if (dR < 48.0f * m_propScale || (m_propMirror && dL < 48.0f * m_propScale)) {
                m_carryingProp = true;
                m_selBlock = -1;
                update();
                return;
            }
        }
        m_selBlock = -1; m_carrying = false;
        m_lastClickedBlock = -1;
        emit selectionChanged();
        update();
    }
}
void PieViewerWidget::mouseMoveEvent(QMouseEvent* e) {
    if (m_carryingProp && m_propType >= 0) {
        QVector3D hit = screenToPlaneY(e->pos(), m_propPos.y());
        float nx = qBound(-180.0f, snapVal(hit.x()), 180.0f);
        float nz = qBound(-180.0f, snapVal(hit.z()), 180.0f);

        // Magnetic hull-flank & hover-center snap when Snap to Grid is enabled
        if (m_snapEnabled) {
            if (m_propType == 4) {
                if (qAbs(nx) < 16.0f) nx = 0.0f;
            } else {
                float hullHalfW = 0.0f;
                for (const PieBlock& b : m_blocks) hullHalfW = qMax(hullHalfW, qAbs(b.pos.x()) + b.size.x() * 0.5f);
                for (const QVector3D& pt : m_basePoints) hullHalfW = qMax(hullHalfW, qAbs(pt.x()));
                if (hullHalfW > 4.0f) {
                    float pMinX = 1e9f, pMaxX = -1e9f;
                    for (const QVector3D& vp : m_propPts) { pMinX = qMin(pMinX, vp.x()); pMaxX = qMax(pMaxX, vp.x()); }
                    float propHalfW = (pMaxX > pMinX) ? ((pMaxX - pMinX) * m_propScaleVec.x() * 0.5f) : (8.0f * m_propScaleVec.x());
                    float sign = (nx >= 0.0f) ? 1.0f : -1.0f;
                    float flushX = sign * (hullHalfW + propHalfW - 2.0f);
                    if (qAbs(nx - flushX) < 22.0f) nx = flushX;
                }
            }
            if (qAbs(nz) < 10.0f) nz = 0.0f;
        }
        m_propPos.setX(nx);
        m_propPos.setZ(nz);
        update();
        return;
    }
    float dx = float(e->pos().x() - m_lastPos.x()), dy = float(e->pos().y() - m_lastPos.y());
    m_lastPos = e->pos();

    if (e->buttons() & Qt::RightButton) {
        m_yaw += dx * 0.6f; m_pitch = qBound(-85.0f, m_pitch + dy * 0.6f, 85.0f); update(); return;
    }

    if (m_rHeld && !(e->buttons() & Qt::LeftButton) && m_selBlock >= 0 && m_selBlock < m_blocks.size()) {
        int hov = pickRotationAxis(e->pos(), m_blocks.at(m_selBlock));
        if (hov != m_rotAxis) { m_rotAxis = hov; update(); }
        return;
    }

    if (m_dragMode == 4 && (e->buttons() & Qt::LeftButton) && m_selBlock >= 0 && m_selBlock < m_blocks.size()) {
        float deltaDeg = (dx - dy) * 0.8f;
        if (m_rotAxis == 0) m_blocks[m_selBlock].rot.setX(m_blocks[m_selBlock].rot.x() + deltaDeg);
        else if (m_rotAxis == 1) m_blocks[m_selBlock].rot.setY(m_blocks[m_selBlock].rot.y() + deltaDeg);
        else m_blocks[m_selBlock].rot.setZ(m_blocks[m_selBlock].rot.z() + deltaDeg); resolveRotatedPlacement(m_selBlock);
        update();
        return;
    }

    if (m_carrying && m_selBlock >= 0 && m_selBlock < m_blocks.size()) {
        QVector3D target = screenToPlaneY(e->pos(), m_carryY) + m_grabOffset;
        float nx = qBound(-256.0f, snapVal(target.x()), 256.0f);
        float nz = qBound(-256.0f, snapVal(target.z()), 256.0f);
        float ny = qMax(0.0f, m_carryY);
        if (m_selBlock >= 0 && m_selBlock < blockCount()) {
            QVector3D curPos = m_blocks[m_selBlock].pos, sz = m_blocks[m_selBlock].size;
            float rawX = qBound(-256.0f, target.x(), 256.0f);
            float rawZ = qBound(-256.0f, target.z(), 256.0f);
            float goalX = snapVal(rawX), goalZ = snapVal(rawZ);

            bool wasOverlapping = overlapsOtherBlocks(m_selBlock, curPos, sz);
            float stepX = (goalX >= curPos.x()) ? 0.5f : -0.5f;
            int countX = qAbs(int((goalX - curPos.x()) / 0.5f));
            for (int s = 0; s < countX; ++s) {
                QVector3D cand(curPos.x() + stepX, curPos.y(), curPos.z());
                if (wasOverlapping || !overlapsOtherBlocks(m_selBlock, cand, sz)) curPos.setX(cand.x());
                else break;
            }

            float stepZ = (goalZ >= curPos.z()) ? 0.5f : -0.5f;
            int countZ = qAbs(int((goalZ - curPos.z()) / 0.5f));
            for (int s = 0; s < countZ; ++s) {
                QVector3D cand(curPos.x(), curPos.y(), curPos.z() + stepZ);
                if (wasOverlapping || !overlapsOtherBlocks(m_selBlock, cand, sz)) curPos.setZ(cand.z());
                else break;
            }

            // Magnetic flush snap: if within 6u of a neighbor wall on X or Z, close the remaining gap
            if (m_snapEnabled) {
                for (float d = 0.5f; d <= 6.0f; d += 0.5f) {
                    if (overlapsOtherBlocks(m_selBlock, QVector3D(curPos.x() + d, curPos.y(), curPos.z()), sz)) { curPos.setX(curPos.x() + d - 0.5f); break; }
                    if (overlapsOtherBlocks(m_selBlock, QVector3D(curPos.x() - d, curPos.y(), curPos.z()), sz)) { curPos.setX(curPos.x() - d + 0.5f); break; }
                }
                for (float d = 0.5f; d <= 6.0f; d += 0.5f) {
                    if (overlapsOtherBlocks(m_selBlock, QVector3D(curPos.x(), curPos.y(), curPos.z() + d), sz)) { curPos.setZ(curPos.z() + d - 0.5f); break; }
                    if (overlapsOtherBlocks(m_selBlock, QVector3D(curPos.x(), curPos.y(), curPos.z() - d), sz)) { curPos.setZ(curPos.z() - d + 0.5f); break; }
                }
            }
            m_blocks[m_selBlock].pos = curPos;
        }
        update();
    } else if (m_dragMode == 2 && (e->buttons() & Qt::LeftButton) && m_selBlock >= 0 && m_selBlock < m_blocks.size()) {
        QVector3D s = m_blocks[m_selBlock].size;
        s.setX(qMax(6.0f, snapVal(s.x() + dx * 0.5f)));
        s.setY(qMax(6.0f, snapVal(s.y() - dy * 0.5f)));
        s.setZ(qMax(6.0f, snapVal(s.z() + dx * 0.35f)));
        if (!overlapsOtherBlocks(m_selBlock, m_blocks[m_selBlock].pos, s)) m_blocks[m_selBlock].size = s;
        update();
    }
}

void PieViewerWidget::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::RightButton && (e->pos() - m_rmbPressPos).manhattanLength() <= 4) {
        if (m_carrying) {
            m_carrying = false;
            update();
        } else {
            int hitBlk = rayPickBlock(e->pos());
            if (hitBlk >= 0 && hitBlk == m_selBlock) {
                deleteSelectedBlock();
            }
        }
        m_dragMode = 0;
        return;
    }
    if (m_dragMode == 4 && m_snapEnabled && m_selBlock >= 0 && m_selBlock < m_blocks.size()) {
        QVector3D r = m_blocks[m_selBlock].rot;
        m_blocks[m_selBlock].rot = QVector3D(qRound(r.x() / 45.0f) * 45.0f, qRound(r.y() / 45.0f) * 45.0f, qRound(r.z() / 45.0f) * 45.0f);
        resolveRotatedPlacement(m_selBlock);
        update();
    }
    m_dragMode = 0;
}

void PieViewerWidget::wheelEvent(QWheelEvent* e) {
    if (m_carryingProp && m_propType >= 0) {
        float dir = (e->angleDelta().y() > 0) ? 1.0f : -1.0f;
        if (e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) {
            float prevS = m_propScale; m_propScale = qBound(0.45f, m_propScale + dir * 0.05f, 2.50f); m_propScaleVec *= (m_propScale / prevS);
        } else {
            float step = m_snapEnabled ? 8.0f : 2.0f;
            m_propPos.setY(qMax(0.0f, snapVal(m_propPos.y() + dir * step)));
        }
        update();
        return;
    }

    if (m_carrying && m_selBlock >= 0 && m_selBlock < m_blocks.size()) {
        float step = m_snapEnabled ? 8.0f : 2.0f;
        float dir = (e->angleDelta().y() > 0) ? 1.0f : -1.0f;
        PieBlock& b = m_blocks[m_selBlock];
        float oldY = b.pos.y();
        float targetY = qMax(0.0f, m_snapEnabled ? qRound((oldY + dir * step) / 8.0f) * 8.0f : (oldY + dir * step));

        float curY = oldY;
        float inc = (targetY >= oldY) ? 1.0f : -1.0f;
        int steps = qAbs(int(targetY - oldY));
        for (int s = 0; s < steps; ++s) {
            float nextY = qMax(0.0f, curY + inc);
            float hw = b.size.x() * 0.5f, h = b.size.y(), hd = b.size.z() * 0.5f;
            QMatrix4x4 rotMat;
            rotMat.rotate(b.rot.y(), 0.0f, 1.0f, 0.0f);
            rotMat.rotate(b.rot.x(), 1.0f, 0.0f, 0.0f);
            rotMat.rotate(b.rot.z(), 0.0f, 0.0f, 1.0f);
            QVector3D corners[8] = {
                {-hw,-h*0.5f,-hd},{hw,-h*0.5f,-hd},{hw,-h*0.5f,hd},{-hw,-h*0.5f,hd},
                {-hw, h*0.5f,-hd},{hw, h*0.5f,-hd},{hw, h*0.5f,hd},{-hw, h*0.5f,hd}
            };
            QVector3D rMin(1e9f,1e9f,1e9f), rMax(-1e9f,-1e9f,-1e9f);
            for (const QVector3D& lc : corners) {
                QVector3D rc = rotMat.map(lc);
                rMin.setX(qMin(rMin.x(), rc.x())); rMin.setY(qMin(rMin.y(), rc.y())); rMin.setZ(qMin(rMin.z(), rc.z()));
                rMax.setX(qMax(rMax.x(), rc.x())); rMax.setY(qMax(rMax.y(), rc.y())); rMax.setZ(qMax(rMax.z(), rc.z()));
            }
            float pivotY = nextY + h * 0.5f;
            if (pivotY + rMin.y() < 0.0f) break;
            QVector3D effPos(b.pos.x(), pivotY + rMin.y(), b.pos.z());
            if (overlapsOtherBlocks(m_selBlock, effPos, rMax - rMin)) break;
            curY = nextY;
        }
        b.pos.setY(curY);
        m_carryY = curY;
        update();
        return;
    }
    m_zoom = qBound(25.0f, m_zoom - e->angleDelta().y() * 0.25f, 1500.0f);
    update();
}
bool PieViewerWidget::convertObjToPie(const QString& objPath, const QString& texPngPath, const QString& outPiePath, const QString& outTexPagesDir, const QString& texPageName, float scale) {
    QFile objFile(objPath); if (!objFile.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
    QVector<QVector3D> verts; QVector<QVector2D> uvs; struct FaceVert { int v; int vt; }; QVector<QVector<FaceVert>> faces;
    QTextStream in(&objFile);
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.startsWith("v ")) { QStringList t = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts); if (t.size() >= 4) verts.append(QVector3D(t.at(1).toFloat() * scale, t.at(2).toFloat() * scale, t.at(3).toFloat() * scale)); }
        else if (line.startsWith("vt ")) { QStringList t = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts); if (t.size() >= 3) uvs.append(QVector2D(t.at(1).toFloat(), 1.0f - t.at(2).toFloat())); }
        else if (line.startsWith("f ")) { QStringList t = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts); QVector<FaceVert> poly; for (int i = 1; i < t.size(); ++i) { QStringList idx = t.at(i).split('/'); int vi = idx.at(0).toInt() - 1; int vti = (idx.size() >= 2 && !idx.at(1).isEmpty()) ? (idx.at(1).toInt() - 1) : -1; if (vi >= 0 && vi < verts.size()) poly.append({vi, vti}); } if (poly.size() >= 3) faces.append(poly); }
    }
    if (verts.isEmpty() || faces.isEmpty()) return false;
    int texW = 256, texH = 256;
    if (!texPngPath.isEmpty() && QFileInfo::exists(texPngPath)) { QDir().mkpath(outTexPagesDir); QString dstTex = outTexPagesDir + "/" + texPageName; QFile::remove(dstTex); QFile::copy(texPngPath, dstTex); QImage img(dstTex); if (!img.isNull()) { texW = img.width(); texH = img.height(); } }
    QDir().mkpath(QFileInfo(outPiePath).absolutePath()); QFile out(outPiePath); if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return false;
    QTextStream ts(&out); ts << "PIE 3\nTYPE 200\nTEXTURE 0 " << texPageName << " " << texW << " " << texH << "\nLEVELS 1\nLEVEL 1\nPOINTS " << verts.size() << "\n";
    for (const QVector3D& v : verts) ts << "\t" << v.x() << " " << v.y() << " " << v.z() << "\n";
    ts << "POLYGONS " << faces.size() << "\n";
    for (const auto& f : faces) { ts << "\t200 " << f.size(); for (const auto& fv : f) ts << " " << fv.v; for (const auto& fv : f) { QVector2D uv = (fv.vt >= 0 && fv.vt < uvs.size()) ? uvs.at(fv.vt) : QVector2D(0.0f, 0.0f); ts << " " << qBound(0.0f, uv.x(), 1.0f) << " " << qBound(0.0f, uv.y(), 1.0f); } ts << "\n"; }
    ts << "CONNECTORS 1\n\t0 26 0\n"; return true;
}

bool PieViewerWidget::generatePrimitivePie(int shapeType, float w, float h, float d, const QString& texPngPath, const QString& outPiePath, const QString& outTexPagesDir, const QString& texPageName, const QRectF& uvRect) {
    QVector<QVector3D> pts; QVector<QVector<int>> polys; float hw = w * 0.5f, hd = d * 0.5f;
    if (shapeType == 1) { pts = { {-hw,0,-hd}, {hw,0,-hd}, {hw,0,hd}, {-hw,0,hd}, {-hw,h,-hd}, {hw,h,-hd} }; polys = { {0,1,2,3}, {0,4,5,1}, {4,3,2,5}, {0,3,4}, {1,5,2} }; }
    else if (shapeType == 2) { pts = { {-hw,0,-hd}, {hw,0,-hd}, {hw,0,hd}, {-hw,0,hd}, {0,h,0} }; polys = { {0,1,2,3}, {0,4,1}, {1,4,2}, {2,4,3}, {3,4,0} }; }
    else { pts = { {-hw,0,-hd}, {hw,0,-hd}, {hw,0,hd}, {-hw,0,hd}, {-hw,h,-hd}, {hw,h,-hd}, {hw,h,hd}, {-hw,h,hd} }; polys = { {0,1,2,3}, {4,7,6,5}, {0,4,5,1}, {1,5,6,2}, {2,6,7,3}, {3,7,4,0} }; }
    int texW = 256, texH = 256;
    if (!texPngPath.isEmpty() && QFileInfo::exists(texPngPath)) { QDir().mkpath(outTexPagesDir); QString dst = outTexPagesDir + "/" + texPageName; QFile::remove(dst); QFile::copy(texPngPath, dst); QImage img(dst); if (!img.isNull()) { texW = img.width(); texH = img.height(); } }
    QDir().mkpath(QFileInfo(outPiePath).absolutePath()); QFile out(outPiePath); if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return false;
    QTextStream ts(&out); ts << "PIE 3\nTYPE 200\nTEXTURE 0 " << texPageName << " " << texW << " " << texH << "\nLEVELS 1\nLEVEL 1\nPOINTS " << pts.size() << "\n";
    for (const QVector3D& v : pts) ts << "\t" << v.x() << " " << v.y() << " " << v.z() << "\n";
    ts << "POLYGONS " << polys.size() << "\n";
    for (const auto& f : polys) { ts << "\t200 " << f.size(); for (int idx : f) ts << " " << idx; if (f.size() == 4) ts << " " << uvRect.left() << " " << uvRect.top() << " " << uvRect.right() << " " << uvRect.top() << " " << uvRect.right() << " " << uvRect.bottom() << " " << uvRect.left() << " " << uvRect.bottom() << "\n"; else ts << " " << uvRect.left() << " " << uvRect.top() << " " << uvRect.right() << " " << uvRect.top() << " " << uvRect.center().x() << " " << uvRect.bottom() << "\n"; }
    ts << "CONNECTORS 1\n\t0 " << h << " 0\n"; return true;
}



































































































