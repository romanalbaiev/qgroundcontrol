import QtQuick
// Stands in for the C++ controller: our QML only asks it for parameters
QtObject {
    function getParameterFact(componentId, name, reportMissing) { return null }
    function parameterExists(componentId, name) { return false }
}
