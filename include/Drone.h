#pragma once
#include "raylib.h"
#include "raymath.h"

class Drone {
private:
    Vector3 position;
    Vector3 targetPosition;
    Vector3 homePosition;
    bool selected;

public:
    Drone(Vector3 startPos);

    void Update(float speedFlight, float speedLanding, float speedLiftoff, bool isSwarmActive, Vector3 groundOffset, float radius, float frameTime);
    
    // Getters and Setters
    Vector3 GetPosition() const;
    Vector3 GetTargetPosition() const;
    Vector3 GetHomePosition() const;
    bool IsSelected() const;

    void SetPosition(Vector3 pos);
    void SetTargetPosition(Vector3 target);
    void SetSelected(bool sel);
};