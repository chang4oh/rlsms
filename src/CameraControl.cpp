/*  Author: Chang Oh
 *  Advisor: Dr. Au
 *  File: Runner.hpp
 *  Last Update: 7/07/26
 *  Description: 3D view camera with free movement
 *  CameraControl camera is initiated located on Runner.hpp
 */
#include "CameraControl.hpp"
#include "Settings.hpp"

CameraControl::CameraControl()
{
    camera.position = (Vector3){ 0.0f, 10.0f, 10.0f };  // Camera position
    camera.target = (Vector3){ 0.0f, 0.0f, 0.0f };      // Camera looking at point
    camera.up = (Vector3){ 0.0f, 1.0f, 0.0f };          // Camera up vector (rotation towards target)
    camera.fovy = 45.0f;                                // Camera field-of-view Y; fov x is automatic
    camera.projection = CAMERA_PERSPECTIVE;             // Camera mode type
    // projection is either CAMERA_PERSPECTIVE (depth/fov)
    // or CAMERA_ORTHOGRAPHIC (isometric/flat)
}

void CameraControl::Update() // Update the camera in free mode (handles mouse/keyboard inputs)
{
    UpdateCamera(&camera, CAMERA_FREE); // Update camera position for selected mode
    // CAMERA_ORBITAL | CAMERA_FIRST_PERSON | CAMERA_THIRD_PERSON | CAMERA_CUSTOM | CAMERA_FREE
}

Camera3D& CameraControl::GetCamera()
{
    return camera;
}