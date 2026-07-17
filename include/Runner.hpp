/*  Author: Chang Oh
 *  Advisor: Dr. Au
 *  File: Runner.hpp
 *  Description: header for runner file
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

class Runner
{
private:
        // Runner
        void Initialize(); // Pre Game Loop
        void Update();  // Game loop
        void Draw(); // Game loop && BeginDrawing() - EndDrawing()
        void Shutdown(); // Post Game Loop
        // Initialize
        // Update
        // Draw
        void DrawGround();
        void DrawDisplay();
        void HUD(); // Game loop && BeginDrawing() - EndDrawing()

        std::vector<FontPixel> fontData;
        std::string displayText = "";
        void LoadFontData();
        void AssignDroneTargets();

public:
        void Run();
        
};