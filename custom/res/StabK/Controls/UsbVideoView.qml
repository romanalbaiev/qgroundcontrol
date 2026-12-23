import QtQuick
import QtMultimedia

import QGroundControl

// Frames of the USB capture card read by UsbVideo (Android). Fills the video slot of the fly view.
Rectangle {
    id:     root
    color:  "black"

    readonly property var usbVideo: QGroundControl.corePlugin.usbVideo

    VideoOutput {
        id:             output
        anchors.fill:   parent
        fillMode:       VideoOutput.PreserveAspectFit
    }

    Component.onCompleted: if (usbVideo) usbVideo.videoSink = output.videoSink
}
