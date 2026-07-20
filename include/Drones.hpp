/*
 *  File: Drones.hpp
 *  Description: Drone header contains struct Drone,
 */
#pragma once

#include <vector>
#include <string>
#include <unordered_map>
#include <fstream>  // file stream   ifstream|ofstream|fstream
#include <sstream>  // string stream stringstream|istringstream|ostringstream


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
    Vector3 homePosition; // ADD THIS: Remembers its exact spot on the ground
};

inline std::vector<FontPixel> fontData;// array of fontData struct
inline std::unordered_map<char, std::vector<FontPixel>> charPixelMap; // pixels grouped by character
inline std::unordered_map<char, int> charWidthMap;                     // true width per character

inline std::string displayText;        // string of input text
// Add these with your other global variables/externs
// extern means actual definition exists in other soruce file
extern int activeDroneLimit; // Controls how many drones are allowed to lift off
extern Color currentLightColor;
extern int activeDroneCount;    // tracks active drone
extern Color displayLightColor; // tracks active color

void CreateDrones(int total, int colX, int rowZ);    // initializes drones
void HandlePicking();   // allows drone selection
void DrawDrones();      // draws drone model in 3D
void MoveDrones();      // allows to move drones
void AnimateDrones();   // does lerp from pos to target Vector3
void AssignDroneTargets();  // assigning target and repositioning
void LoadFontData();    // loads the font csv