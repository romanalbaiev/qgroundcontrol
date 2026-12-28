pragma Singleton

import QtQuick

import QGroundControl

// Colour themes of the Stab-K screens. The controls keep their original colours as written and
// ask c("#rrggbb"). A theme is a background colour and a letter colour: panels and bars take
// shades of the background, letters, scales, ticks, frames and pointers take the letter colour.
// Indication and warning colours (green / yellow / red, Stab-K states, markers on the video,
// horizon symbol) have no role here and stay standard in every theme.
// On top of any theme: background opacity and colour saturation.
QtObject {
    id: theme

    readonly property var names: ["Поточний", "Мілітарі", "Зелено-чорний", "Рожево-сірий", "Чорно-білий", "Власний"]
    readonly property int ownIndex: 5

    // Preset [background, letters]; null = the original colours
    readonly property var presets: [
        null,
        ["#3a3d3a", "#86d46b"],     // сірий фон, зелені літери
        ["#000000", "#5dff4a"],     // чорний фон, зелені літери
        ["#3c3c3f", "#ff8cc6"],     // сірий фон, рожеві літери
        ["#000000", "#ffffff"]      // чорний фон, білі літери
    ]
    // Settings swatches: letter colour of each theme (own: the chosen one)
    readonly property var swatches: ["#24282c", "#86d46b", "#5dff4a", "#ff8cc6", "#ffffff", _ui ? _ui.themeFg : "#86d46b"]

    // Choices for the own theme
    readonly property var bgChoices:     ["#000000", "#1c1c1c", "#3a3d3a", "#4b4e52", "#2f3a24", "#1d2a3a", "#3a2a1d", "#3a2433"]
    readonly property var bgChoiceNames: ["Чорний", "Графіт", "Сірий", "Світло-сірий", "Оливковий", "Темно-синій", "Коричневий", "Сливовий"]
    readonly property var fgChoices:     ["#ffffff", "#86d46b", "#5dff4a", "#ffbf3a", "#6cc4ff", "#ff8cc6", "#fff176", "#ff9a4a"]
    readonly property var fgChoiceNames: ["Білий", "Зелений", "Салатовий", "Бурштиновий", "Блакитний", "Рожевий", "Жовтий", "Помаранчевий"]

    // Flight-screen elements that can be switched off in the settings: [key, name]
    readonly property var hideable: [
        ["topBar",    "Верхня смуга (режим, зв'язок, батарея)"],
        ["batBar",    "Смуга прогнозу батареї"],
        ["current",   "Струм і спожиті мА·год (нижня смуга)"],
        ["compass",   "Компас з міткою ДІМ"],
        ["bottomBar", "Нижня смуга (висота, швидкість, додому, час)"],
        ["markers",   "Мітки ДІМ і точок на відео"],
        ["stabk",     "Панель Stab-K"],
        ["efficiency","Шкала ефективності"],
        ["camera",    "Панель камери (нахил, зум, фото, запис)"],
        ["motors",    "Панель обертів"],
        ["pfd",       "Авіагоризонт"],
        ["toolstrip", "Кнопки Takeoff / Land / Return"]
    ]

    readonly property var _ui: QGroundControl.corePlugin ? QGroundControl.corePlugin.ui : null
    readonly property int index: _ui ? _ui.theme : 0
    readonly property real saturation: _ui ? _ui.themeSaturationPct / 100 : 1
    readonly property real barOpacity: _ui ? _ui.barOpacityPct / 100 : 1
    readonly property real panelOpacity: _ui ? _ui.panelOpacityPct / 100 : 1
    readonly property real textOpacity: _ui ? _ui.textOpacityPct / 100 : 1
    // Backing of the heading tape: background colour of the theme (black in «Поточний»),
    // its own opacity setting
    readonly property color motorsBacking: {
        const k = _ui ? _ui.motorsOpacityPct / 100 : 0.4
        const col = Qt.color(bg ? bg : "#0d0f11")
        return Qt.rgba(col.r, col.g, col.b, k)
    }
    readonly property color compassBacking: {
        const k = _ui ? _ui.compassOpacityPct / 100 : 0.35
        const col = Qt.color(bg ? bg : "#000000")
        return Qt.rgba(col.r, col.g, col.b, k)
    }
    readonly property string bg: index === ownIndex ? (_ui ? _ui.themeBg : "#3a3d3a") : (presets[index] ? presets[index][0] : "")
    readonly property string fg: index === ownIndex ? (_ui ? _ui.themeFg : "#86d46b") : (presets[index] ? presets[index][1] : "")

    // Original colour -> role
    readonly property var _roles: ({
        "ffffff": "text",   "f2f2f2": "text",   "e8e8e8": "text",   "f4f4f4": "text",
        "eeeeee": "text",   "e8eaec": "text",
        "c9ced3": "text2",  "b8bcc2": "text2",  "d0d4d8": "text2",
        "8b9096": "text3",  "8a8f94": "text3",  "80868b": "text3",
        "5b5f63": "border", "3a3f44": "border", "3a3d40": "border",
        "24282c": "panel",  "2b3035": "panel",
        "1b1e21": "deep",   "16191c": "deep",
        "0d0f11": "bar",    "141619": "bar",    "0a0d0e": "bar",
        "191c1f": "chip",
        "f4c430": "accent",
        "6cc4ff": "info",   "4cc3ff": "info",
        "2563eb": "button", "1d4ed8": "pressed", "1e3a5f": "selected",
        "4a8bd0": "sky",    "7a5a37": "ground"
    })
    // Backgrounds and letters over the video take the opacity settings; dialogs (d()) stay solid
    readonly property var _bgRoles: ({ "bar": 1, "chip": 1, "panel": 1, "deep": 1, "selected": 1 })
    readonly property var _textRoles: ({ "text": 1, "text2": 1, "text3": 1, "info": 1, "accent": 1, "border": 1 })

    function _mix(a, b, t) {
        const x = Qt.color(a), y = Qt.color(b)
        return Qt.rgba(x.r + (y.r - x.r) * t, x.g + (y.g - x.g) * t, x.b + (y.b - x.b) * t, 1)
    }
    function _hex(col) {
        const h = (v) => ("0" + Math.round(Math.max(0, Math.min(1, v)) * 255).toString(16)).slice(-2)
        return "#" + h(col.r) + h(col.g) + h(col.b)
    }

    // Role colours of the current theme, built from background and letters
    readonly property var _pal: {
        if (!bg || !fg) {
            return null
        }
        const lift = Qt.color(bg).hslLightness < 0.12 ? 0.10 : 0.07     // chips stand out on black too
        return {
            bar:      _hex(Qt.color(bg)),
            chip:     _hex(_mix(bg, "#ffffff", lift)),
            panel:    _hex(_mix(bg, "#ffffff", lift * 0.6)),
            deep:     _hex(_mix(bg, "#000000", 0.25)),
            text:     _hex(Qt.color(fg)),
            text2:    _hex(_mix(fg, bg, 0.22)),
            text3:    _hex(_mix(fg, bg, 0.42)),
            border:   _hex(_mix(fg, bg, 0.55)),
            accent:   _hex(_mix(fg, "#ffffff", 0.25)),
            info:     _hex(_mix(fg, "#ffffff", 0.25)),
            button:   _hex(_mix(fg, bg, 0.62)),
            pressed:  _hex(_mix(fg, bg, 0.72)),
            selected: _hex(_mix(fg, bg, 0.80)),
            sky:      _hex(_mix(bg, fg, 0.18)),
            ground:   _hex(_mix(bg, "#000000", 0.35))
        }
    }

    // c(): panels, scales and other things over the video; b(): the top and bottom bars;
    // d(): dialogs and settings, never transparent.
    // hex: "#rrggbb" or "#aarrggbb"; alpha (0..1) overrides the transparency when given.
    function c(hex, alpha) { return _colour(hex, alpha, panelOpacity, textOpacity) }
    function b(hex, alpha) { return _colour(hex, alpha, barOpacity, textOpacity) }
    function d(hex, alpha) { return _colour(hex, alpha, 1, 1) }

    function _colour(hex, alpha, bgK, textK) {
        const h = String(hex).toLowerCase()
        const rgb = h.length === 9 ? h.substr(3) : h.substr(1)
        const role = _roles[rgb]
        if (!role) {
            if (alpha === undefined) {
                return h
            }
            const o = Qt.color(h)
            return Qt.rgba(o.r, o.g, o.b, alpha)
        }
        const pal = _pal
        let col = Qt.color(pal && pal[role] ? pal[role] : "#" + rgb)
        let a = alpha !== undefined ? alpha : (h.length === 9 ? parseInt(h.substr(1, 2), 16) / 255 : 1)
        if (_bgRoles[role]) {
            a *= bgK
        } else if (_textRoles[role]) {
            a *= textK
        }
        if (saturation !== 1) {
            col = Qt.hsla(col.hslHue < 0 ? 0 : col.hslHue, Math.min(1, col.hslSaturation * saturation), col.hslLightness, 1)
        }
        return Qt.rgba(col.r, col.g, col.b, a)
    }
}
