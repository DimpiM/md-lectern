import QtQuick

// Moves the page for the wheel, the touchpad and the keys. Flickable's own
// wheel handling turns every notch into a flick and works its speed out from
// the time between notches, so fast turning loses most of its distance, and
// on Wayland a touchpad's scroll never coasts.
//
// A notch or a key press adds to the distance still to go, and each frame
// covers a share of it: the page answers in the first frame, notches add up,
// and nothing drifts on afterwards.
QtObject {
    id: scroller

    required property ListView view
    required property real lineHeight

    // The reader moved the page, so nothing may hold it in place any more.
    signal readerScrolled()

    readonly property real wheelLines: 7
    readonly property real wheelNotchAngle: 120
    // How far the page goes for each pixel the fingers do.
    readonly property real fingerGain: 1.5

    readonly property real firstFrameTime: 1 / 60
    // After this many seconds about a third of the distance is left.
    readonly property real stepSettleTime: 0.031
    readonly property real coastSettleTime: 0.32
    readonly property real arrivedDistance: 0.5
    // Pixels a second of the page. Slower than the lowest, coasting looks like
    // creeping. Both grow with the gain, or a faster page would coast for longer.
    readonly property real lowestCoastSpeed: 30 * fingerGain
    readonly property real highestCoastSpeed: 8000 * fingerGain
    // How far back a lift of the fingers looks for their speed.
    readonly property int fingerSampleMs: 80
    // Fingers that rested this long before lifting don't throw the page.
    readonly property int fingerRestMs: 50

    // Presses closer together than this come from a held key.
    readonly property int keyRepeatGapMs: 120
    // Omarchy's repeat rate: a held key covers what its presses would.
    readonly property real heldStepsPerSecond: 40

    property real remaining: 0
    property real settleTime: stepSettleTime
    // Pixels a second while a key is held, 0 otherwise.
    property real heldSpeed: 0
    property real lastKeyDistance: 0
    property real lastKeyTime: 0
    property var fingerSamples: []
    // The list may round its position to whole pixels, after a jump for one;
    // what that takes off a frame goes into the next.
    property real unshown: 0

    function firstContentY() {
        return view.originY - view.topMargin
    }

    function lastContentY() {
        return Math.max(firstContentY(), view.originY + view.contentHeight + view.bottomMargin - view.height)
    }

    function stop() {
        endAnimation()
        unshown = 0
    }

    function endAnimation() {
        remaining = 0
        heldSpeed = 0
        frames.stop()
    }

    function turnWheel(angle) {
        readerScrolled()
        moveBy(-angle / wheelNotchAngle * wheelLines * lineHeight, stepSettleTime)
    }

    function pressKey(distance) {
        readerScrolled()
        const now = Date.now()
        const held = now - lastKeyTime < keyRepeatGapMs && Math.sign(distance) === Math.sign(lastKeyDistance)
        lastKeyTime = now
        lastKeyDistance = distance
        if (held)
            holdKey(distance)
        else
            moveBy(distance, stepSettleTime)
    }

    // An even speed rather than a step per repeat, or the page pulses with
    // the keyboard's repeat rate.
    function holdKey(distance) {
        remaining = 0
        heldSpeed = distance * heldStepsPerSecond
        keyHeld.restart()
        startMoving()
    }

    // Ends in the easing of a single step, at the speed it had. The next
    // press is a new one, however soon it comes.
    function releaseKey() {
        keyHeld.stop()
        lastKeyTime = 0
        if (heldSpeed !== 0)
            moveBy(heldSpeed * stepSettleTime, stepSettleTime)
    }

    // What rounding took off the last event stays in `unshown` for this one:
    // slow fingers move the page by little more than a pixel at a time.
    function moveFingers(fingerDistance) {
        readerScrolled()
        endAnimation()
        const distance = fingerDistance * fingerGain
        const now = Date.now()
        fingerSamples = recentSamples(now).concat({ time: now, distance: distance })
        shift(distance)
    }

    function liftFingers() {
        const speed = fingerSpeed()
        fingerSamples = []
        if (Math.abs(speed) > lowestCoastSpeed)
            moveBy(speed * coastSettleTime, coastSettleTime)
    }

    function recentSamples(now) {
        return fingerSamples.filter(sample => now - sample.time <= fingerSampleMs)
    }

    // How fast the page went over the last moments of the gesture, in pixels a
    // second. The samples hold its own way, so the gain is already in them.
    function fingerSpeed() {
        const now = Date.now()
        const recent = recentSamples(now)
        if (recent.length < 2 || now - recent[recent.length - 1].time > fingerRestMs)
            return 0
        const elapsed = recent[recent.length - 1].time - recent[0].time
        if (elapsed <= 0)
            return 0
        // The first sample's distance was covered before its time stamp.
        const covered = recent.slice(1).reduce((sum, sample) => sum + sample.distance, 0)
        return Math.max(-highestCoastSpeed, Math.min(highestCoastSpeed, covered / elapsed * 1000))
    }

    function moveBy(distance, easing) {
        heldSpeed = 0
        const addsUp = settleTime === easing && remaining * distance > 0
        remaining = addsUp ? remaining + distance : distance
        settleTime = easing
        startMoving()
    }

    // From rest the page moves at once: the animation's own first frame only
    // starts the clock.
    function startMoving() {
        if (frames.running)
            return
        frames.start()
        advance(firstFrameTime)
    }

    // False once the page can't go any further that way.
    function shift(distance) {
        const top = firstContentY()
        const bottom = lastContentY()
        const wanted = view.contentY + distance + unshown
        const reachable = wanted >= top && wanted <= bottom
        view.contentY = Math.max(top, Math.min(bottom, wanted))
        unshown = reachable ? wanted - view.contentY : 0
        return reachable
    }

    function advance(seconds) {
        if (heldSpeed !== 0) {
            shift(heldSpeed * seconds)
            return
        }
        const coasting = settleTime === coastSettleTime
        const arrived = Math.abs(remaining) < arrivedDistance
            || (coasting && Math.abs(remaining) / coastSettleTime < lowestCoastSpeed)
        const distance = arrived ? (coasting ? 0 : remaining) : remaining * (1 - Math.exp(-seconds / settleTime))
        remaining -= distance
        if (!shift(distance) || arrived)
            stop()
    }

    readonly property FrameAnimation frames: FrameAnimation {
        onTriggered: scroller.advance(frameTime)
    }

    // A release can get lost, to another window for one; a key that stopped
    // repeating is no longer held.
    readonly property Timer keyHeld: Timer {
        interval: scroller.keyRepeatGapMs
        onTriggered: scroller.releaseKey()
    }
}
