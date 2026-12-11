#include "ui/MageWalker.h"

#include "core/AppSettings.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>

#include <algorithm>
#include <array>
#include <cmath>

namespace {

constexpr int kBallSize = 24;
constexpr int kFloor = 3;
constexpr int kTickMs = 33;
constexpr int kOneShotMs = 880;
constexpr qreal kWalkSpeed = 44;
constexpr qreal kBallSpeed = 150;
constexpr qreal kTripPerSecond = 0.05;
constexpr double kMiscastChance = 0.3;

using Act = MageWalker::Act;

struct Clip {
    const char *sheet;
    bool sided;  // has a _left and a _right sheet
    bool loops;
    std::array<int, 4> ms;
};

Clip clipOf(Act act)
{
    switch (act) {
    case Act::Idle: return {"idle", false, true, {700, 350, 350, 700}};
    case Act::Walk: return {"walk", true, true, {160, 160, 160, 160}};
    case Act::Cast: return {"cast_fireball", true, false, {220, 220, 220, 220}};
    case Act::Miscast: return {"miscast_smoke", true, false, {220, 220, 220, 220}};
    case Act::Trip: return {"trip_fall", true, false, {220, 220, 220, 220}};
    case Act::Sleep: return {"sleep", false, true, {500, 500, 900, 900}};
    case Act::Eat: return {"eat_onigiri", false, true, {220, 220, 220, 220}};
    case Act::Read: return {"read_book", false, true, {220, 220, 220, 220}};
    case Act::Jump: return {"jump", false, false, {220, 220, 220, 220}};
    case Act::TeleportOut: return {"teleport_out", false, false, {220, 220, 220, 220}};
    case Act::TeleportIn: return {"teleport_in", false, false, {220, 220, 220, 220}};
    }
    return {"idle", false, true, {700, 350, 350, 700}};
}

const QPixmap &sheet(const QString &name)
{
    static QHash<QString, QPixmap> cache;
    auto it = cache.find(name);
    if (it == cache.end())
        it = cache.insert(name, QPixmap(QStringLiteral(":/sprites/%1.png").arg(name)));
    return it.value();
}

int frameAt(const Clip &clip, int t)
{
    int total = 0;
    for (int ms : clip.ms)
        total += ms;
    if (clip.loops)
        t %= total;
    else if (t >= total)
        return 3;
    for (int i = 0; i < 4; ++i) {
        if (t < clip.ms[i])
            return i;
        t -= clip.ms[i];
    }
    return 3;
}

}  // namespace

MageWalker::Slot MageWalker::slotAt(const QTime &time)
{
    const int hour = time.hour();
    if (hour >= 22 || hour < 7)
        return Slot::Sleep;
    if (hour == 7 || hour == 12 || hour == 19)
        return Slot::Meal;
    return Slot::Free;
}

MageWalker::MageWalker(QWidget *parent, quint32 seed)
    : QFrame(parent), m_rng(seed)
{
    setObjectName(QStringLiteral("mageWalker"));
    setProperty("role", "footer");
    setFixedHeight(kFooterHeight);
    setAttribute(Qt::WA_NoMousePropagation);
    m_timer.setInterval(kTickMs);
    connect(&m_timer, &QTimer::timeout, this, &MageWalker::tick);
    connect(&AppSettings::notifier(), &AppSettings::Notifier::changed, this, &MageWalker::refresh);
    m_x = m_rng.bounded(1, 200);
    begin(Act::TeleportIn);
    refresh();
}

void MageWalker::refresh()
{
    setVisible(AppSettings::footerMage());
}

qreal MageWalker::maxX() const
{
    return qMax(0, width() - kFrameSize);
}

void MageWalker::begin(Act act)
{
    m_previous = m_act;
    m_act = act;
    m_t = 0;
    m_fired = false;
    const Clip clip = clipOf(act);
    const int once = clip.ms[0] + clip.ms[1] + clip.ms[2] + clip.ms[3];
    switch (act) {
    case Act::Idle: m_len = m_rng.bounded(1800, 3500); break;
    case Act::Sleep: m_len = 1 << 30; break;  // until the morning: step() wakes her
    case Act::Read: m_len = m_rng.bounded(5000, 8000); break;
    case Act::Eat: m_len = once * m_rng.bounded(2, 4); break;
    case Act::Walk: m_len = 1 << 30; startWalk(); break;
    default: m_len = once; break;
    }
}

void MageWalker::startWalk()
{
    const qreal roomRight = maxX() - m_x;
    const qreal roomLeft = m_x;
    if (roomRight < 50)
        m_dir = -1;
    else if (roomLeft < 50)
        m_dir = 1;
    else
        m_dir = m_rng.bounded(2) ? 1 : -1;
    const qreal room = m_dir > 0 ? roomRight : roomLeft;
    m_walkLeft = qMin<qreal>(m_rng.bounded(60, 220), room);
}

void MageWalker::chooseNext()
{
    switch (slotAt(m_now())) {
    case Slot::Sleep: begin(Act::Sleep); return;
    case Slot::Meal: begin(Act::Eat); return;
    case Slot::Free: break;
    }
    struct Option {
        Act act;
        int weight;
    };
    const Option options[] = {{Act::Walk, 30}, {Act::Idle, 14},  {Act::Cast, 12}, {Act::Read, 8},
                              {Act::Jump, 8},  {Act::TeleportOut, 6}};
    int total = 0;
    for (const Option &o : options)
        if (o.act == Act::Walk || o.act != m_act)
            total += o.weight;
    int pick = m_rng.bounded(total);
    for (const Option &o : options) {
        if (o.act != Act::Walk && o.act == m_act)
            continue;
        if (pick < o.weight) {
            if (o.act == Act::Cast && m_rng.generateDouble() < kMiscastChance)
                begin(Act::Miscast);
            else
                begin(o.act);
            return;
        }
        pick -= o.weight;
    }
    begin(Act::Idle);
}

void MageWalker::step(int ms)
{
    m_t += ms;

    for (Ball &ball : m_balls) {
        ball.x += ball.dir * kBallSpeed * ms / 1000.0;
        ball.age += ms;
    }
    m_balls.erase(std::remove_if(m_balls.begin(), m_balls.end(),
                                 [this](const Ball &b) { return b.x < -kBallSize || b.x > width(); }),
                  m_balls.end());

    bool done = m_t >= m_len;
    if (m_act == Act::Sleep && slotAt(m_now()) != Slot::Sleep)
        done = true;
    switch (m_act) {
    case Act::Walk: {
        const qreal move = qMin<qreal>(m_walkLeft, kWalkSpeed * ms / 1000.0);
        m_x = qBound<qreal>(0, m_x + m_dir * move, maxX());
        m_walkLeft -= move;
        if (m_walkLeft <= 0 || m_x <= 0 || m_x >= maxX())
            done = true;
        else if (m_rng.generateDouble() < kTripPerSecond * ms / 1000.0) {
            begin(Act::Trip);
            return;
        }
        break;
    }
    case Act::Cast: {
        const Clip clip = clipOf(Act::Cast);
        if (!m_fired && m_t >= clip.ms[0] + clip.ms[1]) {
            m_fired = true;
            const qreal hand = m_dir > 0 ? m_x + kFrameSize - 10 : m_x - kBallSize + 10;
            m_balls.append({hand, qreal(kFooterHeight - kFloor - kFrameSize + 14), m_dir, 0});
        }
        break;
    }
    default: break;
    }
    if (!done)
        return;

    if (m_act == Act::TeleportOut) {
        const qreal old = m_x;
        for (int attempt = 0; attempt < 8; ++attempt) {
            m_x = m_rng.bounded(int(maxX()) + 1);
            if (std::abs(m_x - old) >= 80)
                break;
        }
        begin(Act::TeleportIn);
    } else if (m_act == Act::Trip) {
        begin(Act::Idle);
    } else {
        chooseNext();
    }
}

void MageWalker::advance(int ms)
{
    while (ms > 0) {
        const int slice = qMin(ms, kTickMs);
        step(slice);
        ms -= slice;
    }
}

void MageWalker::tick()
{
    const qint64 elapsed = m_clock.restart();
    advance(int(std::clamp<qint64>(elapsed, 1, 200)));
    update();
}

void MageWalker::paintEvent(QPaintEvent *event)
{
    QFrame::paintEvent(event);
    QPainter p(this);
    const Clip clip = clipOf(m_act);
    QString name = QString::fromLatin1(clip.sheet);
    if (clip.sided)
        name += m_dir > 0 ? QStringLiteral("_right") : QStringLiteral("_left");
    const int frame = frameAt(clip, m_t);
    const int y = height() - kFloor - kFrameSize;
    p.drawPixmap(QRect(int(m_x), y, kFrameSize, kFrameSize), sheet(name), QRect(frame * kFrameSize, 0, kFrameSize, kFrameSize));

    for (const Ball &ball : m_balls) {
        const QString ballName = ball.dir > 0 ? QStringLiteral("fireball_right") : QStringLiteral("fireball_left");
        const int ballFrame = (ball.age / 220) % 4;
        p.drawPixmap(QRect(int(ball.x), int(ball.y), kBallSize, kBallSize), sheet(ballName),
                     QRect(ballFrame * kBallSize, 0, kBallSize, kBallSize));
    }
}

void MageWalker::mousePressEvent(QMouseEvent *event)
{
    const QRect body(int(m_x), height() - kFloor - kFrameSize, kFrameSize, kFrameSize);
    const bool busy = m_act == Act::TeleportOut || m_act == Act::TeleportIn || m_act == Act::Trip || m_act == Act::Jump;
    if (event->button() == Qt::LeftButton && body.contains(event->position().toPoint()) && !busy) {
        begin(Act::Jump);
        update();
    }
}

void MageWalker::showEvent(QShowEvent *)
{
    m_clock.start();
    m_timer.start();
}

void MageWalker::hideEvent(QHideEvent *)
{
    m_timer.stop();
}

void MageWalker::resizeEvent(QResizeEvent *)
{
    m_x = qMin(m_x, maxX());
}
