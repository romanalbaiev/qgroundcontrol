# Big Eye GCS: branding and feature set. The name and package differ from the Stab-K build on
# purpose: both airframes have their own application, settings and panel places on the same tablet.
set(QGC_APP_NAME "BigEye-GCS" CACHE STRING "App Name" FORCE)
set(QGC_ANDROID_PACKAGE_NAME "org.bigeye.gcs" CACHE STRING "Android package identifier" FORCE)

# ArduPilot only: hide PX4 from the UI (the code is still compiled in)
set(QGC_DISABLE_PX4_PLUGIN_FACTORY ON CACHE BOOL "Disable PX4 Plugin Factory" FORCE)
set(QGC_DISABLE_APM_PLUGIN_FACTORY OFF CACHE BOOL "Disable APM Plugin Factory" FORCE)
