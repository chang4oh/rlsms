/*  Author: Chang Oh
 *  Advisor: Dr. Au
 *  File: Runner.hpp
 *  Description: 3D view camera with free movement
 *  CameraControl camera is initiated located on Runner.hpp
 */
#include "MyCamera.hpp"

MyCamera::MyCamera()
{
    // position Vector3, target Vector3, up Vector3, fovy float, projection int
    // projection is either CAMERA_PERSPECTIVE (depth/fov) or CAMERA_ORTHOGRAPHIC (isometric/flat)
    camera = {
        { 25, 29, 98 },
        {26,6, -6},
        {0,1,0},
        45,
        CAMERA_PERSPECTIVE
    };
}

void MyCamera::Update() // Update the camera in free mode (handles mouse/keyboard inputs)
{
    // comment the below code to have fixed view
    // UpdateCamera(&camera, CAMERA_FREE); // Update camera position for selected mode
    // CAMERA_ORBITAL | CAMERA_FIRST_PERSON | CAMERA_THIRD_PERSON | CAMERA_CUSTOM | CAMERA_FREE
}

Camera3D& MyCamera::GetCamera()
{
    return camera;
}