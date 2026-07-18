/*  Author: Chang Oh
*  Advisor: Dr. Au
 *  File: Drones.hpp
 *  Description: Drone header contains struct Drone,
 */
#pragma once

#include <vector>
#include <string>

struct FontPixel {
    char character;
    int rowIndex;
    int colIndex;
    bool droneOn;
};

struct Drones    // each Drone struct will hold the position, size, and color
{
    Vector3 position;
    Vector3 targetPosition;
    bool selected;

};

void CreateDrones(int total, int colX, int rowZ);    // initializes drones
void HandlePicking();   // allows drone selection
void DrawDrones();      // draws drone model in 3D
void MoveDrones();      // allows to move drones
void AnimateDrones();   // does lerp from pos to target Vector3
void AssignDroneTargets();  // assigning target and repositioning

inline std::vector<FontPixel> fontData;// array of fontData struct
inline std::string displayText;        // string of input text
void LoadFontData();    // loads the font csv