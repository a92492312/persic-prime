#pragma once

#include <QWidget>
#include <QTimer>
#include <QColor>
#include <QString>

class FractalOrbWidget : public QWidget {
public:
    enum class State { Idle, Thinking, Working, Alert };

    explicit FractalOrbWidget(QWidget* parent = nullptr);
    void setState(State st, const QString& label = QString());
    QString stateLabel() const { return m_label; }
    QSize sizeHint() const override { return QSize(215, 200); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QTimer m_timer;
    double m_phase = 0.0;
    double m_speed = 0.025;
    QColor m_color{0, 245, 212};
    QColor m_targetColor{0, 245, 212};
    QString m_label = "СИНХРОНИЗАЦИЯ";
};
