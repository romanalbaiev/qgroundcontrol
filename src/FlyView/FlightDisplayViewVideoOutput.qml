import QtQuick
import QtMultimedia

import QGroundControl

VideoOutput {
    objectName: "videoContent"

    // Do NOT set `orientation` here — VideoOutput composes orientation on top of the
    // QVideoFrame's own rotation()/mirrored() metadata that qgcqvideosink forwards from
    // GstVideoOrientationMeta. Setting it would double-rotate any stream with orientation tags.

    // videoFit enum: 0=Fit Width, 1=Fit Height, 2=Fill, 3=No Crop. The container
    // handles fit-width/fit-height sizing; only Fill needs the cropping fillMode.
    // BigEye: with thermal shown at 5:4 the container already has the right shape, so the
    // 16:9 frame the camera sends is stretched into it, which undoes the camera's stretch.
    fillMode: (!!QGroundControl.corePlugin.camera && QGroundControl.corePlugin.camera.irAspect)
              ? VideoOutput.Stretch
              : (QGroundControl.settingsManager.videoSettings.videoFit.rawValue === 2
                 ? VideoOutput.PreserveAspectCrop
                 : VideoOutput.PreserveAspectFit)

    Connections {
        target: QGroundControl.videoManager
        function onImageFileChanged(filename) {
            grabToImage(function(result) {
                if (!result.saveToFile(filename)) {
                    console.error('Error capturing video frame');
                }
            });
        }
    }
}
