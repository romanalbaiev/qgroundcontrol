pragma Singleton
import QtQuick

// Stand-in for the application object the real build injects, with the members our own QML
// touches. Values are inert: the point is to load every component in a real QML engine and
// see which bindings and handlers fail, not to simulate the aircraft.
QtObject {
    readonly property int zOrderTopMost: 1000
    readonly property int zOrderWidgets: 100
    readonly property int zOrderMapItems: 50

    readonly property QtObject videoManager: QtObject {
        property bool hasVideo: false
        property bool fullScreen: false
        property bool isStreamSource: false
        property bool isUvc: false
        property string imageFile: ""
        property int recordingCount: 0
        property bool recording: false
        property bool decoding: false
        property real bitrate: 0
        property int frameCount: 0
    }

    readonly property QtObject multiVehicleManager: QtObject {
        property var activeVehicle: null
        property var vehicles: []
    }

    readonly property QtObject settingsManager: QtObject {
        readonly property QtObject appSettings: QtObject {
            property var savePath: fact
            property var indoorPalette: fact
            readonly property QtObject fact: QtObject { property var rawValue: 0; property string valueString: "" }
        }
        readonly property QtObject videoSettings: QtObject {
            readonly property string rtspVideoSource: "RTSP Video Stream"
            readonly property string disabledVideoSource: "Video Stream Disabled"
            property var videoSource: QtObject { property var rawValue: "Video Stream Disabled" }
            property var rtspUrl: QtObject { property var rawValue: "" }
            property var streamEnabled: QtObject { property var rawValue: false }
            property var lowLatencyMode: QtObject { property var rawValue: false }
            property var videoFit: QtObject { property var rawValue: 0 }
        }
        readonly property QtObject flyViewSettings: QtObject {
            property var guidedMinimumAltitude: QtObject { property var rawValue: 0 }
        }
    }

    readonly property QtObject corePlugin: QtObject {
        property var camera: null
        property var stabK: null
        property var cruise: null
        property var stabLand: null
        property var stabReturn: null
        property var nav: null
        property var power: null
        property var ui: null
        property var health: null
        property var usbVideo: null
        property var fcParams: null
        property var batteries: null
        property var batterySync: null
        property var compassCal: null
        property var efficiency: null
        property var options: QtObject { property bool showFlyViewMap: true }
    }
}
