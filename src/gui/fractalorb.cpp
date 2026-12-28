#include "gui/fractalorb.h"
#include <QPainter>
#include <QFont>
#include <QRadialGradient>
#include <cmath>

FractalOrbWidget::FractalOrbWidget(QWidget* parent)
    : QWidget(parent)
{
    setMinimumSize(195, 195);
    setMaximumHeight(220);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        m_phase += m_speed;
        int r = m_color.red() + (m_targetColor.red() - m_color.red()) / 6;
        int g = m_color.green() + (m_targetColor.green() - m_color.green()) / 6;
        int b = m_color.blue() + (m_targetColor.blue() - m_color.blue()) / 6;
        m_color = QColor(r, g, b);
        update();
    });
    m_timer.start(33);
}

void FractalOrbWidget::setState(State st, const QString& label) {
    switch (st) {
    case State::Idle:
        m_targetColor = QColor(0, 245, 212);
        m_speed = 0.025;
        m_label = label.isEmpty() ? "СИНХРОНИЗАЦИЯ" : label;
        break;
    case State::Thinking:
        m_targetColor = QColor(155, 93, 229);
        m_speed = 0.085;
        m_label = label.isEmpty() ? "МЫСЛЬ // ПОИСК" : label;
        break;
    case State::Working:
        m_targetColor = QColor(255, 158, 59);
        m_speed = 0.065;
        m_label = label.isEmpty() ? "ОПЕРАЦИЯ С ДАННЫМИ" : label;
        break;
    case State::Alert:
        m_targetColor = QColor(241, 91, 181);
        m_speed = 0.11;
        m_label = label.isEmpty() ? "АКТИВНЫЙ КОНТУР BASH" : label;
        break;
    }
    update();
}

void FractalOrbWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const double cx = width() / 2.0;
    const double cy = height() / 2.0;
    const double baseR = qMin(width(), height()) * 0.43;

    QRadialGradient halo(cx, cy, baseR * 1.15);
    QColor cHalo = m_color;
    cHalo.setAlpha(45);
    halo.setColorAt(0.0, cHalo);
    halo.setColorAt(1.0, Qt::transparent);
    p.setBrush(halo);
    p.setPen(Qt::NoPen);
    p.drawEllipse(QPointF(cx, cy), baseR * 1.15, baseR * 1.15);

    for (int i = 0; i < 5; ++i) {
        p.save();
        p.translate(cx, cy);
        double dir = (i % 2 == 0) ? 1.0 : -1.25;
        double deg = (m_phase * dir + i * 0.65) * (180.0 / M_PI);
        p.rotate(deg);

        QColor ringCol = m_color;
        ringCol.setAlpha(95 + i * 28);
        QPen pen(ringCol, (i == 4) ? 2.0 : 1.4);
        if (i % 2 == 1) pen.setStyle(Qt::DashLine);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        double rx = baseR * (0.52 + i * 0.11);
        double ry = baseR * (0.28 + i * 0.09);
        p.drawEllipse(QPointF(0, 0), rx, ry);

        double nodeAngle = m_phase * (1.8 + i * 0.3);
        double nx = std::cos(nodeAngle) * rx;
        double ny = std::sin(nodeAngle) * ry;
        p.setBrush(QColor(255, 255, 255, 215));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(nx, ny), 2.5, 2.5);
        p.restore();
    }

    double pulse = 1.0 + 0.08 * std::sin(m_phase * 2.5);
    double coreR = baseR * 0.34 * pulse;
    QRadialGradient coreGrad(cx, cy, coreR);
    coreGrad.setColorAt(0.0, QColor(255, 255, 255, 245));
    coreGrad.setColorAt(0.35, m_color);
    QColor edge = m_color;
    edge.setAlpha(0);
    coreGrad.setColorAt(1.0, edge);

    p.setBrush(coreGrad);
    p.setPen(Qt::NoPen);
    p.drawEllipse(QPointF(cx, cy), coreR, coreR);

    // Подпись состояния сознания внутри голограммы
    QFont f = p.font();
    f.setBold(true);
    f.setPointSize(7);
    p.setFont(f);
    QColor textCol = m_color.lighter(135);
    textCol.setAlpha(230);
    p.setPen(textCol);
    const QRectF textRect(4, height() - 24, width() - 8, 20);
    p.drawText(textRect, Qt::AlignCenter | Qt::TextWordWrap, m_label);
}
