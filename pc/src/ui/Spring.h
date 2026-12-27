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
// `damping` how quickly it dies out: 1 never overshoots, and above 1 it sets off as fast but takes
// longer over the last part.
struct SpringMath {
    double x = 0, target = 0, v = 0, response = 0.4, damping = 1;

    void set(double r, double d) { response = r, damping = d; }
    // By the two rates it settles at instead: how fast it gets going, and how fast the rest runs out.
    void glide(double start, double tail);
    // The quickest it may come at its target without going past it.
    double fastest() const;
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
    void setInView(bool inView);
    bool inView() const { return m_inView; }
    // With motion reduced a change is one quick fade.
    static bool reduced;
    // Called once if what moves keeps missing its frames, second after second.
    std::function<void()> struggling;

    int duration() const override { return -1; }

protected:
    void updateCurrentTime(int) override;

private:
    std::vector<Client*> m_clients;
    QElapsedTimer m_clock, m_returned;
    double m_period = 1.0 / 60;
    void judge(double dt);
    bool m_first = true, m_stepping = false, m_inView = false;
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
    Q_PROPERTY(double speed READ speed NOTIFY valueChanged)
    Q_PROPERTY(bool moving READ moving NOTIFY movingChanged)
    Q_PROPERTY(bool bounded MEMBER m_bounded NOTIFY tuned)

public:
    using QObject::QObject;
    double to() const { return m_spring.target; }
    void setTo(double v);
    double value() const { return m_spring.x; }
    double speed() const { return m_spring.v; }
    bool moving() const { return m_moving; }
    Q_INVOKABLE void snap(double v);
    Q_INVOKABLE void push(double velocity);
    // Where it goes has moved under it: on from this much further away, as fast as before.
    Q_INVOKABLE void shift(double by);
    // A wheel turned by `notches`, each worth `step`, on something that goes from 0 to `most` and
    // stops on a multiple of `grain`.
    Q_INVOKABLE void wheel(double notches, double step, double most, double grain = 0);
    // Under a finger, and let go of again: it runs on at the speed it had.
    Q_INVOKABLE void follow(double v);
    Q_INVOKABLE void release(double most, double grain = 0);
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
    void aim(double v);
    SpringMath m_spring;
    double m_tail = 0;    // above 0 while it glides
    double m_turned = 0;  // notches of late, each forgotten within a moment
    double m_against = 0; // notches the other way, while it still moves this way
    double m_hand = 0;    // how fast the finger goes
    QElapsedTimer m_wheeled, m_followed;
    double m_response = 0.4, m_damping = 1, m_near = 0.0005;
    bool m_moving = false, m_started = false, m_bounded = false;
};

// Seconds since something came into sight, for several things that follow one another by it. It can
// run slower for a while, and stops by itself at `end`.
class Clock : public QObject, public Frames::Client {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(double time READ time NOTIFY timeChanged)
    Q_PROPERTY(double rate MEMBER m_rate NOTIFY tuned)
    Q_PROPERTY(double end MEMBER m_end NOTIFY tuned)

public:
    using QObject::QObject;
    double time() const { return m_time; }
    Q_INVOKABLE void start(double from = 0);
    Q_INVOKABLE void reset();
    bool frame(double dt) override;

signals:
    void timeChanged();
    void tuned();
    void done();

private:
    double m_time = 0, m_rate = 1, m_end = 1;
    bool m_running = false;
};

} // namespace kumori
