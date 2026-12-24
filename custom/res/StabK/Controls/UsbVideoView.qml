import QtQuick
import QtQuick.Window
import QtMultimedia

import QGroundControl

// Frames of the USB capture card read by UsbVideo (Android). Fills the video slot of the fly view.
// Brightness, contrast, saturation, gamma and sharpness are applied on the GPU only when set.
Rectangle {
    id:     root
    color:  "black"

    readonly property var usbVideo: QGroundControl.corePlugin.usbVideo

    VideoOutput {
        id:             output
        anchors.fill:   parent
        fillMode:       !root.usbVideo ? VideoOutput.PreserveAspectFit
                                       : [VideoOutput.PreserveAspectFit, VideoOutput.PreserveAspectCrop, VideoOutput.Stretch][root.usbVideo.fillMode]

        layer.enabled:  !!root.usbVideo && root.usbVideo.processed
        layer.smooth:   true
        layer.effect: ShaderEffect {
            readonly property real brightness: root.usbVideo ? root.usbVideo.brightness / 100 : 0
            readonly property real contrast:   root.usbVideo ? root.usbVideo.contrast / 100 : 1
            readonly property real saturation: root.usbVideo ? root.usbVideo.saturation / 100 : 1
            readonly property real gamma:      root.usbVideo ? root.usbVideo.gamma / 100 : 1
            readonly property real sharpness:  root.usbVideo ? root.usbVideo.sharpness / 100 : 0
            readonly property vector2d texel:  Qt.vector2d(1 / Math.max(1, width * Screen.devicePixelRatio),
                                                           1 / Math.max(1, height * Screen.devicePixelRatio))
            fragmentShader: "qrc:/StabK/shaders/videoadjust.frag.qsb"
        }
    }

    Component.onCompleted: if (usbVideo) usbVideo.videoSink = output.videoSink
}
