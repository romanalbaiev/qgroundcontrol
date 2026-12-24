.pragma library

// Reticle colours, same order as GcsOptions.reticleColor (kReticleColorCount there)
var reticleColors = ["#ffffff", "#39ff14", "#ff2a2a", "#ffe600", "#00e5ff", "#000000"]
var reticleColorNames = ["Білий", "Зелений", "Червоний", "Жовтий", "Блакитний", "Чорний"]

// Stab-K state -> colour. States: -1 no link, 0 off, 1 no camera, 2 acquiring, 3 tracking, 4 lost, 5 error
function stateColor(state, sending) {
    switch (state) {
    case 3:  return sending ? "#0F6E56" : "#185FA5"
    case 2:  return "#854F0B"
    case 1:
    case 4:
    case 5:  return "#A32D2D"
    default: return "#5E5E5E"
    }
}

function qualityColor(q, qmin) {
    if (q >= qmin * 100 + 15) return "#5DCAA5"
    if (q >= qmin * 100)      return "#EF9F27"
    return "#E24B4A"
}
