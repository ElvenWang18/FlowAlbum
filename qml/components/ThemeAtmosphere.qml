import QtQuick

// Subtle, restrained GPU-light holiday & seasonal atmosphere layer.
// Zero overhead in "classic" mode or when minimized / hidden behind fullscreen overlay.
Item {
    id: root

    property string themeId: "classic"
    property bool active: true

    readonly property bool hasParticles: themeId !== "classic" && active && visible

    // Subtle warm fairy-light garland nestled along the top edge in Christmas mode
    Item {
        visible: root.themeId === "christmas"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 28
        opacity: 0.85

        Canvas {
            id: garlandCanvas
            anchors.fill: parent
            property real phase: 0.0
            onWidthChanged: requestPaint()
            onPaint: {
                var ctx = getContext("2d")
                ctx.reset()
                var w = width
                if (w < 80) return

                // Hairline scalloped dark-gold wire
                var spans = Math.max(3, Math.floor(w / 220))
                var spanW = w / spans
                ctx.beginPath()
                ctx.strokeStyle = "rgba(232, 195, 114, 0.14)"
                ctx.lineWidth = 1
                for (var s = 0; s < spans; ++s) {
                    var x0 = s * spanW
                    var x1 = (s + 1) * spanW
                    ctx.moveTo(x0, 0)
                    ctx.quadraticCurveTo((x0 + x1) * 0.5, 16, x1, 0)
                }
                ctx.stroke()

                // Delicate warm champagne & holly-berry fairy bulbs
                var bulbs = Math.max(8, Math.floor(w / 62))
                for (var i = 1; i < bulbs; ++i) {
                    var bx = (i / bulbs) * w
                    var local = ((bx % spanW) / spanW) - 0.5
                    var by = (1.0 - 4.0 * local * local) * 9.0 + 3.0
                    var pulse = 0.55 + 0.45 * Math.sin(phase * 1.4 + i * 1.35)
                    var isBerry = (i % 4 === 0)
                    var glowColor = isBerry
                        ? ("rgba(214, 80, 98, " + (0.28 * pulse).toFixed(2) + ")")
                        : ("rgba(236, 198, 116, " + (0.34 * pulse).toFixed(2) + ")")
                    var coreColor = isBerry
                        ? ("rgba(238, 110, 125, " + (0.78 * pulse).toFixed(2) + ")")
                        : ("rgba(252, 228, 168, " + (0.85 * pulse).toFixed(2) + ")")

                    ctx.beginPath()
                    ctx.arc(bx, by, 6.5, 0, Math.PI * 2)
                    ctx.fillStyle = glowColor
                    ctx.fill()

                    ctx.beginPath()
                    ctx.arc(bx, by, 2.0, 0, Math.PI * 2)
                    ctx.fillStyle = coreColor
                    ctx.fill()
                }
            }
        }
    }

    // Subtle crescent moon glow in the upper-right corner for Halloween Night
    Canvas {
        visible: root.themeId === "halloween"
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: 18
        anchors.rightMargin: 28
        width: 96
        height: 96
        opacity: 0.22
        onVisibleChanged: if (visible) requestPaint()
        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var grad = ctx.createRadialGradient(54, 42, 4, 54, 42, 44)
            grad.addColorStop(0.0, "rgba(242, 144, 61, 0.42)")
            grad.addColorStop(1.0, "rgba(242, 144, 61, 0.0)")
            ctx.fillStyle = grad
            ctx.beginPath()
            ctx.arc(54, 42, 44, 0, Math.PI * 2)
            ctx.fill()

            // Crescent moon silhouette
            ctx.fillStyle = "rgba(246, 194, 132, 0.85)"
            ctx.beginPath()
            ctx.arc(54, 42, 16, 0, Math.PI * 2)
            ctx.fill()
            ctx.globalCompositeOperation = "destination-out"
            ctx.beginPath()
            ctx.arc(61, 38, 14, 0, Math.PI * 2)
            ctx.fill()
            ctx.globalCompositeOperation = "source-over"
        }
    }

    // Lightweight drifting particle field (snow / embers / sakura petals / stars)
    Canvas {
        id: particleCanvas
        anchors.fill: parent
        visible: root.hasParticles

        property var particles: []
        property real elapsed: 0.0

        function seedParticles() {
            var list = []
            var count = 26
            for (var i = 0; i < count; ++i) {
                list.push({
                    x: Math.random(),
                    y: Math.random(),
                    r: 1.4 + Math.random() * 2.8,
                    speedY: 0.014 + Math.random() * 0.026,
                    driftX: (Math.random() - 0.5) * 0.016,
                    phase: Math.random() * Math.PI * 2,
                    alpha: 0.16 + Math.random() * 0.36
                })
            }
            particles = list
        }

        Component.onCompleted: seedParticles()
        onVisibleChanged: if (visible) requestPaint()

        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var w = width
            var h = height
            if (w <= 0 || h <= 0 || !particles.length) return

            var mode = root.themeId
            for (var i = 0; i < particles.length; ++i) {
                var p = particles[i]
                var px = p.x * w
                var py = p.y * h

                if (mode === "christmas") {
                    // Soft bokeh snowfall
                    ctx.beginPath()
                    ctx.arc(px, py, p.r, 0, Math.PI * 2)
                    ctx.fillStyle = "rgba(235, 245, 248, " + p.alpha.toFixed(2) + ")"
                    ctx.fill()
                } else if (mode === "halloween") {
                    // Warm floating lantern fireflies (amber + violet)
                    var glow = p.alpha * (0.65 + 0.35 * Math.sin(elapsed * 1.8 + p.phase))
                    var isAmber = (i % 3 !== 0)
                    ctx.beginPath()
                    ctx.arc(px, py, p.r * 2.2, 0, Math.PI * 2)
                    ctx.fillStyle = isAmber
                        ? ("rgba(242, 144, 61, " + (glow * 0.35).toFixed(2) + ")")
                        : ("rgba(166, 126, 245, " + (glow * 0.30).toFixed(2) + ")")
                    ctx.fill()
                    ctx.beginPath()
                    ctx.arc(px, py, p.r * 0.75, 0, Math.PI * 2)
                    ctx.fillStyle = isAmber
                        ? ("rgba(255, 210, 150, " + glow.toFixed(2) + ")")
                        : ("rgba(214, 192, 255, " + glow.toFixed(2) + ")")
                    ctx.fill()
                } else if (mode === "sakura") {
                    // Delicate drifting sakura petals
                    ctx.save()
                    ctx.translate(px, py)
                    ctx.rotate(elapsed * 0.6 + p.phase)
                    ctx.fillStyle = "rgba(244, 174, 202, " + (p.alpha * 0.85).toFixed(2) + ")"
                    ctx.beginPath()
                    ctx.ellipse(0, 0, p.r * 1.65, p.r * 0.9, 0, 0, Math.PI * 2)
                    ctx.fill()
                    ctx.restore()
                } else if (mode === "ocean") {
                    // Calm twinkling distant night stars
                    var tw = p.alpha * (0.45 + 0.55 * Math.sin(elapsed * 1.1 + p.phase))
                    ctx.beginPath()
                    ctx.arc(px, py, Math.max(1.0, p.r * 0.62), 0, Math.PI * 2)
                    ctx.fillStyle = "rgba(176, 216, 255, " + tw.toFixed(2) + ")"
                    ctx.fill()
                }
            }
        }
    }

    // Throttled ~24 fps gentle animation loop (silky for slow particles, negligible CPU)
    Timer {
        interval: 42
        repeat: true
        running: root.hasParticles
        onTriggered: {
            var dt = 0.042
            particleCanvas.elapsed += dt
            var mode = root.themeId
            var pts = particleCanvas.particles
            for (var i = 0; i < pts.length; ++i) {
                var p = pts[i]
                if (mode === "christmas") {
                    p.y += p.speedY * dt
                    p.x += (Math.sin(particleCanvas.elapsed * 0.9 + p.phase) * 0.012 + p.driftX * 0.4) * dt
                } else if (mode === "halloween") {
                    // Gentle upward drifting embers
                    p.y -= p.speedY * 0.72 * dt
                    p.x += Math.sin(particleCanvas.elapsed * 0.8 + p.phase) * 0.014 * dt
                } else if (mode === "sakura") {
                    p.y += p.speedY * 0.85 * dt
                    p.x += (0.018 + Math.sin(particleCanvas.elapsed * 1.1 + p.phase) * 0.016) * dt
                } else if (mode === "ocean") {
                    p.x += p.driftX * 0.15 * dt
                }
                if (p.y > 1.04) { p.y = -0.04; p.x = Math.random() }
                if (p.y < -0.04) { p.y = 1.04; p.x = Math.random() }
                if (p.x > 1.04) p.x = -0.04
                if (p.x < -0.04) p.x = 1.04
            }
            particleCanvas.requestPaint()
            if (mode === "christmas") {
                garlandCanvas.phase = particleCanvas.elapsed
                garlandCanvas.requestPaint()
            }
        }
    }
}
