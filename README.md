# Maersel ERP — Android C++ prototype

This repository now contains the first native Android project scaffold and an initial OpenGL ES 2.0 scene prototype.

## Current prototype
- Native Android Activity backed by C++17 and OpenGL ES 2.0.
- Procedurally assembled station building, entrance facade, platforms and platform canopies.
- Large green park area with repeated tree clusters, shrubs, paved forecourt, benches, lamps and a fountain.
- Scooter-rental kiosk with an animated floating marker.
- Basic on-screen joystick and a right-side drag camera-look prototype.
- Temporary third-person player placeholder at the starting area.

## Build
Open this repository in Android Studio with Android SDK 35 and NDK installed. The project uses Android Gradle Plugin 8.7.3 and CMake 3.22.1. Build the `app` module for an Android device (arm64-v8a recommended).

## Important asset status
The current scene is a geometry and controls prototype. It does **not** yet contain imported SOLS/GTA San Andreas texture files or licensed third-party models. The visible materials are temporary procedural colors. Before adding any downloaded SOLS or GTA assets, their exact download source and reuse terms must be checked. The project should only package assets that are cleared for the intended distribution.

## Next implementation stages
1. Add real PBR/textured materials and a documented asset manifest.
2. Replace blockout station geometry with detailed modular architecture and props.
3. Add proper character controller, collision, camera tuning and interaction distance.
4. Render the scooter-rental label with a GTA-style font when a properly licensed font asset is available.
5. Profile and optimize draw calls, visibility and level-of-detail for Android.
