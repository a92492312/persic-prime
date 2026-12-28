#pragma once

#include <QWidget>
#include <QTimer>
#include <QVector>
#include <QVector3D>
#include <QImage>
#include <QColor>
#include <QString>
#include <QMouseEvent>

struct VoxelCube {
    QString bone;
    QVector3D from;
    QVector3D to;
    QVector3D origin;
    QVector3D rotDeg;
    QPoint uvOffset;
    bool hasUv = false;
    QColor fallbackFill;
    QColor border;
};

class VoxelRayaWidget : public QWidget {
public:
    explicit VoxelRayaWidget(QWidget* parent = nullptr);

    void applyAiCommand(const QString& emotion, const QString& action);
    void setSystemState(const QString& stateTag);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;

private:
    void loadFromBbmodel();
    void buildFallbackGeometry();
    QVector3D rotatePoint(QVector3D p, QVector3D deg, QVector3D pivot) const;
    QPointF project(QVector3D p, double& outZ) const;
    void drawTexturedQuad(QPainter& p, const QPolygonF& quad, const QImage& tex, const QRectF& uvRect, const QColor& fallback, const QColor& border) const;

    QVector<VoxelCube> m_cubes;
    QImage m_texNormal;
    QImage m_texBlood;
    QTimer m_timer;
    double m_time = 0.0;
    double m_yaw = -0.35;
    double m_pitch = 0.15;
    QPoint m_lastMouse;

    QString m_emotion = "neutral";
    QString m_action = "idle";
    double m_actionTimer = 0.0;
    QColor m_screenColor{28, 195, 205};
};
