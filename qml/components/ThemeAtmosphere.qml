import QtQuick
import "../theme"

// Cinema-grade restrained architectural & seasonal atmosphere layer.
// Zero timers and zero GPU particle passes in static themes ("classic", "gallery", "walnut").
Item {
    id: root

    property string themeId: "classic"
    property bool active: true
    property var themeSpec: Theme.spec(themeId)

    readonly property bool isAnimatedTheme: themeId === "christmas" ||
                                            themeId === "halloween" ||
                                            themeId === "sakura" ||
                                            themeId === "ocean"
    readonly property bool hasParticles: isAnimatedTheme && active && visible

    // =========================================================================
    // 1. ARCHITECTURAL TOP WASH (Zero-CPU Static Gradients for All 7 Themes)
    // =========================================================================

    // Classic & Gallery: ultra-restrained 3% gallery ceiling wash
    Rectangle {
        visible: root.themeId === "classic" || root.themeId === "gallery"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 220
        gradient: Gradient {
            GradientStop {
                position: 0.0
                color: root.themeId === "gallery" ? "#08D4C4A8" : "#08FFFFFF"
            }
            GradientStop {
                position: 0.55
                color: root.themeId === "gallery" ? "#03D4C4A8" : "#02FFFFFF"
            }
            GradientStop { position: 1.0; color: "transparent" }
        }
    }

    // Walnut: faint 5% warm studio overhead gallery diffusion
    Rectangle {
        visible: root.themeId === "walnut"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 260
        gradient: Gradient {
            GradientStop { position: 0.00; color: "#0DF0BC82" }
            GradientStop { position: 0.48; color: "#05DDA46A" }
            GradientStop { position: 1.00; color: "transparent" }
        }
    }

    // Sakura: soft blush twilight mist along upper horizon
    Rectangle {
        visible: root.themeId === "sakura"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 240
        gradient: Gradient {
            GradientStop { position: 0.00; color: "#0EF2A7C3" }
            GradientStop { position: 0.52; color: "#05D88EAD" }
            GradientStop { position: 1.00; color: "transparent" }
        }
    }

    // Ocean: serene pelagic top diffusion light
    Rectangle {
        visible: root.themeId === "ocean"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 260
        gradient: Gradient {
            GradientStop { position: 0.00; color: "#0E7AB8F5" }
            GradientStop { position: 0.52; color: "#055A94CE" }
            GradientStop { position: 1.00; color: "transparent" }
        }
    }

    // =========================================================================
    // 2. STATIC SOFT OPTICAL WASHES (Painted once on resize — zero per-frame cost)
    // =========================================================================

    // Christmas: soft out-of-focus warm golden bokeh wash along the top edge
    Canvas {
        id: christmasBokehWash
        visible: root.themeId === "christmas"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 180
        onVisibleChanged: if (visible) requestPaint()
        onWidthChanged: if (visible) requestPaint()
        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var w = width
            var h = height
            if (w < 60 || h < 40) return

            // Broad subtle warm gold top diffusion
            var topGrad = ctx.createLinearGradient(0, 0, 0, h)
            topGrad.addColorStop(0.0, "rgba(232, 195, 114, 0.065)")
            topGrad.addColorStop(0.55, "rgba(232, 195, 114, 0.018)")
            topGrad.addColorStop(1.0, "rgba(232, 195, 114, 0.0)")
            ctx.fillStyle = topGrad
            ctx.fillRect(0, 0, w, h)

            // Soft out-of-focus optical bokeh discs nestled high along top edge
            var bokehSpecs = [
                { fx: 0.10, fy: 0.12, r: 64, a: 0.055, warm: true },
                { fx: 0.24, fy: 0.24, r: 42, a: 0.042, warm: false },
                { fx: 0.39, fy: 0.08, r: 78, a: 0.050, warm: true },
                { fx: 0.57, fy: 0.22, r: 52, a: 0.045, warm: true },
                { fx: 0.74, fy: 0.10, r: 70, a: 0.055, warm: true },
                { fx: 0.89, fy: 0.20, r: 48, a: 0.038, warm: false }
            ]
            for (var i = 0; i < bokehSpecs.length; ++i) {
                var b = bokehSpecs[i]
                var cx = b.fx * w
                var cy = b.fy * h
                var rg = ctx.createRadialGradient(cx, cy, 0, cx, cy, b.r)
                if (b.warm) {
                    rg.addColorStop(0.0, "rgba(246, 212, 138, " + b.a.toFixed(3) + ")")
                    rg.addColorStop(0.55, "rgba(232, 195, 114, " + (b.a * 0.45).toFixed(3) + ")")
                    rg.addColorStop(1.0, "rgba(232, 195, 114, 0.0)")
                } else {
                    rg.addColorStop(0.0, "rgba(255, 240, 210, " + b.a.toFixed(3) + ")")
                    rg.addColorStop(0.6, "rgba(235, 215, 175, " + (b.a * 0.35).toFixed(3) + ")")
                    rg.addColorStop(1.0, "rgba(235, 215, 175, 0.0)")
                }
                ctx.fillStyle = rg
                ctx.beginPath()
                ctx.arc(cx, cy, b.r, 0, Math.PI * 2)
                ctx.fill()
            }
        }
    }

    // Halloween: ultra-subtle warm amber moonlight radial wash top-right (zero clipart)
    Canvas {
        id: halloweenMoonWash
        visible: root.themeId === "halloween"
        anchors.top: parent.top
        anchors.right: parent.right
        width: Math.min(parent.width * 0.65, 520)
        height: 320
        onVisibleChanged: if (visible) requestPaint()
        onWidthChanged: if (visible) requestPaint()
        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var w = width
            var h = height
            if (w < 40 || h < 40) return

            var cx = w * 0.84
            var cy = h * 0.12
            var r = Math.max(w, h) * 0.85
            var rg = ctx.createRadialGradient(cx, cy, 4, cx, cy, r)
            rg.addColorStop(0.00, "rgba(244, 152, 72, 0.095)")
            rg.addColorStop(0.32, "rgba(232, 128, 56, 0.042)")
            rg.addColorStop(0.68, "rgba(156, 108, 220, 0.015)")
            rg.addColorStop(1.00, "rgba(156, 108, 220, 0.0)")
            ctx.fillStyle = rg
            ctx.fillRect(0, 0, w, h)
        }
    }

    // =========================================================================
    // 3. RESTRAINED DRIFTING PARTICLE FIELD (Active ONLY for animated themes)
    // =========================================================================
    Canvas {
        id: particleCanvas
        anchors.fill: parent
        visible: root.hasParticles

        property var particles: []
        property real elapsed: 0.0

        function seedParticles() {
            var list = []
            var count = 28
            for (var i = 0; i < count; ++i) {
                var depth = (i % 3 === 0) ? 0.48 : ((i % 3 === 1) ? 0.78 : 1.0)
                list.push({
                    x: Math.random(),
                    y: Math.random(),
                    depth: depth,
                    r: (1.1 + Math.random() * 2.2) * depth,
                    speedY: (0.010 + Math.random() * 0.018) * (0.65 + depth * 0.55),
                    driftX: (Math.random() - 0.5) * 0.012,
                    phase: Math.random() * Math.PI * 2,
                    spin: (Math.random() - 0.5) * 0.55,
                    alpha: (0.14 + Math.random() * 0.26) * (0.6 + depth * 0.45)
                })
            }
            particles = list
        }

        // True dual-lobe notched cherry blossom petal using cubic Bezier curves
        function drawSakuraPetal(ctx, px, py, size, angle, flutter, alpha) {
            ctx.save()
            ctx.translate(px, py)
            ctx.rotate(angle)
            ctx.scale(1.0, 0.55 + 0.45 * Math.abs(Math.cos(flutter)))

            var s = size * 1.9
            ctx.beginPath()
            // Stem tip at bottom (0, s)
            ctx.moveTo(0, s * 0.95)
            // Left smooth cheek up to left lobe peak
            ctx.bezierCurveTo(-s * 0.85, s * 0.45, -s * 0.92, -s * 0.55, -s * 0.26, -s * 0.92)
            // Characteristic apical notch at top center
            ctx.quadraticCurveTo(-s * 0.06, -s * 0.82, 0, -s * 0.58)
            ctx.quadraticCurveTo(s * 0.06, -s * 0.82, s * 0.26, -s * 0.92)
            // Right smooth cheek back to stem tip
            ctx.bezierCurveTo(s * 0.92, -s * 0.55, s * 0.85, s * 0.45, 0, s * 0.95)
            ctx.closePath()

            var pg = ctx.createLinearGradient(0, -s, 0, s)
            pg.addColorStop(0.0, "rgba(255, 224, 236, " + (alpha * 0.95).toFixed(3) + ")")
            pg.addColorStop(1.0, "rgba(238, 152, 188, " + (alpha * 0.72).toFixed(3) + ")")
            ctx.fillStyle = pg
            ctx.fill()
            ctx.restore()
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
                    // Multi-depth delicate snow particles (far crisp pinpoints, near soft bokeh)
                    if (p.depth > 0.85) {
                        var sg = ctx.createRadialGradient(px, py, 0, px, py, p.r * 2.0)
                        sg.addColorStop(0.0, "rgba(242, 248, 250, " + (p.alpha * 0.85).toFixed(3) + ")")
                        sg.addColorStop(1.0, "rgba(242, 248, 250, 0.0)")
                        ctx.fillStyle = sg
                        ctx.beginPath()
                        ctx.arc(px, py, p.r * 2.0, 0, Math.PI * 2)
                        ctx.fill()
                    } else {
                        ctx.beginPath()
                        ctx.arc(px, py, p.r * 0.88, 0, Math.PI * 2)
                        ctx.fillStyle = "rgba(236, 245, 248, " + (p.alpha * 0.78).toFixed(3) + ")"
                        ctx.fill()
                    }
                } else if (mode === "halloween") {
                    // Sparse soft glowing embers (only render ~16 sparse particles)
                    if (i > 15) continue
                    var glow = p.alpha * (0.52 + 0.48 * Math.sin(elapsed * 1.45 + p.phase))
                    var eg = ctx.createRadialGradient(px, py, 0, px, py, p.r * 3.2)
                    eg.addColorStop(0.0, "rgba(255, 206, 142, " + (glow * 0.92).toFixed(3) + ")")
                    eg.addColorStop(0.35, "rgba(242, 144, 61, " + (glow * 0.36).toFixed(3) + ")")
                    eg.addColorStop(1.0, "rgba(242, 144, 61, 0.0)")
                    ctx.fillStyle = eg
                    ctx.beginPath()
                    ctx.arc(px, py, p.r * 3.2, 0, Math.PI * 2)
                    ctx.fill()
                } else if (mode === "sakura") {
                    // Sparse graceful notched Bezier petals
                    if (i > 17) continue
                    drawSakuraPetal(
                        ctx,
                        px,
                        py,
                        1.5 + p.r * 1.1,
                        elapsed * p.spin + p.phase,
                        elapsed * 1.25 + p.phase,
                        p.alpha * 0.82
                    )
                } else if (mode === "ocean") {
                    // Faint slow-breathing starlight specks
                    var tw = p.alpha * (0.28 + 0.72 * (0.5 + 0.5 * Math.sin(elapsed * 0.75 + p.phase)))
                    var sr = Math.max(0.8, p.r * 0.52)
                    if (p.depth > 0.85) {
                        var stg = ctx.createRadialGradient(px, py, 0, px, py, sr * 3.2)
                        stg.addColorStop(0.0, "rgba(216, 238, 255, " + tw.toFixed(3) + ")")
                        stg.addColorStop(1.0, "rgba(122, 184, 245, 0.0)")
                        ctx.fillStyle = stg
                        ctx.beginPath()
                        ctx.arc(px, py, sr * 3.2, 0, Math.PI * 2)
                        ctx.fill()
                    }
                    ctx.beginPath()
                    ctx.arc(px, py, sr, 0, Math.PI * 2)
                    ctx.fillStyle = "rgba(216, 238, 255, " + Math.min(0.65, tw * 1.15).toFixed(3) + ")"
                    ctx.fill()
                }
            }
        }
    }

    // Throttled ~24 fps gentle loop — strictly halted when static or inactive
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
                    p.x += (Math.sin(particleCanvas.elapsed * 0.75 + p.phase) * 0.009 + p.driftX * 0.35) * dt
                } else if (mode === "halloween") {
                    p.y -= p.speedY * 0.58 * dt
                    p.x += Math.sin(particleCanvas.elapsed * 0.7 + p.phase) * 0.011 * dt
                } else if (mode === "sakura") {
                    p.y += p.speedY * 0.68 * dt
                    p.x += (0.012 + Math.sin(particleCanvas.elapsed * 0.95 + p.phase) * 0.013) * dt
                } else if (mode === "ocean") {
                    p.x += p.driftX * 0.08 * dt
                    p.y -= p.speedY * 0.06 * dt
                }
                if (p.y > 1.05) { p.y = -0.05; p.x = Math.random() }
                if (p.y < -0.05) { p.y = 1.05; p.x = Math.random() }
                if (p.x > 1.05) p.x = -0.05
                if (p.x < -0.05) p.x = 1.05
            }
            particleCanvas.requestPaint()
        }
    }
}
