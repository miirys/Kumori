#pragma once

#include <QAbstractAnimation>
#include <QElapsedTimer>
#include <QObject>
#include <QQmlParserStatus>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <vector>

namespace kumori {

// A damped spring, solved exactly rather than added up in small steps, so a long frame or a fast
// display changes nothing about where it goes. `response` is the time of one swing in seconds and
// `damping` how quickly it dies out: 1 never overshoots.
struct SpringMath {
    double x = 0, target = 0, v = 0, response = 0.4, damping = 1;

    void set(double r, double d) { response = r, damping = d; }
    void snap(double to) { x = target = to, v = 0; }
    void step(double dt);
    bool resting(double near = 0.0004) const { return std::abs(x - target) < near && std::abs(v) < near; }
    void settle(double near = 0.0004) { if (resting(near)) x = target, v = 0; }
    bool operator==(const SpringMath&) const = default;
};

// Steps everything that moves, once for each frame the window draws, by the time between the
// frames as the player sees them.
class Frames : public QAbstractAnimation {
public:
    class Client {
    public:
        virtual ~Client();
        // Returns whether it still moves.
        virtual bool frame(double dt) = 0;
    };
    static Frames& shared();
    void add(Client* c);
    void remove(Client* c);
    void setRefresh(double hz) { m_period = 1 / hz; }
    // With motion reduced a change is one quick fade.
    static bool reduced;
    // Called once if what moves keeps missing its frames, second after second.
    std::function<void()> struggling;

    int duration() const override { return -1; }

protected:
    void updateCurrentTime(int) override;

private:
    std::vector<Client*> m_clients;
    QElapsedTimer m_clock;
    double m_period = 1.0 / 60;
    void judge(double dt);
    bool m_first = true, m_stepping = false;
    int m_judged = 0, m_late = 0, m_strikes = 0;
};

// The same spring for the interface: set `to`, read `value`.
class Spring : public QObject, public Frames::Client, public QQmlParserStatus {
    Q_OBJECT
    Q_INTERFACES(QQmlParserStatus)
    QML_ELEMENT
    Q_PROPERTY(double to READ to WRITE setTo NOTIFY toChanged)
    Q_PROPERTY(double value READ value NOTIFY valueChanged)
    Q_PROPERTY(double response MEMBER m_response NOTIFY tuned)
    Q_PROPERTY(double damping MEMBER m_damping NOTIFY tuned)
    // How close counts as there. Smaller than anything visible; larger for values in pixels.
    Q_PROPERTY(double near MEMBER m_near NOTIFY tuned)
    Q_PROPERTY(bool moving READ moving NOTIFY movingChanged)

public:
    using QObject::QObject;
    double to() const { return m_spring.target; }
    void setTo(double v);
    double value() const { return m_spring.x; }
    bool moving() const { return m_moving; }
    Q_INVOKABLE void snap(double v);
    Q_INVOKABLE void push(double velocity);
    bool frame(double dt) override;
    void classBegin() override {}
    // From here on a new `to` is somewhere to go, also for one that was made without any.
    void componentComplete() override { m_started = true; }

signals:
    void toChanged();
    void valueChanged();
    void movingChanged();
    void tuned();

private:
    void go();
    SpringMath m_spring;
    double m_response = 0.4, m_damping = 1, m_near = 0.0005;
    bool m_moving = false, m_started = false;
};

} // namespace kumori
