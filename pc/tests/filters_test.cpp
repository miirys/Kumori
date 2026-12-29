// The filters over a stream: their profiles, what is kept, and profiles as text, which can come from
// anyone. What they do to a picture is in picture_test.

#include "core/Filters.h"
#include "core/Settings.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>
#include <limits>

using namespace kumori;
using namespace Qt::StringLiterals;

namespace {

constexpr char Letters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

// Written by hand, so that the text can say what Kumori would not.
QString coded(QByteArray bytes)
{
    bytes += QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).left(4);
    QString bits, out;
    for (const char c : bytes) bits += u"%1"_s.arg(int(std::uint8_t(c)), 8, 2, u'0');
    while (bits.size() % 5) bits += u'0';
    for (int i = 0; i < bits.size(); i += 5) out += QLatin1Char(Letters[bits.mid(i, 5).toInt(nullptr, 2)]);
    return u"KUMORI1-"_s + out;
}

QByteArray header(const QByteArray& name) { return char(name.size()) + name; }

double value(const Filters& f, int at, const char* slider) { return f.stack().at(at).toMap().value(u"values"_s).toMap().value(QLatin1String(slider)).toDouble(); }

} // namespace

class FiltersTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_home;

private slots:
    void initTestCase() { QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_home.path()); }
    void init()
    {
        QSettings store(QSettings::IniFormat, QSettings::UserScope, u"kumori"_s, u"kumori"_s);
        store.clear();
    }

    void kindsMakeSense()
    {
        Settings settings;
        Filters f(&settings);
        QStringList ids;
        for (const auto& k : f.kinds()) {
            const auto kind = k.toMap();
            ids << kind[u"id"_s].toString();
            QVERIFY(!kind[u"title"_s].toString().isEmpty());
            QStringList sliders;
            for (const auto& s : kind[u"sliders"_s].toList()) {
                const auto one = s.toMap();
                sliders << one[u"id"_s].toString();
                const double from = one[u"from"_s].toDouble(), to = one[u"to"_s].toDouble();
                QVERIFY(from < to && one[u"step"_s].toDouble() > 0);
                for (const auto& at : {u"rest"_s, u"start"_s}) QVERIFY(one[at].toDouble() >= from && one[at].toDouble() <= to);
            }
            QVERIFY(!sliders.isEmpty());
            QCOMPARE(sliders.removeDuplicates(), 0);
        }
        QCOMPARE(ids.removeDuplicates(), 0);
    }

    void startsEmpty()
    {
        Settings settings;
        Filters f(&settings);
        QCOMPARE(f.profiles(), QStringList({u"Profile 1"_s, u"Profile 2"_s, u"Profile 3"_s}));
        QCOMPARE(f.profile(), 0);
        QVERIFY(f.on() && f.stack().isEmpty() && f.active().empty());
    }

    void sliders()
    {
        Settings settings;
        Filters f(&settings);
        QSignalSpy changed(&f, &Filters::changed);
        f.add(u"sharpen"_s);
        f.add(u"sharpen"_s);
        f.add(u"nonsense"_s);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(f.stack().size(), 1);
        QCOMPARE(value(f, 0, "amount"), 50);
        f.set(u"sharpen"_s, u"amount"_s, 1e300);
        QCOMPARE(value(f, 0, "amount"), 100);
        f.set(u"sharpen"_s, u"amount"_s, -7);
        QCOMPARE(value(f, 0, "amount"), 0);
        f.set(u"sharpen"_s, u"amount"_s, 33.4);
        QCOMPARE(value(f, 0, "amount"), 33);
        const auto before = changed.count();
        f.set(u"sharpen"_s, u"amount"_s, std::numeric_limits<double>::quiet_NaN());
        f.set(u"sharpen"_s, u"amount"_s, 33);
        f.set(u"sharpen"_s, u"nonsense"_s, 4);
        f.set(u"color"_s, u"vibrance"_s, 4);
        QCOMPARE(changed.count(), before);
        f.reset(u"sharpen"_s);
        QCOMPARE(value(f, 0, "amount"), 50);
        QCOMPARE(f.active().size(), 1);
        f.setFilterOn(u"sharpen"_s, false);
        QVERIFY(f.active().empty());
        f.setFilterOn(u"sharpen"_s, true);
        f.setBare(true);
        QVERIFY(f.active().empty());
        f.setBare(false);
        f.setOn(false);
        QVERIFY(f.active().empty() && f.stack().size() == 1);
        f.remove(u"sharpen"_s);
        QVERIFY(f.stack().isEmpty());
    }

    void profiles()
    {
        Settings settings;
        Filters f(&settings);
        QCOMPARE(f.create(u"  Night\n\tRun \u202e"_s), 3);
        QCOMPARE(f.profiles().last(), u"Night Run"_s);
        QCOMPARE(f.create(u"night run"_s), 4);
        QCOMPARE(f.profiles().last(), u"night run 2"_s);
        f.rename(4, u"Night Run"_s);
        QCOMPARE(f.profiles().last(), u"Night Run 2"_s);
        f.rename(4, u" \n "_s);
        f.rename(9, u"Nobody"_s);
        QCOMPARE(f.profiles().last(), u"Night Run 2"_s);
        f.rename(3, u"Night Run"_s);
        QCOMPARE(f.profiles().at(3), u"Night Run"_s);
        f.erase(0);
        QCOMPARE(f.profile(), 3);
        QCOMPARE(f.create(), 4);
        QCOMPARE(f.profiles().last(), u"Profile 1"_s);
        f.pick(-1);
        f.pick(99);
        QCOMPARE(f.profile(), 4);
        f.create(QString(5000, u'x'));
        QCOMPARE(f.profiles().last().size(), 32);
        f.create(QString(5000, u'x'));
        QVERIFY(f.profiles().last().size() <= 32 && f.profiles().last().endsWith(u" 2"));
        while (f.create() >= 0) QVERIFY(f.profiles().size() < 100);
        const auto most = f.profiles().size();
        QVERIFY(f.fromCode(f.code(0)).isEmpty());
        QCOMPARE(f.profiles().size(), most);
        for (int i = 0; i < 100; ++i) f.erase(0);
        QCOMPARE(f.profiles().size(), 1);
        QCOMPARE(f.profile(), 0);
    }

    void kept()
    {
        {
            Settings settings;
            Filters f(&settings);
            f.pick(1);
            f.add(u"details"_s);
            f.add(u"color"_s);
            f.setFilterOn(u"color"_s, false);
            for (int i = 0; i <= 100; ++i) f.set(u"details"_s, u"clarity"_s, -i); // and gone at once
        }
        {
            Settings settings;
            Filters f(&settings);
            QCOMPARE(f.profile(), 1);
            QCOMPARE(f.stack().size(), 2);
            QCOMPARE(value(f, 0, "clarity"), -100);
            QCOMPARE(f.stack().at(1).toMap().value(u"on"_s).toBool(), false);
            f.setBare(true);
        }
        Settings settings;
        Filters f(&settings);
        QVERIFY(!f.bare());
    }

    // A slider that is dragged writes now and then, not at every step.
    void writtenSeldom()
    {
        Settings settings;
        Filters f(&settings);
        f.add(u"sharpen"_s);
        QVERIFY(!settings.value("filters").isValid());
        QTRY_VERIFY_WITH_TIMEOUT(settings.value("filters").isValid(), 2000);
        const auto first = settings.value("filters");
        f.set(u"sharpen"_s, u"amount"_s, 71);
        QCOMPARE(settings.value("filters"), first);
        QTRY_VERIFY_WITH_TIMEOUT(settings.value("filters") != first, 2000);
    }

    void brokenSettings_data()
    {
        QTest::addColumn<QByteArray>("kept");
        QTest::newRow("not json") << QByteArray("{{{{");
        QTest::newRow("a list") << QByteArray("[1,2]");
        QTest::newRow("no profiles") << QByteArray(R"({"on":true,"profile":7,"profiles":[]})");
        QTest::newRow("wrong kinds of things") << QByteArray(R"({"on":"x","profile":-3,"profiles":[7,{"name":4,"filters":{"a":1}},{"filters":[{"id":"sharpen","values":{"amount":1e999}},{"id":"sharpen"},{"id":"later"},5]}]})");
    }
    void brokenSettings()
    {
        QFETCH(QByteArray, kept);
        Settings settings;
        settings.keep("filters", kept);
        Filters f(&settings);
        QVERIFY(!f.profiles().isEmpty());
        QVERIFY(f.profile() >= 0 && f.profile() < f.profiles().size());
        for (int i = 0; i < f.profiles().size(); ++i) {
            f.pick(i);
            QVERIFY(f.stack().size() <= 1);
        }
    }

    void roundTrip()
    {
        Settings settings;
        Filters f(&settings);
        f.rename(0, u"Größer 夜 🌙"_s);
        for (const auto& k : f.kinds()) {
            const auto id = k.toMap()[u"id"_s].toString();
            f.add(id);
            int turn = 0;
            for (const auto& s : k.toMap()[u"sliders"_s].toList()) f.set(id, s.toMap()[u"id"_s].toString(), s.toMap()[turn++ % 2 ? u"to"_s : u"from"_s].toDouble());
        }
        f.setFilterOn(u"color"_s, false);
        const auto stack = f.stack();
        const QString code = f.code(0);
        qInfo() << code.size() << code;
        QVERIFY(code.startsWith(u"KUMORI1-") && code.size() < 320);
        for (const QChar c : code) QVERIFY(c.isLetterOrNumber() || c == u'-');
        QCOMPARE(f.fromCode(code), u"Größer 夜 🌙 2"_s);
        QCOMPARE(f.stack(), stack);
        QCOMPARE(f.profile(), 3);
        f.rename(0, u"Else"_s);
        // As a chat app gives it back.
        QString broken = u"\n \"`"_s + code.left(60) + u"\r\n  "_s + code.mid(60).toLower() + u"`\u201d \n"_s;
        QCOMPARE(f.fromCode(broken), u"Größer 夜 🌙"_s);
        QCOMPARE(f.stack(), stack);
        f.copy(0);
        QCOMPARE(QGuiApplication::clipboard()->text(), f.code(0));
        QCOMPARE(f.paste(), u"Else 2"_s);
        QVERIFY(f.code(-1).isEmpty() && f.code(99).isEmpty());
    }

    void hostileText_data()
    {
        QTest::addColumn<QString>("text");
        Settings settings;
        Filters f(&settings);
        f.add(u"sharpen"_s);
        const QString good = f.code(0);
        QTest::newRow("nothing") << QString();
        QTest::newRow("words") << u"hello there"_s;
        QTest::newRow("only the mark") << u"KUMORI1-"_s;
        QTest::newRow("another version") << QString(good).replace(6, 1, u"2"_s);
        QTest::newRow("cut short") << good.chopped(5);
        QTest::newRow("more behind it") << good + u"AAAA"_s;
        QTest::newRow("a letter changed") << QString(good).replace(12, 1, good[12] == u'0' ? u"1"_s : u"0"_s);
        QTest::newRow("not a letter") << QString(good).replace(12, 1, u"é"_s);
        QTest::newRow("a zero in it") << QString(good).replace(12, 1, QChar(0));
        QTest::newRow("huge") << QString(50'000'000, u'A');
        QTest::newRow("huge with the mark") << good + QString(5'000'000, u' ');
        QTest::newRow("only a checksum") << coded({});
        QTest::newRow("name longer than the text") << coded("\xff" "abc");
        QTest::newRow("filter cut off") << coded(header("a") + char(1));
        QTest::newRow("sliders cut off") << coded(header("a") + char(1) + char(0x82) + "\0\1"_ba);
        QTest::newRow("sliders that never end") << coded(header("a") + char(1) + char(0xff));
    }
    void hostileText()
    {
        QFETCH(QString, text);
        Settings settings;
        Filters f(&settings);
        QCOMPARE(f.fromCode(text), QString());
        QCOMPARE(f.profiles().size(), 3);
        QCOMPARE(f.profile(), 0);
    }

    // Right by its checksum, and still not to be believed.
    void odd()
    {
        Settings settings;
        Filters f(&settings);
        const QByteArray far = "\x7f\xff\x80\x00"_ba;
        QCOMPARE(f.fromCode(coded(header("\n\x1b[31mRed\xff\xe2\x80\xae " + QByteArray(100, 'x')) + char(1) + char(0x82) + far // far out of range
                                  + char(200) + char(0x83) + QByteArray(6, 'z')                                             // a filter of the future
                                  + char(1) + char(0x82) + QByteArray(4, 0)                                                 // the same one again
                                  + char(4) + char(0x86) + QByteArray(12, 0x7f)                                             // sliders of the future
                                  + char(5) + char(1) + QByteArray("\0\x0a", 2))),                                          // and of the past
                 u"[31mRed "_s + QString(24, u'x'));
        QCOMPARE(f.stack().size(), 3);
        QCOMPARE(value(f, 0, "amount"), 100);
        QCOMPARE(value(f, 0, "grain"), 0);
        QCOMPARE(value(f, 1, "tint"), 360);
        QCOMPARE(value(f, 2, "exposure"), 10);
        QCOMPARE(value(f, 2, "gamma"), 0);
        QVERIFY(!f.stack().at(2).toMap()[u"on"_s].toBool());
        QCOMPARE(f.fromCode(coded(header(""))), u"Profile 4"_s);
    }

    void anything()
    {
        Settings settings;
        Filters f(&settings);
        QRandomGenerator chance(7);
        for (int i = 0; i < 20000; ++i) {
            QByteArray bytes(chance.bounded(1, 80), 0);
            for (char& c : bytes) c = char(chance.bounded(256));
            if (chance.bounded(2)) bytes[0] = char(chance.bounded(4));
            if (!f.fromCode(coded(bytes)).isEmpty()) {
                for (const auto& one : f.stack()) QVERIFY(!one.toMap()[u"title"_s].toString().isEmpty());
                QVERIFY(f.profiles().last().size() <= 32 && !f.profiles().last().trimmed().isEmpty());
                f.erase(f.profile());
            }
            QString text = u"KUMORI1-"_s;
            for (int n = chance.bounded(60); n > 0; --n) text += QChar(char16_t(chance.bounded(0x10000)));
            f.fromCode(text);
        }
        QCOMPARE(f.profiles().size(), 3);
    }

    // A choice is there at once and in the file a little later, also when the app ends before that.
    void settingsAreWrittenALittleLater()
    {
        const auto kept = [this](const char* key) {
            QFile f(m_home.path() + u"/kumori/kumori.ini"_s); // not by QSettings, which shares what it has not written
            if (!f.open(QIODevice::ReadOnly)) return QString();
            for (const auto& line : f.readAll().split('\n')) if (line.startsWith(QByteArray(key) + '=')) return QString::fromUtf8(line.sliced(qsizetype(strlen(key)) + 1).trimmed()); // Windows ends its lines with two
            return QString();
        };
        {
            Settings settings;
            settings.setVolume(35);
            settings.setLines(1080);
            QCOMPARE(settings.volume(), 35);
            settings.setVolume(40);
            QCOMPARE(settings.volume(), 40);
            settings.saveProfile(u"Mine"_s);
            QCOMPARE(settings.streamMode(), u"saved/Mine"_s);
            settings.setLines(1440);
            QCOMPARE(settings.streamMode(), QString());
            settings.useProfile(u"Mine"_s);
            QCOMPARE(settings.lines(), 1080);
            QTest::qWait(300);
            QVERIFY(kept("volume") != u"40"_s);
            QTRY_COMPARE(kept("volume"), u"40"_s);
            settings.setVolume(45);
        }
        Settings again;
        QCOMPARE(again.volume(), 45);
        QCOMPARE(again.streamMode(), u"saved/Mine"_s);
        again.setVolume(50);
        again.keep("volume", 55); // what is written at once counts, whatever still waited
        QCOMPARE(again.volume(), 55);
        QTest::qWait(1400);
        QCOMPARE(again.volume(), 55);
    }
};

int main(int argc, char** argv)
{
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    FiltersTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "filters_test.moc"
