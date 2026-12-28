#include "gui/voxelraya.h"
#include <QPainter>
#include <QPolygonF>
#include <QTransform>
#include <QFile>
#include <QDir>
#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <algorithm>
#include <cmath>

VoxelRayaWidget::VoxelRayaWidget(QWidget* parent)
    : QWidget(parent)
{
    setMinimumSize(215, 215);
    setMaximumHeight(240);
    setCursor(Qt::OpenHandCursor);
    setToolTip("3D-модель Райи Абер (ЛКМ — вращать)");

    loadFromBbmodel();

    connect(&m_timer, &QTimer::timeout, this, [this]() {
        m_time += (m_action == "fly" || m_action == "shake") ? 0.09 : 0.045;
        if (m_actionTimer > 0.0) {
            m_actionTimer -= 0.033;
            if (m_actionTimer <= 0.0 && m_action != "fly") {
                m_action = "idle";
            }
        }
        update();
    });
    m_timer.start(33);
}

void VoxelRayaWidget::applyAiCommand(const QString& emotion, const QString& action) {
    QString emo = emotion.trimmed().toLower();
    if (!emo.isEmpty()) {
        m_emotion = emo;
        if (emo == "love") m_screenColor = QColor(255, 77, 141);
        else if (emo == "alert" || emo == "angry") m_screenColor = QColor(255, 42, 95);
        else if (emo == "smug" || emo == "happy") m_screenColor = QColor(255, 183, 3);
        else if (emo == "sad") m_screenColor = QColor(100, 149, 237);
        else m_screenColor = QColor(28, 195, 205);
    }
    QString act = action.trimmed().toLower();
    if (!act.isEmpty()) {
        m_action = act;
        m_actionTimer = 4.5;
    }
    update();
}

void VoxelRayaWidget::setSystemState(const QString& stateTag) {
    if (stateTag == "thinking") {
        m_action = "talk";
        m_actionTimer = 30.0;
        m_screenColor = QColor(155, 93, 229);
    } else if (stateTag == "working") {
        m_action = "fly";
        m_actionTimer = 30.0;
        m_screenColor = QColor(255, 158, 59);
    } else if (stateTag == "alert") {
        m_emotion = "alert";
        m_action = "shake";
        m_actionTimer = 5.0;
        m_screenColor = QColor(255, 42, 95);
    } else if (m_actionTimer <= 0.0) {
        m_action = "idle";
    }
}

void VoxelRayaWidget::mousePressEvent(QMouseEvent* event) {
    m_lastMouse = event->pos();
}

void VoxelRayaWidget::mouseMoveEvent(QMouseEvent* event) {
    if (event->buttons() & Qt::LeftButton) {
        QPoint d = event->pos() - m_lastMouse;
        m_yaw += d.x() * 0.012;
        m_pitch = qBound(-0.85, m_pitch + d.y() * 0.012, 0.85);
        m_lastMouse = event->pos();
        update();
    }
}

void VoxelRayaWidget::loadFromBbmodel() {
    QString home = QDir::homePath();
    QStringList paths = {
        home + "/Рабочий стол/rayaprime_animated.bbmodel",
        home + "/Desktop/rayaprime_animated.bbmodel",
        home + "/Рабочий стол/rayaprime_perfect.bbmodel",
        home + "/Desktop/rayaprime_perfect.bbmodel",
        home + "/Рабочий стол/rayaprime.bbmodel",
        home + "/Desktop/rayaprime.bbmodel",
        home + "/Загрузки/rayaprime.bbmodel",
        home + "/Downloads/rayaprime.bbmodel"
    };

    QString found;
    for (const QString& p : paths) {
        if (QFile::exists(p)) { found = p; break; }
    }

    QFile f(found);
    if (found.isEmpty() || !f.open(QIODevice::ReadOnly)) {
        buildFallbackGeometry();
        return;
    }

    QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();

    // Извлекаем встроенные PNG-текстуры из .bbmodel
    QJsonArray texArr = root["textures"].toArray();
    for (int i = 0; i < texArr.size(); ++i) {
        QJsonObject to = texArr[i].toObject();
        QString src = to["source"].toString();
        int comma = src.indexOf(',');
        if (comma != -1) {
            QImage img;
            img.loadFromData(QByteArray::fromBase64(src.mid(comma + 1).toLatin1()), "PNG");
            if (!img.isNull()) {
                if (i == 0) m_texNormal = img;
                else if (to["name"].toString().contains("blood", Qt::CaseInsensitive)) m_texBlood = img;
            }
        }
    }

    QJsonArray els = root["elements"].toArray();
    for (const auto& val : els) {
        QJsonObject o = val.toObject();
        QString name = o["name"].toString();
        if (name.startsWith("eyes")) continue;

        QJsonArray fr = o["from"].toArray();
        QJsonArray to = o["to"].toArray();
        QJsonArray orArr = o["origin"].toArray();
        QJsonArray rotArr = o["rotation"].toArray();
        QJsonArray uvArr = o["uv_offset"].toArray();
        if (fr.size() < 3 || to.size() < 3) continue;

        VoxelCube c;
        c.bone = name;
        c.from = QVector3D(fr[0].toDouble(), fr[1].toDouble() - 15.0, fr[2].toDouble());
        c.to   = QVector3D(to[0].toDouble(), to[1].toDouble() - 15.0, to[2].toDouble());
        if (orArr.size() >= 3) c.origin = QVector3D(orArr[0].toDouble(), orArr[1].toDouble() - 15.0, orArr[2].toDouble());
        if (rotArr.size() >= 3) c.rotDeg = QVector3D(rotArr[0].toDouble(), rotArr[1].toDouble(), rotArr[2].toDouble());

        if (name == "ear1") { c.uvOffset = QPoint(47, 23); c.hasUv = true; } else if (uvArr.size() >= 2) {
            c.uvOffset = QPoint(uvArr[0].toInt(), uvArr[1].toInt());
            c.hasUv = true;
        } else if (name == "body" && qFuzzyCompare(c.from.x(), -5.0f)) {
            c.uvOffset = QPoint(0, 0);
            c.hasUv = true;
        }

        if (name.startsWith("ear")) {
            c.fallbackFill = QColor(210, 225, 240);
            c.border = QColor(90, 145, 195);
        } else if (name.startsWith("engine")) {
            c.fallbackFill = QColor(45, 95, 145);
            c.border = QColor(0, 200, 245);
        } else {
            c.fallbackFill = QColor(220, 232, 245);
            c.border = QColor(100, 150, 195);
        }
        m_cubes.append(c);
    }

    if (m_cubes.isEmpty()) buildFallbackGeometry();
}

void VoxelRayaWidget::buildFallbackGeometry() {
    m_cubes.append({"body", {-5, -5, -5}, {5, 5, 5}, {0, 0, 0}, {0, 0, 0}, {0, 0}, false, QColor(220, 232, 245), QColor(100, 150, 195)});
    m_cubes.append({"ear1", {2.3, 5, -0.5}, {6.3, 11, 1.5}, {4, 5, 0.5}, {6, -28, -6}, {0, 0}, false, QColor(210, 225, 240), QColor(90, 145, 195)});
    m_cubes.append({"ear2", {-5.8, 5, -0.5}, {-1.8, 11, 1.5}, {-4, 5, 0.5}, {6, 28, 6}, {0, 0}, false, QColor(210, 225, 240), QColor(90, 145, 195)});
    m_cubes.append({"engine1", {-7, 1, -4}, {-4, 4, 4}, {-5, 2, 0}, {-8, -12, 0}, {0, 0}, false, QColor(45, 95, 145), QColor(0, 200, 245)});
    m_cubes.append({"engine2", {4, 1, -4}, {7, 4, 4}, {5, 2, 0}, {-8, 12, 0}, {0, 0}, false, QColor(45, 95, 145), QColor(0, 200, 245)});
}

QVector3D VoxelRayaWidget::rotatePoint(QVector3D p, QVector3D deg, QVector3D pivot) const {
    p -= pivot;
    const double rad = M_PI / 180.0;
    double rx = deg.x() * rad, ry = deg.y() * rad, rz = deg.z() * rad;
    if (std::abs(rx) > 1e-4) {
        double y1 = p.y() * std::cos(rx) - p.z() * std::sin(rx);
        double z1 = p.y() * std::sin(rx) + p.z() * std::cos(rx);
        p.setY(y1); p.setZ(z1);
    }
    if (std::abs(ry) > 1e-4) {
        double x1 = p.x() * std::cos(ry) + p.z() * std::sin(ry);
        double z1 = -p.x() * std::sin(ry) + p.z() * std::cos(ry);
        p.setX(x1); p.setZ(z1);
    }
    if (std::abs(rz) > 1e-4) {
        double x1 = p.x() * std::cos(rz) - p.y() * std::sin(rz);
        double y1 = p.x() * std::sin(rz) + p.y() * std::cos(rz);
        p.setX(x1); p.setY(y1);
    }
    return p + pivot;
}

QPointF VoxelRayaWidget::project(QVector3D p, double& outZ) const {
    double x1 = p.x() * std::cos(m_yaw) - p.z() * std::sin(m_yaw);
    double z1 = p.x() * std::sin(m_yaw) + p.z() * std::cos(m_yaw);
    double y2 = p.y() * std::cos(m_pitch) - z1 * std::sin(m_pitch);
    double z2 = p.y() * std::sin(m_pitch) + z1 * std::cos(m_pitch);

    double fov = 42.0;
    double scale = (fov / (fov + z2)) * (qMin(width(), height()) / 15.5);
    outZ = z2;
    return QPointF(width() * 0.5 + x1 * scale, height() * 0.58 - y2 * scale);
}

void VoxelRayaWidget::drawTexturedQuad(QPainter& p, const QPolygonF& quad, const QImage& tex,
                                       const QRectF& uvRect, const QColor& fallback, const QColor& border) const {
    if (!tex.isNull() && uvRect.width() > 0.5 && uvRect.height() > 0.5) {
        QPolygonF srcPoly;
        srcPoly << uvRect.topLeft() << uvRect.topRight() << uvRect.bottomRight() << uvRect.bottomLeft();
        QTransform tf;
        if (QTransform::quadToQuad(srcPoly, quad, tf)) {
            p.save();
            p.setRenderHint(QPainter::SmoothPixmapTransform, false);
            p.setTransform(tf, true);
            p.drawImage(QPointF(0, 0), tex);
            p.restore();
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(border.red(), border.green(), border.blue(), 90), 0.7));
            p.drawPolygon(quad);
            return;
        }
    }
    p.setBrush(fallback);
    p.setPen(QPen(border, 1.0));
    p.drawPolygon(quad);
}

void VoxelRayaWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    QVector3D pos(0.0f, float(std::sin(m_time) * 0.55), 0.0f);
    QVector3D brot(float(std::sin(m_time * 0.6) * 1.5), 0.0f, float(std::sin(m_time * 0.8) * 2.0));
    QVector3D earL(0,0,0), earR(0,0,0), wingL(0,0,0), wingR(0,0,0);

    if (m_emotion == "happy" || m_action == "jump") {
        pos = QVector3D(0.0f, float(0.75 + std::sin(m_time * 3.2) * 0.85), -2.2f);
        brot = QVector3D(-6.0f, 0.0f, float(std::sin(m_time * 2.4) * 4.0));
        earL = QVector3D(-16.0f, 0.0f, -8.0f); earR = QVector3D(-16.0f, 0.0f, 8.0f);
        float flap = float(std::sin(m_time * 5.5) * 14.0);
        wingL = QVector3D(0.0f, 0.0f, 26.0f + flap); wingR = QVector3D(0.0f, 0.0f, -26.0f - flap);
    } else if (m_emotion == "angry" || m_emotion == "alert" || m_action == "shake") {
        float lunge = float(std::max(0.0, std::sin(m_time * 4.5)) * -2.6);
        pos = QVector3D(float(std::sin(m_time * 22.0) * 0.25), 0.55f, lunge);
        brot = QVector3D(-8.0f, 0.0f, 0.0f);
        earL = QVector3D(-10.0f, 0.0f, -28.0f); earR = QVector3D(-10.0f, 0.0f, 28.0f);
        wingL = QVector3D(-18.0f, -22.0f, 24.0f); wingR = QVector3D(-18.0f, 22.0f, -24.0f);
    } else if (m_emotion == "sad" || m_action == "droop") {
        pos = QVector3D(0.0f, -1.5f, 0.8f);
        brot = QVector3D(14.0f, 26.0f, -4.0f);
        earL = QVector3D(24.0f, 0.0f, 22.0f); earR = QVector3D(24.0f, 0.0f, -22.0f);
        wingL = QVector3D(0.0f, 0.0f, -10.0f); wingR = QVector3D(0.0f, 0.0f, 10.0f);
    } else if (m_emotion == "shock" || m_emotion == "wide" || m_action == "back") {
        pos = QVector3D(0.0f, 0.85f, 2.8f);
        brot = QVector3D(-10.0f, 0.0f, 0.0f);
        earL = QVector3D(-14.0f, 0.0f, 6.0f); earR = QVector3D(-14.0f, 0.0f, -6.0f);
        wingL = QVector3D(0.0f, 0.0f, 34.0f); wingR = QVector3D(0.0f, 0.0f, -34.0f);
    } else if (m_emotion == "shy" || m_emotion == "love") {
        pos = QVector3D(0.0f, -0.35f, 2.0f);
        brot = QVector3D(8.0f, -20.0f, 5.0f);
        float shiv = float(std::sin(m_time * 24.0) * 3.0);
        earL = QVector3D(6.0f, 0.0f, -16.0f + shiv); earR = QVector3D(6.0f, 0.0f, 16.0f - shiv);
        wingL = QVector3D(12.0f, 18.0f, -6.0f); wingR = QVector3D(12.0f, -18.0f, 6.0f);
    } else if (m_emotion == "smug" || m_action == "tilt") {
        pos = QVector3D(0.0f, 0.2f, 0.0f);
        brot = QVector3D(0.0f, -8.0f, 10.0f);
        earL = QVector3D(12.0f, 0.0f, 10.0f); earR = QVector3D(-16.0f, 0.0f, 8.0f);
        wingL = QVector3D(0.0f, 0.0f, 10.0f); wingR = QVector3D(0.0f, 0.0f, -10.0f);
    }

    const QImage& activeTex = ((m_emotion == "angry" || m_emotion == "alert") && !m_texBlood.isNull()) ? m_texBlood : m_texNormal;
    struct RenderPoly { QPolygonF poly; double avgZ; QRectF uvRect; QColor fill; QColor border; };
    QVector<RenderPoly> polys;

    auto transformWorld = [&](QVector3D pt, const QString& bone) -> QVector3D {
        if (bone == "ear1") pt = rotatePoint(pt, earL, QVector3D(4.0f, 5.0f, 0.5f));
        else if (bone == "ear2") pt = rotatePoint(pt, earR, QVector3D(-4.0f, 5.0f, 0.5f));
        else if (bone == "engine1") pt = rotatePoint(pt, wingL, QVector3D(-5.0f, 2.5f, 0.0f));
        else if (bone == "engine2") pt = rotatePoint(pt, wingR, QVector3D(5.0f, 2.5f, 0.0f));
        pt = rotatePoint(pt, brot, QVector3D(0, 0, 0));
        return pt + pos;
    };
    const int faceIdx[6][4] = {{3,2,1,0},{6,7,4,5},{7,3,0,4},{2,6,5,1},{7,6,2,3},{0,1,5,4}};
    for (const VoxelCube& c : m_cubes) {
        QVector3D v[8] = {
            {c.from.x(), c.from.y(), c.from.z()}, {c.to.x(), c.from.y(), c.from.z()},
            {c.to.x(), c.to.y(), c.from.z()},   {c.from.x(), c.to.y(), c.from.z()},
            {c.from.x(), c.from.y(), c.to.z()},   {c.to.x(), c.from.y(), c.to.z()},
            {c.to.x(), c.to.y(), c.to.z()},     {c.from.x(), c.to.y(), c.to.z()}
        };
        QPointF sp[8]; double sz[8];
        for (int i = 0; i < 8; ++i) sp[i] = project(transformWorld(rotatePoint(v[i], c.rotDeg, c.origin), c.bone), sz[i]);
        double w = qMax(1.0, double(c.to.x() - c.from.x()));
        double h = qMax(1.0, double(c.to.y() - c.from.y()));
        double d = qMax(1.0, double(c.to.z() - c.from.z()));
        double u = c.uvOffset.x(), vv = c.uvOffset.y();
        QRectF uvs[6] = {
            QRectF(u + d, vv + d, w, h), QRectF(u + d + w + d, vv + d, w, h),
            QRectF(u, vv + d, d, h),     QRectF(u + d + w, vv + d, d, h),
            QRectF(u + d, vv, w, d),     QRectF(u + d + w, vv, w, d)
        };
        for (int f = 0; f < 6; ++f) {
            QPolygonF qpoly; double zsum = 0;
            for (int k = 0; k < 4; ++k) { int idx = faceIdx[f][k]; qpoly << sp[idx]; zsum += sz[idx]; }
            polys.append({qpoly, zsum * 0.25, c.hasUv ? uvs[f] : QRectF(), c.fallbackFill, c.border});
        }
    }
    std::sort(polys.begin(), polys.end(), [](const RenderPoly& a, const RenderPoly& b) { return a.avgZ > b.avgZ; });
    for (const auto& rp : polys) drawTexturedQuad(p, rp.poly, activeTex, rp.uvRect, rp.fill, rp.border);

    QVector3D nCheck = transformWorld({0, 0, -6.0}, "body") - transformWorld({0, 0, 0}, "body");
    if (nCheck.x() * (-std::sin(m_yaw)) + nCheck.z() * std::cos(m_yaw) < 0.35) {
        QVector3D scrCorners[4] = {{-4.8f,-4.8f,-5.08f},{4.8f,-4.8f,-5.08f},{4.8f,4.8f,-5.08f},{-4.8f,4.8f,-5.08f}};
        QPolygonF scrPoly; double dz;
        for (int i = 0; i < 4; ++i) scrPoly << project(transformWorld(scrCorners[i], "body"), dz);
        p.setBrush(QColor(12, 22, 38, 245)); p.setPen(QPen(m_screenColor, 1.3)); p.drawPolygon(scrPoly);

        static const char* G_NEU[10] = {"..........","..........","..##..##..","..##..##..","..........","..........","...####...","..........","..........",".........."};
        static const char* G_HAP[10] = {"..........","..#....#..",".#.#..#.#.","..........","..........",".########.",".#......#.","..######..","..........",".........."};
        static const char* G_ANG[10] = {"..........",".#......#.","..#....#..",".##....##.","..........","..######..",".#.#..#.#.","..######..","..........",".........."};
        static const char* G_SAD[10] = {"..........","..........","..#....#..",".##....##.","..........","..........","...####...","..#....#..","..........",".........."};
        static const char* G_SHO[10] = {".###..###.","#..#..#..#","#..#..#..#",".###..###.","..........","...####...","..#....#..","..#....#..","...####...",".........."};
        static const char* G_SHY[10] = {"..........","..........",".###..###.",".##...###.","..........",".##....##.","..........","...####...","..........",".........."};
        static const char* G_SMU[10] = {"..........","......###.",".###......","..##...##.","..........","..#....##.","...#####..","..........","..........",".........."};

        const char** grid = G_NEU;
        if (m_emotion == "happy") grid = G_HAP;
        else if (m_emotion == "angry" || m_emotion == "alert") grid = G_ANG;
        else if (m_emotion == "sad") grid = G_SAD;
        else if (m_emotion == "shock" || m_emotion == "wide") grid = G_SHO;
        else if (m_emotion == "shy" || m_emotion == "love") grid = G_SHY;
        else if (m_emotion == "smug") grid = G_SMU;

        bool blink = (m_emotion != "angry" && m_emotion != "shock" && m_emotion != "happy" && std::sin(m_time * 0.85) > 0.985);
        p.setPen(Qt::NoPen); p.setBrush(m_screenColor);
        for (int r = 0; r < 10; ++r) {
            if (blink && r != 4) continue;
            for (int col = 0; col < 10; ++col) if (grid[r][col] == '#') {
                float x0 = -4.5f + col * 0.9f, y0 = 4.5f - r * 0.9f;
                QPolygonF px;
                px << project(transformWorld({x0, y0, -5.12f}, "body"), dz)
                   << project(transformWorld({x0 + 0.82f, y0, -5.12f}, "body"), dz)
                   << project(transformWorld({x0 + 0.82f, y0 - 0.82f, -5.12f}, "body"), dz)
                   << project(transformWorld({x0, y0 - 0.82f, -5.12f}, "body"), dz);
                p.drawPolygon(px);
            }
        }
    }
}
