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

inline bool isSwarmActive = false; // Starts landed
inline float speedLiftoff = 1.0f;  // Slowest
inline float speedFlight = 4.0f;   // Fastest
inline float speedLanding = 1.5f;  // Slow/controlled

inline std::vector<std::string> displayHistory;
inline int maxDisplayLines = 3;       // e.g., 2 history lines + 1 typing line
inline int maxDisplayColumns = 60;    // Adjust based on your character widths
inline float lineVerticalSpacing = 15.0f; // Height distance between text rows

void CreateDrones(int total, int colX, int rowZ);    // initializes drones
void HandlePicking();   // allows drone selection
void DrawDrones();      // draws drone model in 3D
void MoveDrones();      // allows to move drones
void AnimateDrones();   // does lerp from pos to target Vector3
void AssignDroneTargets();  // assigning target and repositioning
void LoadFontData();    // loads the font csv
// void ProcessTextIntoHistory(const std::string& input); // display holds text history
std::vector<std::string> GetWrappedDisplayLines();


inline float lightSpread = 1.0f; // Default 1x scale

inline std::vector<std::string> rawTextHistory;
inline int gridLines = 3;
