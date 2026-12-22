// How the page moves under the wheel, the touchpad and held keys, and how the
// column follows the window, in the real window.
#include <QImage>
#include <QPointF>
#include <QSignalSpy>
#include <QWheelEvent>
#include <QtMath>

#include "readerwindow.h"

namespace {

using ReaderWindow::Reader;
using ReaderWindow::writeFile;

constexpr int notchAngle = 120;
constexpr int notchLines = 7;
constexpr qreal keyLines = 4.5;
// How far the page goes for each pixel the fingers do.
constexpr qreal fingerGain = 1.5;
constexpr int windowHeight = 800;
// Long enough for a step to have come to rest, and well short of a drift.
constexpr int settleMs = 400;
constexpr qreal longestStepSeconds = 0.17;
constexpr qreal longestCoastSeconds = 1.25;
constexpr int gestureStepMs = 8;
constexpr int photoWidth = 3000;
constexpr int photoHeight = 40;

QByteArray paragraphs(int count) {
    QByteArray markdown;
    for (int i = 0; i < count; ++i)
        markdown += "Paragraph " + QByteArray::number(i)
                    + " goes on for long enough to wrap in any window, narrow or wide, so that a new width gives it "
                      "a new height; it says nothing else of interest, but it says so at some length, and then once "
                      "more, for the sake of the very widest of windows, which would hold it on one line.\n\n";
    return markdown;
}

QByteArray wideCode() {
    return "```\n" + QByteArray("a line of code that is far too long ").repeated(20) + "\n"
           + QByteArray("next\n").repeated(60) + "```\n\n";
}

} // namespace

class ScrollingTests : public QObject {
    Q_OBJECT

    std::unique_ptr<Reader> m_reader;
    QQuickItem *m_list = nullptr;
    QElapsedTimer m_clock;

    void open(const QByteArray &markdown, int width = 1000) {
        m_reader = std::make_unique<Reader>(this);
        QVERIFY(m_reader->show(markdown));
        m_list = m_reader->item("blocks");
        QVERIFY(m_list);
        resize(width);
        // Past the time a jump or a new width holds the page in place.
        QTest::qWait(settleMs + 100);
    }

    void resize(int width) {
        m_reader->window->resize(width, windowHeight);
        // Usually enough, and hundreds of widths then take no time.
        QCoreApplication::processEvents();
        QTRY_COMPARE(m_list->width(), qreal(width));
    }

    qreal position() const { return m_list->property("contentY").toReal(); }
    qreal notch() const { return notchLines * style()->property("bodyLineHeight").toReal(); }
    QObject *scroller() const { return m_reader->window->findChild<QObject *>("scroller"); }

    bool moving() const { return scroller()->property("frames").value<QObject *>()->property("running").toBool(); }
    qreal heldSpeed() const { return scroller()->property("heldSpeed").toReal(); }

    // Steps the animation itself, so a busy machine changes nothing.
    qreal secondsToRest() {
        constexpr int framesPerSecond = 1000;
        int frames = 0;
        for (; moving() && frames < 5 * framesPerSecond; ++frames)
            QMetaObject::invokeMethod(scroller(), "advance", Q_ARG(QVariant, 1.0 / framesPerSecond));
        return qreal(frames) / framesPerSecond;
    }

    QObject *style() const {
        return QuickItems::named(m_reader->window->contentItem(), "outline")->property("reader").value<QObject *>();
    }
    qreal columnWidth() const { return style()->property("columnWidth").toReal(); }

    // As Qt's Wayland plugin sends them: a mouse's wheel has no phases, and
    // fingers count as synthesized.
    void send(QPoint pixels, QPoint angle, Qt::ScrollPhase phase, Qt::MouseEventSource source,
              Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        const QPointF middle(m_list->width() / 2, windowHeight / 2.0);
        QWheelEvent event(middle, middle, pixels, angle, Qt::NoButton, modifiers, phase, false, source);
        event.setTimestamp(quint64(m_clock.elapsed()) + 1);
        QCoreApplication::sendEvent(m_reader->window, &event);
    }
    void turnWheel(int angle, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        send({0, angle / 8}, {0, angle}, Qt::NoScrollPhase, Qt::MouseEventNotSynthesized, modifiers);
    }
    void moveFingers(QPoint pixels, Qt::ScrollPhase phase = Qt::ScrollUpdate) {
        send(pixels, pixels * 12, phase, Qt::MouseEventSynthesizedBySystem);
    }
    void swipe(QPoint pixels, int steps) {
        send({}, {}, Qt::ScrollBegin, Qt::MouseEventNotSynthesized);
        for (int i = 0; i < steps; ++i) {
            moveFingers(pixels);
            QTest::qWait(gestureStepMs);
        }
    }
    void liftFingers() { moveFingers({}, Qt::ScrollEnd); }

private slots:
    void initTestCase() { m_clock.start(); }

    void cleanup() {
        if (m_reader)
            QVERIFY2(m_reader->warnings.isEmpty(), qPrintable(m_reader->warnings.join('\n')));
        m_reader.reset();
    }

    // --- The wheel --------------------------------------------------------

    void aNotchMovesAtOnceAndComesToRest() {
        open(paragraphs(200));
        const qreal start = position();
        turnWheel(-notchAngle);
        QVERIFY(position() > start);
        QTest::qWait(settleMs);
        QVERIFY(qAbs(position() - start - notch()) < 1);
        QVERIFY(!moving());
    }

    void fastTurningAddsUp() {
        open(paragraphs(200));
        const qreal start = position();
        constexpr int notches = 15;
        for (int i = 0; i < notches; ++i) {
            turnWheel(-notchAngle);
            QTest::qWait(20);
        }
        QTest::qWait(settleMs);
        QVERIFY2(qAbs(position() - start - notches * notch()) < 1, qPrintable(QString::number(position() - start)));
    }

    // A high-resolution wheel sends a notch in parts, and covers the same.
    void partsOfANotchMakeANotch() {
        open(paragraphs(200));
        const qreal start = position();
        for (int i = 0; i < 8; ++i)
            turnWheel(-notchAngle / 8);
        QTest::qWait(settleMs);
        QVERIFY(qAbs(position() - start - notch()) < 1);
    }

    void turningBackReversesAtOnce() {
        open(paragraphs(200));
        for (int i = 0; i < 10; ++i)
            turnWheel(-notchAngle);
        QTest::qWait(30);
        const qreal before = position();
        turnWheel(notchAngle);
        QTest::qWait(settleMs);
        QVERIFY(qAbs(before - position() - notch()) < 1);
    }

    void theWheelStopsAtBothEnds() {
        open(paragraphs(12));
        const qreal top = position();
        turnWheel(notchAngle);
        QTest::qWait(50);
        QCOMPARE(position(), top);
        for (int i = 0; i < 60; ++i) {
            turnWheel(-notchAngle);
            QTest::qWait(5);
        }
        QTest::qWait(settleMs);
        QVERIFY(m_list->property("atYEnd").toBool());
        turnWheel(notchAngle);
        QTest::qWait(settleMs);
        QVERIFY(!m_list->property("atYEnd").toBool());
    }

    // Over a block that scrolls sideways, the plain wheel still moves the
    // page, and only Shift moves the block.
    void wideCodeLetsThePageScroll() {
        open(paragraphs(1) + wideCode() + paragraphs(50));
        const qreal start = position();
        turnWheel(-notchAngle, Qt::ShiftModifier);
        QTest::qWait(settleMs);
        QCOMPARE(position(), start);
        turnWheel(-notchAngle);
        QTest::qWait(settleMs);
        QVERIFY(qAbs(position() - start - notch()) < 1);
        const qreal beforeSwipe = position();
        swipe({0, -10}, 5);
        QCOMPARE(position() - beforeSwipe, 50 * fingerGain);
    }

    // --- The touchpad -----------------------------------------------------

    // A gesture that begins a pixel sideways, over a block that is already
    // scrolled, still scrolls the page.
    void aSlantedSwipeOverWideCodeScrollsThePage() {
        open(paragraphs(1) + wideCode() + paragraphs(50));
        QTest::keyClick(m_reader->window, Qt::Key_L);
        QVERIFY(QuickItems::named(m_list, "fadeBefore")->isVisible());
        QVERIFY(QuickItems::named(m_list, "fadeAfter")->isVisible());
        const qreal start = position();
        send({}, {}, Qt::ScrollBegin, Qt::MouseEventNotSynthesized);
        moveFingers({-1, 0});
        QTest::qWait(gestureStepMs);
        for (int i = 0; i < 10; ++i) {
            moveFingers({0, -10});
            QTest::qWait(gestureStepMs);
        }
        QCOMPARE(position() - start, 100 * fingerGain);
    }

    void thePageFollowsTheFingers() {
        open(paragraphs(200));
        const qreal start = position();
        send({}, {}, Qt::ScrollBegin, Qt::MouseEventNotSynthesized);
        for (int i = 1; i <= 20; ++i) {
            moveFingers({0, -7});
            QCOMPARE(position(), start + i * 7 * fingerGain);
            QTest::qWait(gestureStepMs);
            QCOMPARE(position(), start + i * 7 * fingerGain);
        }
    }

    // The list may round its position, as it does for a while after a jump;
    // slow fingers must not lose or gain a part of every pixel to that.
    void slowFingersCoverTheirWholeWayDespiteRounding() {
        open(paragraphs(200));
        m_list->setProperty("pixelAligned", true);
        const qreal start = position();
        swipe({0, -1}, 21);
        QVERIFY2(qAbs(position() - start - 21 * fingerGain) < 1, qPrintable(QString::number(position() - start)));
    }

    // The page coasts at the speed it had, not at one the gain raised twice.
    void coastingStartsAtThePagesOwnSpeed() {
        open(paragraphs(200));
        send({}, {}, Qt::ScrollBegin, Qt::MouseEventNotSynthesized);
        // Before the first event, which takes a while to show its rows.
        QElapsedTimer swiping;
        swiping.start();
        moveFingers({0, -10});
        const qreal swipeStart = position();
        // Shorter than the time a lift looks back over.
        for (int i = 0; i < 6; ++i) {
            QTest::qWait(gestureStepMs);
            moveFingers({0, -10});
        }
        const qreal speed = (position() - swipeStart) / (swiping.nsecsElapsed() / 1e9);
        liftFingers();
        const qreal coastTime = scroller()->property("coastSettleTime").toReal();
        const qreal before = position();
        QMetaObject::invokeMethod(scroller(), "advance", Q_ARG(QVariant, 0.001));
        const qreal startingSpeed = (position() - before) / 0.001;
        // The frame a lift shows at once has already slowed the page a little.
        const qreal wanted = speed * qExp(-(1.0 / 60) / coastTime);
        QVERIFY2(qAbs(startingSpeed - wanted) < wanted * 0.1,
                 qPrintable(QString("%1, not %2").arg(startingSpeed).arg(wanted)));
    }

    void liftingMovingFingersCoasts() {
        open(paragraphs(200));
        swipe({0, -10}, 20);
        const qreal lifted = position();
        liftFingers();
        QTRY_VERIFY(position() > lifted + 100);
        // Fingers back on the pad take the page over where it is.
        moveFingers({0, -5});
        const qreal caught = position();
        QTest::qWait(100);
        QCOMPARE(position(), caught);
    }

    void liftingRestingFingersDoesNot() {
        open(paragraphs(200));
        swipe({0, -10}, 20);
        QTest::qWait(100);
        const qreal rested = position();
        liftFingers();
        QTest::qWait(100);
        QCOMPARE(position(), rested);
    }

    // A trackpoint scrolls evenly but without phases, and isn't a wheel.
    void evenScrollingWithoutPhasesFollowsToo() {
        open(paragraphs(200));
        const qreal start = position();
        for (int i = 0; i < 10; ++i)
            moveFingers({0, -3}, Qt::NoScrollPhase);
        QCOMPARE(position(), start + 30 * fingerGain);
    }

    // --- The keys ---------------------------------------------------------

    void aHeldKeyMovesEvenlyUntilReleased() {
        open(paragraphs(200));
        for (int i = 0; i < 4; ++i)
            QTest::keyPress(m_reader->window, Qt::Key_J);
        QList<qreal> steps;
        for (int i = 0; i < 5; ++i) {
            const qreal before = position();
            QMetaObject::invokeMethod(scroller(), "advance", Q_ARG(QVariant, 0.01));
            steps << position() - before;
        }
        QVERIFY(steps[0] > 1);
        for (const qreal step : std::as_const(steps))
            QVERIFY(qAbs(step - steps[0]) < 0.01);

        // At once, not only when the key is missed for repeating.
        QTest::keyRelease(m_reader->window, Qt::Key_J);
        QCOMPARE(heldSpeed(), 0.0);
        QTest::qWait(settleMs);
        const qreal rested = position();
        QTest::qWait(100);
        QCOMPARE(position(), rested);
    }

    // --- The time it takes ------------------------------------------------

    // Going further must not mean moving for longer.
    void everyMovementComesToRestSoon() {
        open(paragraphs(400));
        turnWheel(-notchAngle);
        const qreal wheel = secondsToRest();
        QTest::keyClick(m_reader->window, Qt::Key_J);
        const qreal key = secondsToRest();
        swipe({0, -10}, 20);
        liftFingers();
        const qreal coast = secondsToRest();
        QVERIFY2(wheel <= longestStepSeconds, qPrintable(QString::number(wheel)));
        QVERIFY2(key <= longestStepSeconds, qPrintable(QString::number(key)));
        QVERIFY2(coast <= longestCoastSeconds, qPrintable(QString::number(coast)));
    }

    void aKeyPressMovesItsLines() {
        open(paragraphs(200));
        const qreal start = position();
        QTest::keyClick(m_reader->window, Qt::Key_J);
        QTest::qWait(settleMs);
        const qreal wanted = keyLines * style()->property("bodyLineHeight").toReal();
        QVERIFY2(qAbs(position() - start - wanted) < 1, qPrintable(QString::number(position() - start)));
    }

    // Two quick presses are two steps, not a held key.
    void twoQuickPressesAreTwoSteps_data() {
        QTest::addColumn<Qt::Key>("key");
        QTest::addColumn<QByteArray>("step");
        QTest::newRow("line") << Qt::Key_J << QByteArray("lineStep");
        QTest::newRow("page") << Qt::Key_Space << QByteArray("pageStep");
    }
    void twoQuickPressesAreTwoSteps() {
        QFETCH(Qt::Key, key);
        QFETCH(QByteArray, step);
        open(paragraphs(200));
        const qreal start = position();
        QTest::keyClick(m_reader->window, key);
        QTest::qWait(60);
        QTest::keyClick(m_reader->window, key);
        QTest::qWait(settleMs);
        const qreal wanted = 2 * m_reader->window->property(step.constData()).toReal();
        QVERIFY2(qAbs(position() - start - wanted) < 1, qPrintable(QString::number(position() - start)));
    }

    // The release goes to the other window, and the page stops all the same.
    void anotherWindowTakingTheKeysReleasesTheKey() {
        open(paragraphs(200));
        m_reader->window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(m_reader->window));
        QWindow other;
        other.show();
        QVERIFY(QTest::qWaitForWindowExposed(&other));
        m_reader->window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(m_reader->window));
        QTest::keyPress(m_reader->window, Qt::Key_J);
        QTest::keyPress(m_reader->window, Qt::Key_J);
        QVERIFY(heldSpeed() > 0);
        QSignalSpy active(m_reader->window, &QWindow::activeChanged);
        other.requestActivate();
        if (active.isEmpty())
            QVERIFY(active.wait());
        QCOMPARE(heldSpeed(), 0.0);
    }

    // The release may go to another window; the page must not run on.
    void aKeyThatStopsRepeatingIsNotHeld() {
        open(paragraphs(400));
        QTest::keyPress(m_reader->window, Qt::Key_J);
        QTest::keyPress(m_reader->window, Qt::Key_J);
        QTest::qWait(settleMs + 200);
        const qreal rested = position();
        QTest::qWait(100);
        QCOMPARE(position(), rested);
    }

    // --- Holding the page in place ----------------------------------------

    void theWheelEndsAHeldEnd() {
        open(paragraphs(200));
        QTest::keyClick(m_reader->window, Qt::Key_G, Qt::ShiftModifier);
        QTRY_VERIFY(m_list->property("atYEnd").toBool());
        const qreal end = position();
        turnWheel(3 * notchAngle);
        QTRY_VERIFY(!moving());
        // New heights for the rows, which an end still held would follow.
        m_reader->backend->zoomIn();
        QTest::qWait(50);
        QVERIFY(position() < end);
        QVERIFY(!m_list->property("atYEnd").toBool());
    }

    void anotherDocumentStartsAtItsTop() {
        open(paragraphs(200));
        const qreal top = position();
        const QString path = m_reader->dir.filePath("other.md");
        QVERIFY(writeFile(path, "# Other\n\n" + paragraphs(200)));
        swipe({0, -30}, 20);
        liftFingers();
        QSignalSpy reset(m_reader->backend->model(), &QAbstractItemModel::modelReset);
        m_reader->backend->open(path);
        QTRY_COMPARE(reset.size(), 1);
        QTest::qWait(settleMs);
        QCOMPARE(position() - m_list->property("originY").toReal(), top);
    }

    // A match already in view stays there, though the page was coasting.
    void aMatchInViewStopsTheCoasting() {
        open(paragraphs(200));
        swipe({0, -10}, 20);
        liftFingers();
        const int topRow = m_reader->window->property("topRow").toInt();
        QMetaObject::invokeMethod(m_reader->window, "revealRow", Q_ARG(QVariant, topRow + 2));
        const qreal revealed = position();
        QTest::qWait(100);
        QCOMPARE(position(), revealed);
    }

    void theWheelEndsAHeldRow() {
        open(paragraphs(100) + "# Target\n\n" + paragraphs(100));
        m_reader->backend->openLink("#target");
        QTRY_VERIFY(position() > windowHeight);
        const qreal target = position();
        turnWheel(-notchAngle);
        QTest::qWait(settleMs);
        QVERIFY2(qAbs(position() - target - notch()) < 1, qPrintable(QString("%1 -> %2").arg(target).arg(position())));
    }

    // --- The width --------------------------------------------------------

    void theColumnFollowsTheWindow() {
        open(paragraphs(20), 480);
        qreal lastColumn = 0;
        qreal lastMargin = 0;
        for (const int width : {480, 1000, 1700, 2500, 5000}) {
            resize(width);
            const qreal margin = (width - columnWidth()) / 2;
            QVERIFY(columnWidth() > lastColumn);
            QVERIFY(margin >= lastMargin);
            QVERIFY2(columnWidth() > width * 0.85, qPrintable(QString::number(columnWidth())));
            lastColumn = columnWidth();
            lastMargin = margin;
        }
    }

    void theReaderKeepsTheirPlaceAsTheWidthChanges() {
        open(paragraphs(200), 1000);
        m_list->setProperty("contentY", 6000);
        QTest::qWait(50);
        auto topRow = [this] {
            int row = -1;
            QMetaObject::invokeMethod(m_list, "indexAt", Q_RETURN_ARG(int, row), Q_ARG(qreal, m_list->width() / 2),
                                      Q_ARG(qreal, position()));
            return row;
        };
        const int row = topRow();
        QVERIFY(row > 0);
        for (int width = 1000; width >= 480; width -= 40) {
            resize(width);
            QCOMPARE(topRow(), row);
        }
        for (int width = 480; width <= 2400; width += 80) {
            resize(width);
            QCOMPARE(topRow(), row);
        }
        QTest::qWait(settleMs + 100);
        QCOMPARE(topRow(), row);

        // From the very top, the top stays.
        QTest::keyClick(m_reader->window, Qt::Key_G);
        resize(700);
        QTest::qWait(50);
        QVERIFY(m_list->property("atYBeginning").toBool());
    }

    // Between the very top and the first row, a new width moves nothing.
    void theTopMarginKeepsItsPlaceToo() {
        open(paragraphs(200), 1000);
        const qreal inMargin = m_list->property("originY").toReal() - 5;
        m_list->setProperty("contentY", inMargin);
        QTest::qWait(50);
        resize(700);
        QTest::qWait(50);
        QCOMPARE(position() - m_list->property("originY").toReal(), -5.0);
    }

    // Short columns leave their room to a long one, which wraps only once
    // the table is as wide as the text around it.
    void aLongTableColumnTakesTheRoomLeft() {
        const QByteArray head = "| a | b | c |\n|---|---|---|\n";
        open(head + "| 1 | yes | " + QByteArray("many words ").repeated(60) + " |\n", 2500);
        const auto tableWidth = [this] { return QuickItems::named(m_list, "tableFrame")->width(); };
        QTRY_COMPARE(tableWidth(), columnWidth());
        resize(1000);
        QTRY_COMPARE(tableWidth(), columnWidth());
        QVERIFY(!QuickItems::named(m_list, "fadeAfter")->isVisible());
    }

    void aSmallTableStaysSmallAndAHugeOneScrolls() {
        open("| a | b |\n|---|---|\n| 1 | 2 |\n", 1000);
        QVERIFY(QuickItems::named(m_list, "tableFrame")->width() < 200);
        constexpr int columns = 12;
        const QByteArray row = "|" + QByteArray("some words in a cell that is long |").repeated(columns) + "\n";
        const QString path = m_reader->dir.filePath("huge.md");
        QVERIFY(writeFile(path, row + "|" + QByteArray("---|").repeated(columns) + "\n" + row));
        m_reader->backend->open(path);
        QTRY_COMPARE(QuickItems::named(m_list, "tableFrame")->width(), columnWidth());
        QTRY_VERIFY(QuickItems::named(m_list, "fadeAfter")->isVisible());
    }

    // Dragging the window's edge must not decode a picture for every pixel;
    // that is what this reader was written to avoid.
    void aDragDecodesAPictureOnlyAFewTimes() {
        open(paragraphs(1), 480);
        QImage photo(photoWidth, photoHeight, QImage::Format_RGB32);
        photo.fill(Qt::darkCyan);
        QVERIFY(photo.save(m_reader->dir.filePath("photo.png")));
        const QString path = m_reader->dir.filePath("pictures.md");
        QVERIFY(writeFile(path, "![A photo](photo.png)\n"));
        m_reader->backend->open(path);
        QTRY_VERIFY(QuickItems::named(m_list, "picture"));
        QQuickItem *picture = QuickItems::named(m_list, "picture");
        const auto decodedWidth = [picture] { return picture->property("sourceSize").toSize().width(); };
        QTRY_COMPARE(picture->property("progress").toReal(), 1.0);

        QQuickItem *cover = QuickItems::named(m_list, "pictureCover");
        QVERIFY(!cover->isVisible());

        QSignalSpy decodes(picture, SIGNAL(sourceSizeChanged()));
        for (int width = 480; width <= 3600; width += 13) {
            resize(width);
            QVERIFY(picture->width() <= photoWidth);
            QVERIFY(decodedWidth() >= picture->width());
            QVERIFY(decodedWidth() <= photoWidth);
            // The old picture stays in sight while a sharper one is decoded.
            QVERIFY(!cover->isVisible());
        }
        QVERIFY2(decodes.size() <= 4, qPrintable(QString::number(decodes.size())));
        QTRY_COMPARE(picture->property("progress").toReal(), 1.0);
        QCOMPARE(picture->implicitWidth(), qreal(photoWidth));
    }
};

QTEST_MAIN(ScrollingTests)
#include "scrolling_tests.moc"
